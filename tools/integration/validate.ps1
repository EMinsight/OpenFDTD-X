# CTest は外部カーネル未検出でも Passed になる。-V の各テストの出力も照合する。
function Assert-IntegrationLogs {
    param(
        [Parameter(Mandatory)][string]$SelfLog,
        [Parameter(Mandatory)][string]$CTestLog,
        [Parameter(Mandatory)][bool]$ExpectMpi,
        [bool]$ExpectGpuMpi = $false
    )

    $self = @(Get-Content -LiteralPath $SelfLog -Encoding UTF8 -ErrorAction Stop)
    $ctest = @(Get-Content -LiteralPath $CTestLog -Encoding UTF8 -ErrorAction Stop)
    # ofd / ofe / peec は成功時の個別出力がない。未実行を示す行を必ず確認する。
    $skip = @($self -match '\bskipped:|^\s*(SKIP|FAIL):')
    if ($skip.Count) { throw "selftest: $($skip -join '; ') ($SelfLog)" }
    if (@($self -match 'files loaded,').Count -ne 1 -or
        -not ($self -match '^\s*[1-9]\d* files loaded, [1-9]\d* checks, 0 failures\s*$')) {
        throw "selftest の正常終了を確認できません ($SelfLog)"
    }
    foreach ($marker in 'bellhop3d: mode 0,', 'bellhop3d: mode 1,', 'bellhop3d: mode 2,', 'oblique steering') {
        if (-not ($self -match $marker)) { throw "selftest の実行記録がありません: $marker ($SelfLog)" }
    }

    if (@($ctest -match 'tests passed,').Count -ne 1 -or
        -not ($ctest -match '^\s*100% tests passed, 0 tests failed out of [1-9]\d*\s*$')) {
        throw "CTest の正常終了を確認できません ($CTestLog)"
    }
    # -j による出力の混在に対応するため、Passed の行から取得した番号で照合する。
    function Assert-VerboseTest([string]$Name, [string]$Label, [int]$Minimum, [string[]]$Markers) {
        $pattern = '^\s*\d+/\d+ Test\s+#(\d+):\s+' + [regex]::Escape($Name) + '\s+\.*\s+Passed\b'
        $passed = @($ctest -match $pattern)
        if ($passed.Count -ne 1) { throw "$Name の Passed 行が一意に見つかりません ($CTestLog)" }
        $id = [regex]::Match($passed[0], $pattern).Groups[1].Value
        $lines = @($ctest -match "^\s*${id}:" -replace "^\s*${id}:\s*", '')
        $skip = @($lines -match '^(SKIP|FAIL):|\bskipped:')
        if ($Name -eq 'kernel.runner_mpi' -and -not $ExpectGpuMpi) {
            $skip = @($skip -notmatch '^\(gpu\+mpi part skipped:')
        }
        if ($skip.Count) { throw "${Name}: $($skip -join '; ') ($CTestLog)" }
        $summary = @($lines -match "^$Label\s*:\s*\d+ checks,")
        if ($summary.Count -ne 1 -or $summary[0] -notmatch ' (\d+) checks, 0 failures\s*$' -or
            [int]$Matches[1] -lt $Minimum) {
            throw "$Name の検査結果が不足または失敗 (最低 $Minimum 件、ctest -V が必要): $summary ($CTestLog)"
        }
        foreach ($marker in $Markers) {
            if (-not ($lines -match $marker)) { throw "$Name の実行記録がありません: $marker ($CTestLog)" }
        }
    }
    Assert-VerboseTest 'circuit.spice_deck' 'spice_deck' 88 @('^PEEC in SPICE: v = .+, from Zin ')
    Assert-VerboseTest 'import.pcb_peec' 'pcb_peec' 180 @('^microstrip L', '^loop \+ RL:')
    if ($ExpectMpi -or $ExpectGpuMpi) {
        $minimum = if ($ExpectGpuMpi) { 22 } else { 18 }
        Assert-VerboseTest 'kernel.runner_mpi' 'runner mpi' $minimum @('^runner mpi: launcher=\S')
    }
}
