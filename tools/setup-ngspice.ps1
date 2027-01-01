# Windows 版 ngspice 47 を新しいフォルダーに配置する。環境変数の登録は呼び出し側で行う。
function Install-Ngspice([string]$Destination) {
    $ErrorActionPreference = "Stop"
    if ([string]::IsNullOrWhiteSpace($Destination)) { throw "ngspice の配置先を指定してください" }
    $target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
    if (Test-Path -LiteralPath $target) { throw "既存の配置先は変更しません: $target" }
    $parent = [IO.Path]::GetDirectoryName($target.TrimEnd('\', '/'))
    $curl = Join-Path $env:SystemRoot "System32\curl.exe"
    if (-not (Test-Path -LiteralPath $curl -PathType Leaf)) { throw "curl.exe が見つかりません: $curl" }

    # 配布物の差し替えやミラーの HTML 応答を、実行・展開前に検出する。
    function Get-NgspiceFile($Url, $Path, $Hash) {
        & $curl --proto "=https" --fail --silent --show-error --location --retry 2 --connect-timeout 30 --max-time 300 --output $Path $Url
        if ($LASTEXITCODE -ne 0) { throw "取得失敗 (curl $LASTEXITCODE): $Url" }
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash -ne $Hash) {
            throw "SHA-256 不一致: $Url"
        }
    }

    # 同じボリューム内で検証済みのディレクトリを移動し、既存の内容とは混ぜない。
    $stage = Join-Path $parent (".ngspice-" + [Guid]::NewGuid().ToString("N"))
    [void][IO.Directory]::CreateDirectory($stage)
    try {
        Write-Host "ngspice 47 (Windows x64) を取得しています..."
        $archive = Join-Path $stage "ngspice-47_64.7z"
        Get-NgspiceFile "https://downloads.sourceforge.net/project/ngspice/ng-spice-rework/47/ngspice-47_64.7z" `
            $archive "59225971BD68CDD1199443649AA4615A9E6D684933F205AB49006A3942518F5A"
        # Windows 付属の tar は日本語環境で一部のファイル名を読み取れないため 7zr を一時利用する。
        $extractor = Join-Path $stage "7zr.exe"
        Get-NgspiceFile "https://github.com/ip7z/7zip/releases/download/26.07/7zr.exe" `
            $extractor "62EAEFC9B69B9E9946438F552BA465521988C10611ED5E703E6BBB15747F2BEB"
        & $extractor x -y "-o$stage" $archive | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "ngspice の展開失敗 (7zr $LASTEXITCODE)" }
        $root = Join-Path $stage "Spice64"
        foreach ($file in "bin\ngspice.exe", "bin\ngspice_con.exe", "share\ngspice\scripts\spinit") {
            if (-not (Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) {
                throw "ngspice のファイルが不足しています: $file"
            }
        }
        [IO.Directory]::Move($root, $target)
    } finally {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Continue
    }
}
