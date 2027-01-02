# kernel-deps.ps1 — vcpkg の HDF5 / Eigen3 の検出・導入と、失敗の理由の表示。
# update-and-build.ps1 と update-and-build.windows.ps1 が読み込んで使う。

$VcpkgTriplet = "x64-windows-static-md"

# 指定した vcpkg に入っていないパッケージの名前を返す (揃っていれば空)。
# 注: 呼び出し側は @( ) で受けること (PowerShell は空の配列を $null にする)。
function Get-MissingVcpkgPackages([string] $vcpkgRoot) {
    if (-not $vcpkgRoot) { return @("hdf5", "eigen3") }
    $inc = Join-Path (Join-Path (Join-Path $vcpkgRoot "installed") $VcpkgTriplet) "include"
    $missing = @()
    if (-not (Test-Path -LiteralPath (Join-Path $inc "hdf5.h")))    { $missing += "hdf5" }
    if (-not (Test-Path -LiteralPath (Join-Path $inc "eigen3")))    { $missing += "eigen3" }
    return $missing
}

# 候補の中から、必要なパッケージが一番多く入っている vcpkg を選ぶ。同じなら先のもの。
# VCPKG_ROOT が立っているだけでは決めない: Visual Studio に付属の vcpkg のように、
# 何も入っていないものを指していることがある。
function Select-VcpkgRoot([string[]] $candidates) {
    $best = $null
    $bestMissing = 99
    foreach ($c in $candidates) {
        if (-not $c) { continue }
        if (-not (Test-Path -LiteralPath (Join-Path $c "scripts/buildsystems/vcpkg.cmake"))) { continue }
        $n = @(Get-MissingVcpkgPackages $c).Count
        if ($n -lt $bestMissing) { $best = $c; $bestMissing = $n }
    }
    return $best
}

# vcpkg のダウンロードは転送途中の切断で再試行しない場合がある。
# 版やハッシュは使用中の vcpkg の定義に従う。旧形式なら vcpkg 自身に任せる。
function Save-VcpkgPowerShell([string] $root) {
    $manifest = Join-Path $root "scripts\vcpkg-tools.json"
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) { return }
    $tools = (Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json).tools
    $tool = $tools | Where-Object { $_.name -eq "powershell-core" -and $_.os -eq "windows" -and $_.arch -eq "x64" } |
        Select-Object -First 1
    if (-not $tool) { return }
    $archive = $tool.archive
    if ($tool.version -notmatch '^\d+\.\d+\.\d+$' -or $archive -ne "PowerShell-$($tool.version)-win-x64.zip" -or
        $tool.url -ne "https://github.com/PowerShell/PowerShell/releases/download/v$($tool.version)/$archive" -or
        $tool.sha512 -notmatch '^[0-9a-f]{128}$') {
        throw "vcpkg の PowerShell 配布情報を確認してください: $manifest"
    }
    $downloads = if ($env:VCPKG_DOWNLOADS) { $env:VCPKG_DOWNLOADS } else { Join-Path $root "downloads" }
    [void][IO.Directory]::CreateDirectory($downloads)
    $path = Join-Path $downloads $archive
    if (-not (Test-Path -LiteralPath $path) -and -not (Test-Path -LiteralPath "$path.part")) {
        # vcpkg 自身の中断ファイルには触れず、最も進んだものを再開用に複製する。
        $pattern = '^' + [regex]::Escape($archive) + '\.\d+\.part$'
        $partial = Get-ChildItem -LiteralPath $downloads -File -Filter "$archive.*.part" |
            Where-Object { $_.Name -match $pattern -and $_.Length -gt 0 } |
            Sort-Object Length -Descending | Select-Object -First 1
        if ($partial) { [IO.File]::Copy($partial.FullName, "$path.part", $false) }
    }
    . "$PSScriptRoot\dependency-download.ps1"
    Save-DependencyFile -Url $tool.url -Destination $path -Hash $tool.sha512 -Algorithm SHA512
}

# clone / bootstrap は最大3回。install は通信失敗が明示された場合に限り再実行する。
function Invoke-VcpkgStep([string] $program, [string[]] $arguments, [switch] $Install) {
    $network = 'curl(?: operation failed with error code |:?\s+\(?)(?:5|6|7|16|18|28|35|52|55|56|92)\b|' +
        'HTTP(?:/\S+| status code| response code)?[: ]+(?:408|429|500|502|503|504)\b|' +
        'could not resolve host|connection (?:reset|timed out|refused)|failed to connect to|failure when receiving data'
    # Windows PowerShell 5.1 では stderr のリダイレクトが ErrorRecord を返す。
    $ErrorActionPreference = "Continue"
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        $retry = -not $Install
        & $program @arguments 2>&1 | ForEach-Object {
            $text = [string]$_
            Write-Host $text
            if ($text -match $network) { $retry = $true }
        }
        if ($LASTEXITCODE -eq 0) { return $true }
        if (-not $retry -or $attempt -eq 3) { return $false }
        Write-Host "  vcpkg の取得処理を再試行します ($($attempt + 1)/3)"
        Start-Sleep -Seconds (2 * $attempt)
    }
}

