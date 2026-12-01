<#
.SYNOPSIS
  Runs all automated tests: the motion tracker's pytest suite and the Unreal
  automation tests under "Nexora." (headless, -nullrhi). Build first.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1
  powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1 -SkipPython
#>
[CmdletBinding()]
param(
    [string]$EngineDir = "",
    [string]$Filter = "Nexora.",
    [switch]$SkipPython,
    [switch]$SkipUnreal
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")
$failed = @()

if (-not $SkipPython) {
    $py = Join-Path $NexoraRepoRoot "MotionTracking\.venv\Scripts\python.exe"
    if (-not (Test-Path $py)) {
        Write-Warning "MotionTracking venv missing ($py); see MotionTracking\README.md. Skipping Python tests."
        $failed += "python (venv missing)"
    } else {
        Push-Location (Join-Path $NexoraRepoRoot "MotionTracking")
        try {
            & $py -m pytest -q
            if ($LASTEXITCODE -ne 0) { $failed += "python" }
        } finally { Pop-Location }
    }
}

if (-not $SkipUnreal) {
    $engine = Resolve-NexoraEngine -EngineDir $EngineDir
    $editorCmd = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
    $logDir = Join-Path $NexoraRepoRoot ".build-logs"
    New-Item -ItemType Directory -Force $logDir | Out-Null
    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $log = Join-Path $logDir "ue-tests-$stamp.log"
    $report = Join-Path $logDir "ue-tests-$stamp"

    & $editorCmd $NexoraUProject "-ExecCmds=Automation RunTests $Filter" "-TestExit=Automation Test Queue Empty" `
        "-ReportExportPath=$report" -unattended -nullrhi -nosplash -nosound -nop4 "-abslog=$log" | Out-Null
    $code = $LASTEXITCODE

    $results = Select-String -Path $log -Pattern "Test Completed\. Result=\{(\w+)\}.*Path=\{([^}]+)\}" | ForEach-Object {
        [pscustomobject]@{ Result = $_.Matches[0].Groups[1].Value; Test = $_.Matches[0].Groups[2].Value }
    }
    $results | Sort-Object Test | ForEach-Object { "{0,-8} {1}" -f $_.Result, $_.Test }
    $bad = @($results | Where-Object { $_.Result -ne "Success" })
    Write-Host ("Unreal automation: {0} run, {1} failed (exit {2}, log {3})" -f @($results).Count, $bad.Count, $code, $log)
    if (@($results).Count -eq 0 -or $bad.Count -gt 0 -or $code -ne 0) { $failed += "unreal" }
}

if ($failed.Count -gt 0) {
    Write-Host "FAILED: $($failed -join ', ')"
    exit 1
}
Write-Host "All tests passed."
exit 0
