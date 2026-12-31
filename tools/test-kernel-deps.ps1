# test-kernel-deps.ps1 — kernel-deps.ps1 の検査 (何もダウンロードしない)。
#   powershell -ExecutionPolicy Bypass -File tools\test-kernel-deps.ps1
# -BuildDir と -VcpkgRoot は CI 用: その vcpkg で構成した本物の build を渡す。
param([string] $BuildDir, [string] $VcpkgRoot)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$script:said = @()
function Warn($text) { $script:said += $text }
function Fail($text) { $script:said += $text }
. (Join-Path $here "kernel-deps.ps1")

$script:failures = 0
function Check($ok, $what) {
    if ($ok) { Write-Host "ok   $what" } else { Write-Host "FAIL $what"; $script:failures++ }
}
function New-Vcpkg($dir, [string[]] $packages) {
    $b = Join-Path $dir "scripts/buildsystems"
    New-Item -ItemType Directory -Force -Path $b | Out-Null
    Set-Content -LiteralPath (Join-Path $b "vcpkg.cmake") -Value "# test"
    $inc = Join-Path $dir "installed/x64-windows-static-md/include"
    New-Item -ItemType Directory -Force -Path $inc | Out-Null
    if ($packages -contains "hdf5")   { Set-Content -LiteralPath (Join-Path $inc "hdf5.h") -Value "" }
    if ($packages -contains "eigen3") { New-Item -ItemType Directory -Force -Path (Join-Path $inc "eigen3") | Out-Null }
}

$tmp = Join-Path ([IO.Path]::GetTempPath()) ("ofdx-deps-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $tmp | Out-Null
try {
    # 構文: 一括ビルドのスクリプトが読めること
    foreach ($f in "kernel-deps.ps1", "update-and-build.ps1", "update-and-build.windows.ps1") {
        $e = $null
        [void][Management.Automation.Language.Parser]::ParseFile((Join-Path $here $f), [ref]$null, [ref]$e)
        Check ($e.Count -eq 0) "$f has no syntax errors"
    }

    # vcpkg の選び方
    $empty = Join-Path $tmp "VS dir/VC/vcpkg"; $half = Join-Path $tmp "half"; $full = Join-Path $tmp "full"
    New-Vcpkg $empty @(); New-Vcpkg $half @("hdf5"); New-Vcpkg $full @("hdf5", "eigen3")
    Check ((Select-VcpkgRoot @($empty, $null, "", (Join-Path $tmp "none"), $half, $full)) -eq $full) "the vcpkg that has the packages wins over an empty one"
    Check ((Select-VcpkgRoot @($half, $empty)) -eq $half) "otherwise the one with more packages"
    Check ((Select-VcpkgRoot @($full, $full)) -eq $full) "the first one wins a tie"
    Check ($null -eq (Select-VcpkgRoot @((Join-Path $tmp "none")))) "no vcpkg is not an error"
    Check ((@(Get-MissingVcpkgPackages $empty) -join ",") -eq "hdf5,eigen3") "both packages are reported as missing"
    Check (@(Get-MissingVcpkgPackages $full).Count -eq 0) "nothing is missing"
    Check ((Install-VcpkgPackages $full) -eq $full) "nothing is installed when it is all there"

    # 古い設定の build
    $b = Join-Path $tmp "build-cpu"; $cache = Join-Path $b "CMakeCache.txt"
    $tc = "$full\scripts\buildsystems\vcpkg.cmake"
    function New-Build($line) {
        New-Item -ItemType Directory -Force -Path $b | Out-Null
        Set-Content -LiteralPath $cache -Value @("CMAKE_GENERATOR:INTERNAL=Ninja", $line)
    }
    New-Build ""
    Reset-IfToolchainDiffers $b "t" $tc
    Check (-not (Test-Path -LiteralPath $b)) "a build configured without vcpkg is redone"
    New-Build ("_VCPKG_INSTALLED_DIR:PATH=" + ($empty -replace '\\', '/') + "/installed")
    Reset-IfToolchainDiffers $b "t" $tc
    Check (-not (Test-Path -LiteralPath $b)) "a build of another vcpkg is redone"
    New-Build ("_VCPKG_INSTALLED_DIR:PATH=" + ($full -replace '\\', '/') + "/installed")
    Reset-IfToolchainDiffers $b "t" $tc
    Check (Test-Path -LiteralPath $b) "a build of this vcpkg is kept"
    Reset-IfToolchainDiffers $b "t" ""
    Check (-not (Test-Path -LiteralPath $b)) "a build that should not use vcpkg is redone"
    New-Build ""
    Reset-IfToolchainDiffers $b "t" ""
    Check (Test-Path -LiteralPath $b) "a build without vcpkg is kept when none is wanted"

    # 失敗の理由 (CMake の実際の文面)
    $log = Join-Path $tmp "x.log"
    Set-Content -LiteralPath $log -Encoding UTF8 -Value @(
        "-- Found OpenMP: TRUE",
        "CMake Error at C:/cmake/FindPackageHandleStandardArgs.cmake:230 (message):",
        "  Could NOT find HDF5 (missing: HDF5_LIBRARIES HDF5_INCLUDE_DIRS C)",
        "Call Stack (most recent call first):",
        "  C:/cmake/FindHDF5.cmake:1000 (find_package_handle_standard_args)",
        "", "",
        "-- Configuring incomplete, errors occurred!")
    $e = @(Get-LogErrors $log)
    Check ($e.Count -eq 2 -and $e[1] -match "Could NOT find HDF5") "the reason is picked out of the log"
    $env:VCPKG_ROOT = $empty; $script:said = @()
    Show-FailureReason $log
    Check (($script:said -join "") -match "-SetupVcpkg") "the way to fix it is shown"
    $env:VCPKG_ROOT = $full; $script:said = @()
    Show-FailureReason $log
    Check ($script:said.Count -eq 0) "no such advice when the packages are there"
    Set-Content -LiteralPath $log -Encoding UTF8 -Value @("[1/2] Building", "a.cpp(3): error C2065: 'x': undeclared", "ninja: build stopped")
    Check (@(Get-LogErrors $log).Count -eq 1) "a compiler error is one line"
    Check (@(Get-LogErrors (Join-Path $tmp "no.log")).Count -eq 0) "a missing log is not an error"
    if ($BuildDir) {
        Check (Test-Path -LiteralPath (Join-Path $BuildDir "CMakeCache.txt")) "the real build is configured"
        Check (@(Get-MissingVcpkgPackages $VcpkgRoot) -notcontains "hdf5") "HDF5 is found in the real vcpkg"
        # 本物は消さないよう、キャッシュだけを写して試す
        New-Item -ItemType Directory -Force -Path $b | Out-Null
        Copy-Item -LiteralPath (Join-Path $BuildDir "CMakeCache.txt") -Destination $cache -Force
        Reset-IfToolchainDiffers $b "t" "$VcpkgRoot\scripts\buildsystems\vcpkg.cmake"
        Check (Test-Path -LiteralPath $b) "a real build of this vcpkg is kept"
    }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force
}
Write-Host "$($script:failures) failures"
exit $script:failures
