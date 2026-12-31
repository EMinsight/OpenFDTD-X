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
            git clone -q --depth 1 https://github.com/microsoft/vcpkg.git $dest | Out-Host
            if ($LASTEXITCODE -ne 0) { Fail "vcpkg を取得できませんでした"; return $null }
        }
        & (Join-Path $dest "bootstrap-vcpkg.bat") -disableMetrics | Out-Host
        if ($LASTEXITCODE -ne 0) { Fail "vcpkg の準備に失敗しました ($dest)"; return $null }
    }
    Write-Host "  HDF5 と Eigen3 を入れます (初回は 10 分以上かかることがあります)"
    # VCPKG_ROOT が別の vcpkg を指していても、この vcpkg に入れる
    & $exe install "hdf5[core,zlib]:$VcpkgTriplet" "eigen3:$VcpkgTriplet" --recurse "--vcpkg-root=$dest" | Out-Host
    if ($LASTEXITCODE -ne 0 -or @(Get-MissingVcpkgPackages $dest).Count -ne 0) {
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
