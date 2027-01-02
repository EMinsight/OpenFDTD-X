# setup-dependencies.ps1 — Windows 一括ビルドの依存ライブラリをユーザー単位で準備する。
[CmdletBinding()]
param([switch]$CheckOnly, [switch]$WithMpi, [switch]$WithCuda)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$tools = Join-Path $env:USERPROFILE 'tools'
$settings = [ordered]@{}
function Fail($message) { throw $message }
. "$PSScriptRoot\kernel-deps.ps1"
. "$PSScriptRoot\dependency-download.ps1"

function Get-Setting($name) {
    foreach ($scope in 'User','Machine','Process') {
        $value = [Environment]::GetEnvironmentVariable($name,$scope)
        if ($value) { return $value }
    }
}

function Require-Files($root, [string[]]$files) {
    foreach ($file in $files) {
        if (!$root -or !(Test-Path -LiteralPath "$root\$file" -PathType Leaf)) {
            throw "依存ファイルがありません: $root\$file"
        }
    }
}

function Require-Install($name, $destination) {
    if ($CheckOnly) { throw "$name 未導入。-CheckOnly を外して実行してください。" }
    if (Test-Path -LiteralPath $destination) { throw "既存フォルダーを確認してください: $destination" }
    Write-Host "[取得] $name -> $destination"
    [void][IO.Directory]::CreateDirectory($tools)
}

function Get-BuildQt {
    $root = Get-Setting QT_ROOT
    if ($root) { return $root }
    $found = Get-ChildItem -Directory -Path "C:\Qt\6.*\msvc*_64","$env:USERPROFILE\Qt\6.*\msvc*_64" -ErrorAction SilentlyContinue |
        Where-Object { $_.Parent.Name -as [version] -ge [version]'6.8' -and (Test-Path "$($_.FullName)\bin\Qt6Widgets.dll") } |
        Sort-Object { $_.Parent.Name -as [version] } -Descending | Select-Object -First 1
    if ($found) { return $found.FullName }
    $base = "$env:USERPROFILE\Qt"
    $root = "$base\6.8.3\msvc2022_64"
    Require-Install 'Qt 6.8.3' $root
    # aqt 専用の仮想環境を使い、既存の Python 環境を変更しない。
    $venv = "$tools\ofdx-aqt"
    if (!(Test-Path "$venv\Scripts\python.exe")) {
        & python.exe -m venv $venv | Out-Host
        if ($LASTEXITCODE) { throw 'Qt の初回取得には Python 3 と venv が必要です。' }
    }
    & "$venv\Scripts\python.exe" -m pip install --retries 5 --timeout 60 aqtinstall==3.3.0 | Out-Host
    if ($LASTEXITCODE) { throw 'aqtinstall の導入に失敗しました。' }
    Push-Location -LiteralPath $venv
    try {
        # aqt が途中でミラーとの接続を失った場合も、同じ新規配置先で取得をやり直す。
        for ($attempt = 1; $attempt -le 3; $attempt++) {
            & "$venv\Scripts\aqt.exe" install-qt windows desktop 6.8.3 win64_msvc2022_64 -O $base | Out-Host
            if (!$LASTEXITCODE) { break }
            if ($attempt -eq 3) { throw 'Qt の取得に失敗しました。' }
            Write-Host "  [再試行] Qt $($attempt + 1)/3"
            Start-Sleep -Seconds (2 * $attempt)
        }
    } finally { Pop-Location }
    return $root
}

