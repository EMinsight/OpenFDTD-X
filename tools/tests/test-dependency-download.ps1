# Windows PowerShell 5.1。Python 3 標準ライブラリの localhost サーバーだけを利用する。
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\dependency-download.ps1"
. "$PSScriptRoot\..\kernel-deps.ps1"

function Assert-Download([bool]$Condition, [string]$Reason) {
    if (!$Condition) { throw $Reason }
}

function Test-Transfer([string]$Case, [string]$Expected, [string]$Seed = '',
                       [switch]$Fail, [switch]$BadHash, [switch]$Sha512) {
    $target = Join-Path $work "$Case.bin"
    $part = "$target.part"
    if ($Seed -eq 'cached') { Copy-Item -LiteralPath $fixture -Destination $target }
    if ($Seed -eq 'prefix') { Copy-Item -LiteralPath $prefix -Destination $part }
    if ($Seed -eq 'corrupt') {
        $bytes = [IO.File]::ReadAllBytes($prefix)
        $bytes[0] = 255
        [IO.File]::WriteAllBytes($part, $bytes)
    }
    $params = @{ Url = "$base/$Case"; Destination = $target; Hash = $sha256 }
    if ($Sha512) { $params.Algorithm = 'SHA512'; $params.Hash = $digest512 }
    if ($BadHash) { $params.Hash = '0' * 64 }
    $caught = $null
    $output = @()
    try { $output = @(Save-DependencyFile @params) } catch { $caught = $_ }
    if (!$Fail -and $caught) { throw $caught }
    Assert-Download ($output.Count -eq 0) "$Case : unexpected pipeline output"
    if ($Fail) {
        Assert-Download ($null -ne $caught) "$Case : expected a terminating error"
        Assert-Download (!(Test-Path -LiteralPath $target)) "$Case : published invalid file"
    } else {
        Assert-Download ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -eq $sha256) "$Case : bad content"
        Assert-Download (!(Test-Path -LiteralPath $part)) "$Case : stale .part"
    }
    # HEAD を GET と数えない。既存ファイルの再利用では HEAD すら許可しない。
    $requests = @(Get-Content -LiteralPath "$work\requests.txt" -Encoding ASCII | Where-Object { $_ -like "$Case *" })
    $actual = @($requests -match "^$Case GET " -replace "^$Case GET ", '') -join ', '
    if ($Seed -eq 'cached') { Assert-Download (!$requests.Count) "$Case : unexpected network request" }
    Assert-Download ($actual -eq $Expected) "$Case : expected [$Expected], got [$actual]"
    Write-Host "PASS $Case [$actual]"
}

# ランチャーではなく実体を起動し、終了時にサーバー自身を停止できるようにする。
if (Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue) {
    $python = & py.exe -3 -I -c 'import sys; print(sys.executable)'
} else {
    $python = (Get-Command python.exe -CommandType Application | Select-Object -First 1).Source
}
$temp = [IO.Path]::GetTempPath()
$name = 'ofdx-download-' + [guid]::NewGuid().ToString('N')
$work = (New-Item -ItemType Directory -Path (Join-Path $temp $name)).FullName
$server = $null
try {
    $server = Start-Process -FilePath $python -ArgumentList @('-I', ('"{0}\dependency_server.py"' -f $PSScriptRoot)) `
        -WorkingDirectory $work -WindowStyle Hidden -PassThru
    $watch = [Diagnostics.Stopwatch]::StartNew()
    while (!(Test-Path -LiteralPath "$work\port.txt")) {
        if ($server.HasExited -or $watch.Elapsed.TotalSeconds -gt 20) { throw '試験サーバーの起動に失敗しました' }
        Start-Sleep -Milliseconds 50
    }
    $port = [int](Get-Content -LiteralPath "$work\port.txt" -Encoding ASCII)
    $base = "http://127.0.0.1:$port"
    $fixture = "$work\fixture.bin"
    $prefix = "$work\prefix.bin"
    $range = 'bytes={0}-' -f (Get-Item -LiteralPath $prefix).Length
    $sha256 = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    $digest512 = (Get-FileHash -LiteralPath $fixture -Algorithm SHA512).Hash
    Test-Transfer drop "- 200, $range 206"
    Test-Transfer ignore "$range 200, - 200" prefix
    Test-Transfer reject "$range 416, - 200" prefix
    Test-Transfer repair "$range 206, - 200" corrupt
    Test-Transfer mismatch '- 200' -BadHash -Fail
    Test-Transfer badresume "$range 206, - 200" prefix -BadHash -Fail
    Test-Transfer cached '' cached
    Test-Transfer missing '- 404' -Fail
    Test-Transfer busy '- 503, - 200'
    Test-Transfer sha512 '- 200' -Sha512

    # vcpkg の標準エラーを再現。初回失敗をすべて再試行してしまう実装も検出する。
    $command = "$work\vcpkg-test.cmd"
    @'
@echo off
if exist "%~dp0%1.count" (
    echo again>>"%~dp0%1.count"
    exit /b 0
)
echo first>"%~dp0%1.count"
if "%1"=="network" (
    echo error: curl operation failed with error code 56 ^(Failure when receiving data from the peer^). 1>&2
) else (
    echo error: building hdf5 failed 1>&2
)
exit /b 1
'@ | Set-Content -LiteralPath $command -Encoding ASCII
    Assert-Download (Invoke-VcpkgStep $command @('network') -Install) 'vcpkg curl 56 not recovered'
    Assert-Download (@(Get-Content "$work\network.count").Count -eq 2) 'expected one retry'
    Assert-Download (!(Invoke-VcpkgStep $command @('build') -Install)) 'vcpkg compilation error ignored'
    Assert-Download (@(Get-Content "$work\build.count").Count -eq 1) 'unexpected build retry'
    Write-Host 'PASS vcpkg: curl 56 retried, build failure not retried'
} finally {
    if ($server) {
        if (!$server.HasExited) { $server.Kill(); $server.WaitForExit() }
        $server.Dispose()
    }
    if ($work -eq (Join-Path $temp $name)) { Remove-Item -LiteralPath $work -Recurse -Force }
}
