# GUI のビルド・DLL 配置が完了してから呼ぶ。ログは毎回新しい場所に残す。
function Invoke-GuiTests {
    $d = Join-Path $Root $dirOf.gui
    $bdir = Join-Path $d "build"
    $logs = Join-Path $bdir ("integration-" + (Get-Date -Format "yyyyMMdd-HHmmss-fff"))
    New-Item -ItemType Directory -Path $logs -ErrorAction Stop | Out-Null
    Head "テスト ($logs)"
    if (-not $env:COMPUTERNAME) { $env:COMPUTERNAME = [Environment]::MachineName }
    $env:QT_QPA_PLATFORM = "offscreen"
    $env:OMP_NUM_THREADS = "2"
    $bins = @{
        OFDX_OFD_BIN     = "$($dirOf.ofd)\bin\ofd.exe"
        OFDX_ORCWA_BIN   = "$($dirOf.orcwa)\bin\orcwa.exe"
        OFDX_BELLHOP_BIN = "$($dirOf.bellhop)\bin\bellhopcxx.exe"
        OFDX_PEEC_BIN    = "$($dirOf.peec)\bin\peec.exe"
        OFDX_OFE_BIN     = "$($dirOf.fem)\bin\ofe.exe"
    }
    foreach ($key in $bins.Keys) {
        $path = Join-Path $Root $bins[$key]
        if (Test-Path -LiteralPath $path -PathType Leaf) { Set-Item "Env:$key" $path }
        elseif ($integration) { throw "カーネル未検出: $path" }
    }
    # インストール前から開いているシェルでもユーザー設定を参照する。
    foreach ($homeDir in @($env:NGSPICE_HOME, [Environment]::GetEnvironmentVariable("NGSPICE_HOME","User"))) {
        if ($homeDir -and (Test-Path -LiteralPath "$homeDir\bin\ngspice.exe" -PathType Leaf)) {
            $env:PATH = "$homeDir\bin;$env:PATH"
            break
        }
    }
    $spice = Get-Command ngspice.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($spice) { Write-Host "  ngspice: $($spice.Source)" }
    elseif ($integration) { Record "NG" "ngspice" "PATH または NGSPICE_HOME を確認してください" }

    Push-Location -LiteralPath $d -ErrorAction Stop
    try {
        $selfLog = Join-Path $logs "selftest.log"
        $ctLog = Join-Path $logs "ctest.log"
        $self = Join-Path $bdir "ofdx_selftest.exe"
        if (-not (Test-Path -LiteralPath $self -PathType Leaf)) { throw "$self がありません" }
        Write-Host "  [gui] selftest (OpenFDTD / OpenRCWA / bellhopcuda / OpenPEEC / OpenFEM)"
        # selftest は PATH に mpiexec がない時だけ MSMPI_BIN 探索も検査する。
        # MPI 実行を伴う CTest にはビルド時の PATH を戻す。
        $buildPath = $env:PATH
        try {
            if ($env:MSMPI_BIN) {
                $env:PATH = ($buildPath.Split(";") | Where-Object {
                    $_.Trim('"').TrimEnd("\","/") -ne $env:MSMPI_BIN.TrimEnd("\","/")
                }) -join ";"
            }
            $selfRc = Invoke-Logged $selfLog $false @($self)
        } finally { $env:PATH = $buildPath }
        if ($selfRc -eq 0) {
            Record "OK" "gui/selftest" (Get-Content -LiteralPath $selfLog -Tail 1)
        } else { Record "NG" "gui/selftest" $selfLog }

        if ($integration) {
            $bpm = Join-Path $Root $dirOf.obpm
            $cases = [ordered]@{
                "acoustics" = @("$bdir\acoustics_check.exe",(Join-Path $Root $dirOf.acoustics),"$logs\acoustics")
                "bpm-cpu" = @("$bdir\bpm_check.exe",$bpm,"cpu",$logs)
            }
            if ($cfgList -contains "cuda") { $cases["bpm-gpu"] = @("$bdir\bpm_check.exe",$bpm,"gpu",$logs) }
            foreach ($name in $cases.Keys) {
                Write-Host "  [integration] $name"
                $log = Join-Path $logs "$name.log"
                if (-not (Test-Path -LiteralPath $cases[$name][0] -PathType Leaf)) {
                    Record "NG" $name "実行ファイル未検出: $($cases[$name][0])"
                    continue
                }
                if ((Invoke-Logged $log $false $cases[$name]) -eq 0) {
                    Record "OK" $name (Get-Content -LiteralPath $log -Tail 1)
                } else { Record "NG" $name $log }
            }
        }
        # project_open は Windows の配色、viewport_camera は等倍 DPI が必要。
        $env:QT_QPA_PLATFORM = "windows:dpiawareness=0"
        Write-Host "  [gui] CTest (ngspice / PEEC / MPI)"
        if (-not (Get-Command ctest -ErrorAction SilentlyContinue)) { throw "ctest 未検出" }
        $rc = Invoke-Logged $ctLog $false @("ctest","--test-dir",$bdir,"-j","$([Math]::Min(4,$Jobs))","-V","--no-tests=error")
        if ($rc -eq 0) {
            Record "OK" "gui/ctest" ((Select-String -LiteralPath $ctLog -Pattern "tests passed" | Select-Object -Last 1).Line)
        } else { Record "NG" "gui/ctest" $ctLog }
        if ($integration) {
            . "$PSScriptRoot\validate.ps1"
            Assert-IntegrationLogs $selfLog $ctLog ($cfgList -contains "mpi") ($cfgList -contains "cuda-mpi")
            Record "OK" "integration/logs" "カーネル・ngspice 連携の実行を確認"
        }
    } finally { Pop-Location }
}