# vcpkg を用意して HDF5 と Eigen3 を入れる (-SetupVcpkg)。管理者権限は要らない。
# 使える vcpkg のフォルダーを返す。失敗したら $null。
function Install-VcpkgPackages([string] $current) {
    $dest = $current
    # Visual Studio に付属の vcpkg には、この方法 (classic mode) では入れられない
    if (-not $dest -or $dest -like "*\VC\vcpkg*") { $dest = Join-Path $env:USERPROFILE "tools\vcpkg" }
    if (@(Get-MissingVcpkgPackages $dest).Count -eq 0) {
        Write-Host "  HDF5 と Eigen3 は既に $dest に入っています"
        return $dest
    }
    $exe = Join-Path $dest "vcpkg.exe"
    if (-not (Test-Path -LiteralPath $exe)) {
        if (-not (Test-Path -LiteralPath (Join-Path $dest "bootstrap-vcpkg.bat"))) {
            Write-Host "  vcpkg を取得します: $dest"
            if (-not (Invoke-VcpkgStep "git" @("clone", "-q", "--depth", "1", "https://github.com/microsoft/vcpkg.git", $dest))) {
                Fail "vcpkg を取得できませんでした"; return $null
            }
        }
        if (-not (Invoke-VcpkgStep (Join-Path $dest "bootstrap-vcpkg.bat") @("-disableMetrics"))) {
            Fail "vcpkg の準備に失敗しました ($dest)"; return $null
        }
    }
    Write-Host "  HDF5 と Eigen3 を入れます (初回は 10 分以上かかることがあります)"
    try { Save-VcpkgPowerShell $dest }
    catch { Fail "vcpkg 用 PowerShell の取得に失敗しました: $($_.Exception.Message)"; return $null }
    # VCPKG_ROOT が別の vcpkg を指していても、この vcpkg に入れる
    $packages = @("install", "hdf5[core,zlib]:$VcpkgTriplet", "eigen3:$VcpkgTriplet", "--recurse", "--vcpkg-root=$dest")
    if (-not (Invoke-VcpkgStep $exe $packages -Install) -or @(Get-MissingVcpkgPackages $dest).Count -ne 0) {
        Fail "HDF5 / Eigen3 を入れられませんでした ($dest)"
        return $null
    }
    return $dest
}

# ツールチェーンは初回の configure でしか効かない。別の設定で構成した build が
# 残っていると、あとから vcpkg を用意しても読み込まれず、HDF5 が見つからないまま
# になる。キャッシュに書かれた「実際に使った vcpkg」と比べ、違えば作り直す。
# $toolchain が空なら「使わない」が正しい状態。
function Reset-IfToolchainDiffers([string] $bdir, [string] $label, [string] $toolchain) {
    $cache = Join-Path $bdir "CMakeCache.txt"
    if (-not (Test-Path -LiteralPath $cache)) { return }
    $used = ""
    $m = Select-String -LiteralPath $cache -Pattern '^_VCPKG_INSTALLED_DIR:[^=]*=(.*)$' | Select-Object -First 1
    if ($m) { $used = $m.Matches[0].Groups[1].Value.Trim() }
    $want = ""
    if ($toolchain) { $want = ($toolchain -replace '[\\/]scripts[\\/]buildsystems[\\/]vcpkg\.cmake$', '') + "/installed" }
    if (($used -replace '\\', '/').TrimEnd('/') -eq ($want -replace '\\', '/').TrimEnd('/')) { return }
    Warn "[$label] vcpkg の設定が変わったので、ビルドフォルダーを作り直します"
    Remove-Item -LiteralPath $bdir -Recurse -Force -ErrorAction Stop
}

# ログからエラーの箇所だけを取り出す (最大 $max 行)。
function Get-LogErrors([string] $log, [int] $max = 14) {
    $out = @()
    $block = 0          # CMake Error の本文として続けて拾う残りの行数
    foreach ($line in (Get-Content -LiteralPath $log -Encoding UTF8 -ErrorAction SilentlyContinue)) {
        if ($line -match '^CMake Error') { $block = 7 }
        elseif ($line -match '(\berror [A-Z]+\d+\b|\bfatal error\b|: error[ :]|^ninja: error)') {
            if ($block -lt 1) { $block = 1 }
        }
        if ($block -gt 0) {
            if ($line -match '^(Call Stack|-- )') { $block = 0; continue }
            if ($line.Trim()) { $out += $line; $block-- }
            if ($out.Count -ge $max) { break }
        }
    }
    return $out
}

# 失敗したときに、理由と直し方を画面に出す
function Show-FailureReason([string] $log) {
    $lines = @(Get-LogErrors $log)
    foreach ($l in $lines) { Write-Host "      $l" -ForegroundColor DarkYellow }
    # 見つからないと言われたのが HDF5 / Eigen3 で、vcpkg にも無いときだけ案内する
    $missing = @(Get-MissingVcpkgPackages $env:VCPKG_ROOT)
    if ($missing.Count -and (($lines -join "`n") -match '(?i)hdf5|eigen3')) {
        Warn "  $($missing -join ' と ') が vcpkg にありません。-SetupVcpkg を付けて実行すると用意します"
    }
}