function Set-UpVcpkg {
    $root = Select-VcpkgRoot @((Get-Setting VCPKG_ROOT), "$tools\vcpkg", "$env:USERPROFILE\vcpkg",
                               'C:\vcpkg','C:\src\vcpkg','C:\dev\vcpkg','C:\tools\vcpkg')
    if (@(Get-MissingVcpkgPackages $root).Count) {
        if ($CheckOnly) { throw 'vcpkg の HDF5 / Eigen3 が不足しています。' }
        if (!(Get-Command git.exe -ErrorAction SilentlyContinue)) { throw 'Git for Windows が必要です。' }
        # Visual Studio 等の別用途の vcpkg にパッケージを追加しない。
        $root = Install-VcpkgPackages "$tools\vcpkg"
    }
    $prefix = "$root\installed\$VcpkgTriplet"
    Require-Files $root 'scripts\buildsystems\vcpkg.cmake'
    Require-Files $prefix @('include\hdf5.h','include\zlib.h','lib\libhdf5.lib','include\eigen3\Eigen\Core',
        'share\hdf5\hdf5-config.cmake','share\eigen3\Eigen3Config.cmake')
    # vcpkg の zlib 1.4 は libzs.lib、1.3.2 は zs.lib を配置する。
    if (!(Get-ChildItem -LiteralPath "$prefix\lib" -Filter '*.lib' | Where-Object { $_.Name -in 'libzs.lib','zs.lib','zlib.lib','zlibstatic.lib','z.lib' }) -or
        !(Select-String -LiteralPath "$prefix\include\H5pubconf.h" -Pattern '^#define H5_HAVE_FILTER_DEFLATE 1' -Quiet)) {
        throw 'zlib 対応の HDF5 が必要です。'
    }
    $settings.VCPKG_ROOT = $root
    Write-Host "[OK] HDF5 + zlib + Eigen3 ($VcpkgTriplet)"
}

