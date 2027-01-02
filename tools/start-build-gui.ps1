# 一括ビルド用の小さな GUI だけを差分ビルドする。-BuildOnly なら起動しない。
[CmdletBinding()]
param([switch] $BuildOnly)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$source = Join-Path $PSScriptRoot "build-gui"
$build = Join-Path $root "build-launcher"
$exe = Join-Path $build "ofdx_build_gui.exe"

function Find-LauncherQt {
    if ($env:QT_ROOT) { return $env:QT_ROOT }
    foreach ($base in @("C:\Qt", "$env:USERPROFILE\Qt")) {
        $qt = Get-ChildItem "$base\6.*\msvc*_64" -Directory -ErrorAction SilentlyContinue |
            Where-Object { Test-Path -LiteralPath "$($_.FullName)\lib\cmake\Qt6\Qt6Config.cmake" } |
            Sort-Object { $_.Parent.Name -as [version] } -Descending | Select-Object -First 1
        if ($qt) { return $qt.FullName }
    }
    throw "Qt 6 (MSVC x64) がありません。QT_ROOT に msvc2022_64 等のパスを指定してください。"
}

function Import-LauncherMsvc {
    if ($env:VSCMD_ARG_TGT_ARCH -eq "x64" -and (Get-Command cl.exe -ErrorAction SilentlyContinue)) { return }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vs) { $bat = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat" }
    }
    if (-not $bat -or -not (Test-Path -LiteralPath $bat)) {
        $bat = Get-ChildItem -Path "$env:ProgramFiles\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat",
            "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat" -File -ErrorAction SilentlyContinue |
            Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $bat) { throw "Visual Studio の C++ ビルドツール (vcvars64.bat) がありません。" }
    $vars = & $env:ComSpec /d /c "`"$bat`" >nul && set"
    if ($LASTEXITCODE -ne 0) { throw "MSVC の環境設定に失敗しました: $bat" }
    foreach ($line in $vars) {
        if ($line -match '^([^=]+)=(.*)$') {
            $name = $Matches[1]
            $old = [Environment]::GetEnvironmentVariable($name)
            if ($old -cne $Matches[2]) {
                $changed[$name] = $old
                [Environment]::SetEnvironmentVariable($name, $Matches[2])
            }
        }
    }
}

$changed = @{}
$lock = $null
try {
    if (-not (Test-Path -LiteralPath "$source\CMakeLists.txt" -PathType Leaf)) {
        throw "起動用 GUI のソースがありません: $source\CMakeLists.txt"
    }
    [void][IO.Directory]::CreateDirectory($build)
    try { $lock = [IO.File]::Open("$build\launcher.lock", "OpenOrCreate", "ReadWrite", "None") }
    catch { throw "起動用 GUI をビルド中か、フォルダーに書き込めません: $build" }
    if (Test-Path -LiteralPath $exe) {
        try { [IO.File]::Open($exe, "Open", "ReadWrite", "None").Dispose() }
        catch { throw "起動用 GUI が実行中または使用中です。閉じてから再実行してください: $exe" }
    }
    $qt = Find-LauncherQt
    foreach ($file in "lib\cmake\Qt6\Qt6Config.cmake", "bin\Qt6Widgets.dll", "plugins\platforms\qwindows.dll") {
        if (-not (Test-Path -LiteralPath "$qt\$file" -PathType Leaf)) { throw "QT_ROOT を確認してください: $qt\$file がありません。" }
    }

    # MSVC の環境はビルド中だけ使う。GUI から呼ぶ更新スクリプトには元の vcpkg 設定を渡す。
    $encoding = [Console]::OutputEncoding
    $codepage = (chcp.com) -replace "\D", ""
    try {
        chcp.com 65001 > $null
        [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
        Import-LauncherMsvc
        foreach ($tool in "cl.exe", "cmake.exe", "ninja.exe") {
            if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool が見つかりません。" }
        }
        & cmake.exe -S $source -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qt" "-DQt6_DIR=$qt\lib\cmake\Qt6"
        if ($LASTEXITCODE -ne 0) { throw "起動用 GUI の CMake 構成に失敗しました: $build" }
        & cmake.exe --build $build --target ofdx_build_gui --parallel
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            throw "起動用 GUI のビルドに失敗しました: $exe"
        }
    } finally {
        foreach ($key in $changed.Keys) { [Environment]::SetEnvironmentVariable($key, $changed[$key]) }
        if ($codepage) { chcp.com $codepage > $null }
        [Console]::OutputEncoding = $encoding
    }
    if (-not $BuildOnly) {
        $savedPath = $env:PATH
        $savedQt = $env:QT_ROOT
        $savedPlatform = $env:QT_QPA_PLATFORM
        try {
            # 端末にヘッドレス試験用の設定が残っていても操作画面は表示する。
            $env:QT_QPA_PLATFORM = "windows"
            $env:QT_ROOT = $qt
            $env:PATH = "$qt\bin;$savedPath"
            $gui = Start-Process -FilePath $exe -WorkingDirectory $root -PassThru
            if ($gui.WaitForExit(1000) -and $gui.ExitCode -ne 0) {
                throw "起動用 GUI が異常終了しました (終了コード $($gui.ExitCode))。Qt の DLL を確認してください。"
            }
        } finally {
            $env:PATH = $savedPath
            $env:QT_ROOT = $savedQt
            $env:QT_QPA_PLATFORM = $savedPlatform
        }
    }
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
} finally {
    if ($lock) { $lock.Dispose() }
}
exit 0
