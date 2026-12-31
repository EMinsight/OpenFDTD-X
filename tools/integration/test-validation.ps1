# 実行例: .\tools\integration\test-validation.ps1 .\build\integration-20261231-151300-000
# 成功した一括試験の selftest.log / ctest.log は読み取り専用。カーネルの再実行は不要。
param([Parameter(Mandatory)][string]$LogDir)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\validate.ps1"
$selfText = Get-Content -LiteralPath (Join-Path $LogDir 'selftest.log') -Raw -Encoding UTF8
$ctText = Get-Content -LiteralPath (Join-Path $LogDir 'ctest.log') -Raw -Encoding UTF8
$mpi = $ctText -match 'runner mpi: launcher='
$gpu = $mpi -and $ctText -notmatch 'gpu\+mpi part skipped:'

function Test-LogCase($name, $self, $ctest, $expected, $requireMpi = $mpi, $requireGpu = $gpu) {
    Set-Content -LiteralPath $selfCopy -Value $self -Encoding UTF8
    Set-Content -LiteralPath $ctCopy -Value $ctest -Encoding UTF8
    try {
        Assert-IntegrationLogs $selfCopy $ctCopy $requireMpi $requireGpu
    } catch {
        if (-not $expected -or $_.Exception.Message -notmatch $expected) { throw }
        Write-Host "PASS $name"
        return
    }
    if ($expected) { throw "異常を検出できませんでした: $name" }
    Write-Host "PASS $name"
}

$ctCopy = $null
$selfCopy = [IO.Path]::GetTempFileName()
try {
    $ctCopy = [IO.Path]::GetTempFileName()
    Test-LogCase 'original' $selfText $ctText ''
    Test-LogCase 'OpenFEM skipped' ("(ofe integration skipped: set OFDX_OFE_BIN to run)`n" + $selfText) $ctText 'ofe integration skipped'
    Test-LogCase 'missing RCWA' ($selfText.Replace('oblique steering', '')) $ctText 'oblique steering'
    Test-LogCase 'failed selftest' ($selfText.Replace('0 failures','1 failures')) $ctText 'selftest'
    Test-LogCase 'missing CTest summary' $selfText ($ctText.Replace('100% tests passed','')) 'CTest'
    Test-LogCase 'missing Zin' $selfText ($ctText.Replace('PEEC in SPICE:', '')) 'PEEC in SPICE'
    Test-LogCase 'short SPICE test' $selfText ($ctText -replace 'spice_deck: \d+ checks','spice_deck: 61 checks') 'circuit\.spice_deck'
    # 集計行や Passed を残したまま、実行スキップの行だけを挿入する。
    $spice = $ctText -replace '(?m)^(\s*\d+:\s*)spice_deck:', ('${1}SKIP: ngspice runs' + "`n" + '${1}spice_deck:')
    Test-LogCase 'ngspice skipped' $selfText $spice 'SKIP: ngspice'
    $pcb = $ctText -replace '(?m)^(\s*\d+:\s*)pcb_peec:', ('${1}SKIP: FDTD runs' + "`n" + '${1}pcb_peec:')
    Test-LogCase 'FDTD skipped' $selfText $pcb 'SKIP: FDTD'
    $noMpi = $ctText.Replace('runner mpi: launcher=', '(runner mpi test skipped: launcher=')
    Test-LogCase 'optional MPI' $selfText $noMpi '' $false $false
    Test-LogCase 'required MPI' $selfText $noMpi 'kernel\.runner_mpi' $true $false
    if ($mpi) {
        $cpu = $ctText -replace '(?m)^(\s*\d+:\s*)runner mpi: \d+ checks', ('${1}(gpu+mpi part skipped: ofd_cuda_mpi not found)' + "`n" + '${1}runner mpi: 18 checks')
        Test-LogCase 'CPU MPI' $selfText $cpu '' $true $false
        Test-LogCase 'required GPU MPI' $selfText $cpu 'gpu\+mpi part skipped' $true $true
    }
} finally {
    Remove-Item -LiteralPath $selfCopy -Force
    if ($ctCopy) { Remove-Item -LiteralPath $ctCopy -Force }
}
