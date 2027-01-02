# Windows PowerShell 5.1 用。検証済みのファイルだけを最終名で公開する。
function Save-DependencyFile {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Url,
        [Parameter(Mandatory)][string]$Destination,
        [Parameter(Mandatory)][string]$Hash,
        [ValidateSet('SHA256','SHA512')][string]$Algorithm = 'SHA256'
    )
    $ErrorActionPreference = 'Stop'
    $uri = [Uri]$Url
    $protocol = '=https'
    if ($uri.Scheme -ne 'https') {
        # ローカルの切断試験専用。外部配布元はリダイレクト先も HTTPS に限定する。
        if ($Url -notmatch '^http://127\.0\.0\.1:\d+/') { throw '配布元には HTTPS が必要です。' }
        $protocol = '=http'
    }
    $digits = if ($Algorithm -eq 'SHA512') { 128 } else { 64 }
    if ($Hash.Length -ne $digits -or $Hash -notmatch '^[a-f0-9]+$') { throw "$Algorithm の指定が不正です。" }
    $curl = "$env:SystemRoot\System32\curl.exe"
    $dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
    $part = "$dest.part"
    $name = [IO.Path]::GetFileName($dest)
    $lock = [IO.FileStream]::new("$part.lock", 'OpenOrCreate', 'ReadWrite', 'None', 4096, 'DeleteOnClose')
    try {
        if ([IO.File]::Exists($dest)) {
            if ((Get-FileHash -LiteralPath $dest -Algorithm $Algorithm).Hash -eq $Hash) { return }
            throw "既存ファイルの $Algorithm が一致しません: $dest"
        }
        $limit = 5
        for ($attempt = 1; $attempt -le $limit; $attempt++) {
            $offset = if ([IO.File]::Exists($part)) { (Get-Item -LiteralPath $part).Length } else { 0 }
            $resume = @()
            if ($offset) {
                if ((Get-FileHash -LiteralPath $part -Algorithm $Algorithm).Hash -eq $Hash) {
                    [IO.File]::Move($part, $dest)
                    return
                }
                $resume = @('--continue-at', '-')
                Write-Host "  [再開] $name ($offset bytes)"
            }
            $http = & $curl --disable --silent --location --fail --proto $protocol --proto-redir $protocol --connect-timeout 30 --max-time 600 --speed-limit 1 --speed-time 60 @resume --write-out '%{http_code}' --output $part --url $Url
            $rc = $LASTEXITCODE
            $reason = "curl $rc, HTTP $http"
            if ($rc -eq 0 -and $http -in '200','206') {
                if ((Get-FileHash -LiteralPath $part -Algorithm $Algorithm).Hash -eq $Hash) {
                    [IO.File]::Move($part, $dest)
                    return
                }
                [IO.File]::Delete($part)
                if (!$offset) { throw "$name の $Algorithm が一致しません。" }
                $reason = "再開後の $Algorithm 不一致、全量を再取得"
            } elseif ($offset -and ($rc -eq 33 -or $http -eq '416')) {
                # Range 非対応、または配布ファイルの更新で範囲外になった。
                [IO.File]::Delete($part)
                $reason += '、全量を再取得'
            } elseif ($rc -notin 5,6,7,16,18,28,35,52,55,56,92 -and $http -notin '408','425','429','500','502','503','504') {
                throw "取得失敗: $name ($reason)"
            }
            if ($attempt -eq $limit) { throw "取得失敗: $name ($reason、計 $limit 回)" }
            $delay = 1 -shl ($attempt - 1)
            Write-Host "  [再試行] $name ($reason) $delay 秒後に $($attempt + 1)/$limit"
            Start-Sleep -Seconds $delay
        }
    } finally {
        $lock.Dispose()
    }
}