function Set-UpMpi {
    $bin = Get-Setting MSMPI_BIN
    $dest = "$tools\msmpi"
    if (!$bin) {
        $bin = @("$env:ProgramFiles\Microsoft MPI\Bin","$dest\Library\bin") |
            Where-Object { Test-Path -LiteralPath "$_\mpiexec.exe" } | Select-Object -First 1
    }
    if (!$bin -and !$WithMpi) { return }
    if (!$bin) {
        Require-Install 'MS-MPI' $dest
        $archive = Join-Path $tools 'ofdx-downloads\msmpi-10.1.1-h3502643_7.tar.bz2'
        Save-DependencyFile -Url 'https://conda.anaconda.org/conda-forge/win-64/msmpi-10.1.1-h3502643_7.tar.bz2' `
            -Destination $archive -Hash '1C69DC018DBB249E988B4C9CE246FF51AD090EEF0138798727632B4952F754A9'
        try {
            New-Item -Type Directory -Path $dest | Out-Null
            & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $dest
            if ($LASTEXITCODE) { throw 'MS-MPI 展開失敗' }
        } finally { Remove-Item -LiteralPath $archive -ErrorAction SilentlyContinue }
        $bin = "$dest\Library\bin"
    }
    $root = Split-Path -Parent $bin.TrimEnd('\')
    $inc = Get-Setting MSMPI_INC
    $lib = Get-Setting MSMPI_LIB64
    if (!$inc) { $inc = "$root\include" }
    if (!$lib) { $lib = "$root\lib" }
    Require-Files $bin @('mpiexec.exe','smpd.exe')
    if (!(Test-Path "$bin\msmpi.dll")) { Require-Files "$env:SystemRoot\System32" 'msmpi.dll' }
    Require-Files $inc 'mpi.h'
    Require-Files $lib 'msmpi.lib'
    $settings.MSMPI_BIN = $env:MSMPI_BIN = $bin
    $settings.MSMPI_INC = $env:MSMPI_INC = $inc
    $settings.MSMPI_LIB64 = $env:MSMPI_LIB64 = $lib
    $env:PATH = "$bin;$env:PATH"
    $parallel = Get-Setting OFDX_HDF5_PARALLEL_DIR
    if (!$parallel) {
        $parallel = "$tools\hdf5-1.14.6-parallel-msmpi"
        if (!(Test-Path -LiteralPath $parallel)) {
            Require-Install '並列 HDF5' $parallel
            . "$PSScriptRoot\setup-mpi-deps.ps1"
            Install-ParallelHdf5 $parallel
        }
    }
    Require-Files $parallel @('include\hdf5.h','lib\libhdf5.lib','lib\cmake\hdf5\hdf5-config.cmake')
    if (!(Select-String -LiteralPath "$parallel\include\H5pubconf.h" -Pattern '^#define H5_HAVE_PARALLEL 1' -Quiet)) {
        throw "MPI 非対応の HDF5 です: $parallel"
    }
    $settings.OFDX_HDF5_PARALLEL_DIR = $parallel
    Write-Host '[OK] MS-MPI + 並列 HDF5'
}

function Set-UpCuda {
    $root = Get-Setting CUDA_PATH
    if (!$root) {
        $root = Get-ChildItem "$tools\cuda-*" -Directory -ErrorAction SilentlyContinue |
            Where-Object { Test-Path "$($_.FullName)\bin\nvcc.exe" } |
            Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if (!$root -and !$WithCuda) { return }
    if (!$root) {
        $root = "$tools\cuda-13.1"
        Require-Install 'CUDA 13.1' $root
        . "$PSScriptRoot\setup-cuda-deps.ps1"
        Install-PortableCuda $root
    }
    Require-Files $root @('bin\nvcc.exe','include\cuda_runtime.h','lib\x64\cudart.lib')
    $version = & "$root\bin\nvcc.exe" --version
    if ($LASTEXITCODE) { throw 'nvcc を実行できません。' }
    Write-Host "[OK] $($version -match 'release' -join ' ')"
    $settings.CUDA_PATH = $root
}

try {
    $qt = Get-BuildQt
    Require-Files $qt @('bin\Qt6Widgets.dll','bin\windeployqt.exe','plugins\platforms\qwindows.dll',
        'plugins\platforms\qoffscreen.dll','lib\cmake\Qt6\Qt6Config.cmake')
    $version = & "$qt\bin\qtpaths.exe" --qt-version
    if ($LASTEXITCODE -or [version]$version -lt [version]'6.8') { throw "Qt 6.8 以上の MSVC x64 版が必要です: $qt" }
    $settings.QT_ROOT = $qt
    Write-Host "[OK] Qt $version"
    Set-UpVcpkg
    $spice = Get-Setting NGSPICE_HOME
    if (!$spice) {
        $spice = "$tools\ngspice-47"
        if (!(Test-Path -LiteralPath $spice)) {
            $exe = Get-Command ngspice.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
            $bin = if ($exe) { Split-Path -Parent $exe.Path }
            if ($bin -and (Split-Path -Leaf $bin) -eq 'bin') {
                $spice = Split-Path -Parent $bin
            } else {
                Require-Install 'ngspice 47' $spice
                . "$PSScriptRoot\setup-ngspice.ps1"
                Install-Ngspice $spice
            }
        }
    }
    Require-Files $spice @('bin\ngspice.exe','bin\ngspice_con.exe','share\ngspice\scripts\spinit')
    $version = & "$spice\bin\ngspice_con.exe" --version
    if ($LASTEXITCODE -or !($version -match 'ngspice-')) { throw 'ngspice の確認に失敗しました。' }
    Write-Host "[OK] $($version -match 'ngspice-' | Select-Object -First 1)"
    $settings.NGSPICE_HOME = $spice
    Set-UpMpi
    Set-UpCuda

    # すべての検査が済んでから登録。既存のユーザー設定は無断で差し替えない。
    foreach ($key in $settings.Keys) {
        $old = [Environment]::GetEnvironmentVariable($key,'User')
        if ($old -and $old -ne $settings[$key]) { throw "登録済みの $key を確認してください: $old" }
    }
    foreach ($key in $settings.Keys) {
        $value = $settings[$key]
        $state = '登録済み'
        if ([Environment]::GetEnvironmentVariable($key,'User') -ne $value) {
            $state = '未登録'
            if (!$CheckOnly) {
                [Environment]::SetEnvironmentVariable($key,$value,'User')
                if ([Environment]::GetEnvironmentVariable($key,'User') -ne $value) { throw "$key の登録に失敗しました。" }
                $state = '新規登録'
            }
        }
        Write-Host "[$state] $key=$value"
    }
    if ($CheckOnly) { Write-Host '検査完了（変更なし）' }
    else { Write-Host '準備完了。新しい端末から update-and-build-gui.cmd を実行してください。' }
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}
exit 0
