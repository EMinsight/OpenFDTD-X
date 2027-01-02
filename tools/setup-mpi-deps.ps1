# setup-mpi-deps.ps1 — OpenRCWA / OpenBPM の MPI 構成用に並列 HDF5 を用意する。
# 呼び出し元で MS-MPI の実行環境と SDK (MSMPI_BIN / INC / LIB64) を設定しておく。
function Install-ParallelHdf5([string] $Destination) {
    $ErrorActionPreference = "Stop"
    if ([string]::IsNullOrWhiteSpace($Destination)) { throw "並列 HDF5 の導入先が空です。" }
    $dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)

    function Assert-ParallelHdf5Files([string] $prefix) {
        foreach ($file in "include\hdf5.h", "include\H5pubconf.h", "lib\libhdf5.lib",
                          "lib\cmake\hdf5\hdf5-config.cmake", "lib\cmake\hdf5\hdf5-targets.cmake") {
            if (-not (Test-Path -LiteralPath "$prefix\$file" -PathType Leaf)) {
                throw "並列 HDF5 のファイルがありません: $prefix\$file"
            }
        }
        if (-not (Select-String -LiteralPath "$prefix\include\H5pubconf.h" -Quiet -Pattern '^\s*#define\s+H5_HAVE_PARALLEL\s+1\b')) {
            throw "並列 I/O が有効な HDF5 ではありません: $prefix"
        }
    }

    # 不完全な既存フォルダーも上書きしない。
    if (Test-Path -LiteralPath $dest) {
        Assert-ParallelHdf5Files $dest
        return $dest
    }
    foreach ($file in "$env:MSMPI_BIN\mpiexec.exe", "$env:MSMPI_INC\mpi.h", "$env:MSMPI_LIB64\msmpi.lib") {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "MS-MPI を確認してください: $file" }
    }
    $tar = Join-Path $env:SystemRoot "System32\tar.exe"
    if (-not (Test-Path -LiteralPath $tar -PathType Leaf)) { throw "tar.exe がありません: $tar" }

    # Visual Studio ジェネレーターなら vcvars64.bat による呼び出し元の環境変更が不要。
    $cmake = Get-Command cmake.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if (-not $cmake) {
        $vswhere = Join-Path ([Environment]::GetFolderPath("ProgramFilesX86")) "Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path -LiteralPath $vswhere) {
            $cmake = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" | Select-Object -First 1
        }
    }
    if (-not $cmake) { throw "Visual Studio の CMake ツールまたは PATH 上の cmake.exe が必要です。" }

    $url = "https://github.com/HDFGroup/hdf5/releases/download/hdf5_1.14.6/hdf5-1.14.6.tar.gz"
    $sha256 = "E4DEFBAC30F50D64E1556374AA49E574417C9E72C6B1DE7A4FF88C4B1BEA6E9B"
    $parent = [IO.Path]::GetDirectoryName($dest.TrimEnd('\','/'))
    $work = Join-Path $parent ("ofdx-h5-" + [Guid]::NewGuid().ToString("N"))
    $archive = Join-Path $work "hdf5.tar.gz"
    $build = Join-Path $work "build"
    $stage = Join-Path $work "install"
    [void][IO.Directory]::CreateDirectory($work)
    try {
        Write-Host "  並列 HDF5 1.14.6 を取得します: $url"
        $ProgressPreference = "SilentlyContinue"
        Invoke-WebRequest -Uri $url -OutFile $archive -UseBasicParsing
        if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $sha256) {
            throw "HDF5 のアーカイブの SHA-256 が一致しません。"
        }
        & $tar -xf $archive -C $work | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "HDF5 の展開に失敗しました。" }

        Write-Host "  並列 HDF5 をビルドします (MS-MPI / x64 / Release)"
        $options = @(
            "-G", "Visual Studio 17 2022", "-A", "x64",
            "-DCMAKE_INSTALL_PREFIX:PATH=$stage", "-DHDF5_INSTALL_CMAKE_DIR=lib/cmake/hdf5",
            "-DMPIEXEC_EXECUTABLE:FILEPATH=$env:MSMPI_BIN\mpiexec.exe",
            "-DMPI_C_HEADER_DIR:PATH=$env:MSMPI_INC", "-DMPI_C_LIB_NAMES=msmpi",
            "-DMPI_msmpi_LIBRARY:FILEPATH=$env:MSMPI_LIB64\msmpi.lib",
            "-DHDF5_ENABLE_PARALLEL=ON", "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON",
            "-DBUILD_TESTING=OFF", "-DHDF5_BUILD_TOOLS=OFF", "-DHDF5_BUILD_EXAMPLES=OFF",
            "-DHDF5_BUILD_HL_LIB=OFF", "-DHDF5_BUILD_CPP_LIB=OFF", "-DHDF5_BUILD_FORTRAN=OFF",
            "-DHDF5_ENABLE_Z_LIB_SUPPORT=OFF", "-DHDF5_ENABLE_SZIP_SUPPORT=OFF",
            "-DHDF5_ENABLE_PLUGIN_SUPPORT=OFF", "-DHDF5_ALLOW_EXTERNAL_SUPPORT=NO"
        )
        & $cmake -S "$work\hdf5-1.14.6" -B $build @options | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "並列 HDF5 の CMake 構成に失敗しました。" }
        & $cmake --build $build --config Release --parallel | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "並列 HDF5 のビルドに失敗しました。" }
        & $cmake --install $build --config Release | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "並列 HDF5 のインストールに失敗しました。" }
        Assert-ParallelHdf5Files $stage
        # 同一ボリューム内で公開する。処理中に別の導入が完了していても上書きしない。
        [IO.Directory]::Move($stage, $dest)
        return $dest
    } finally {
        # 今回作成した一時領域だけを片付ける。
        $resolved = Resolve-Path -LiteralPath $work -ErrorAction SilentlyContinue
        if ($resolved -and $resolved.ProviderPath -eq $work -and [IO.Path]::GetDirectoryName($work) -eq $parent) {
            Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction Continue
        }
    }
}
