# Test hygiene for the PowerShell harnesses: tests/hygiene/hygiene.py does the work (one set of rules for every test).
# Dot-source it:   . (Join-Path $PSScriptRoot 'tests\hygiene\hygiene.ps1')      (from tests\e2e: '..\hygiene\hygiene.ps1')
#
#   Invoke-TestTidy -Folder <out> -Failed:$failed [-Keep a,b]  # end of a run, success OR failure: the evidence (logs, newest
#                                                              # screenshots) zipped into <out>\evidence.zip when it failed,
#                                                              # then only the reports stay (*.md, small top-level *.json/*.txt/*.log)
#   Remove-TestTemp <path> [<path>...]                         # a throwaway profile or copy, never through a junction
#   Remove-StaleTestTemp '<prefix>'                            # %TEMP%\<prefix>* left by earlier runs (untouched for 12 h)
#   Test-TestCache                                             # the 10 GB guard: loud banner + build\test-cache-alert.md
#
# Only folders under this checkout's build\ or under %TEMP% are cleaned (anything else is refused, said, and left alone).
# BROWSER_TEST_KEEP=1 keeps everything. Why: 26 Nov 2026, 54 GB of test copies piled up on C: in one day.

$HygieneScript = Join-Path $PSScriptRoot 'hygiene.py'

function Invoke-HygienePy([string[]]$HygieneArgs) {
    $py = Get-Command python -ErrorAction SilentlyContinue
    if (-not $py) { Write-Warning "hygiene: python not found, nothing cleaned ($($HygieneArgs -join ' '))"; return }
    # the callers run with $ErrorActionPreference = 'Stop': a line on stderr must never stop their test
    $before = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { & $py.Source -I $HygieneScript @HygieneArgs 2>&1 | ForEach-Object { "$_" } }
    finally { $ErrorActionPreference = $before }
}

function Invoke-TestTidy {
    param([Parameter(Mandatory)][string]$Folder, [switch]$Failed, [string[]]$Keep = @())
    $a = @('tidy', $Folder, '--failed', $(if ($Failed) { '1' } else { '0' }))
    if ($Keep.Count) { $a += @('--keep') + $Keep }
    Invoke-HygienePy $a
}

function Remove-TestTemp {
    param([Parameter(Mandatory, ValueFromRemainingArguments)][string[]]$Path)
    $existing = @($Path | Where-Object { $_ -and (Test-Path -LiteralPath $_) })
    if ($existing.Count) { Invoke-HygienePy (@('remove') + $existing) }
}

function Remove-StaleTestTemp {
    # %TEMP%\<prefix>* folders nothing touched for 12 h: left by an earlier run of the same script that stopped early
    # (a PowerShell script that exits half-way never reaches its own clean-up). A run still going is younger: untouched.
    param([Parameter(Mandatory)][string[]]$Prefix, [double]$Hours = 12)
    Invoke-HygienePy (@('sweep', '--hours', "$Hours", '--prefix') + $Prefix)
}

function Test-TestCache {
    param([double]$LimitGb = 0)
    if ($LimitGb -gt 0) { Invoke-HygienePy @('guard', '--limit-gb', "$LimitGb") } else { Invoke-HygienePy @('guard') }
}
