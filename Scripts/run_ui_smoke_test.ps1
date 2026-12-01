<#
.SYNOPSIS
  UI smoke test: starts the game with -NexoraUiSmoke. The game drives its real menus with
  simulated key presses: first-run safety screen, hub, a settings change (saved and applied),
  calibration, controls, starting the fight from the hub, pause and resume, early end,
  results and back to the hub. Screenshots: UnrealProject\Saved\Smoke\NexoraUi_<screen>.png.
  The player's settings are restored afterwards. Exits 0 on PASS.
#>
[CmdletBinding()]
param(
    [string]$EngineDir = "",
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [int]$TimeoutMinutes = 40
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$editor = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor.exe"
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("ui-smoke-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))
$shot = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke\NexoraUi_Hub.png"
if (Test-Path $shot) { Remove-Item $shot -Force }

$args = @("`"$NexoraUProject`"", "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-NexoraUiSmoke", "-NoNexoraTracking",
          "-nosound", "-nosplash", "-unattended", "-nop4", "`"-abslog=$log`"")
$proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru
$null = $proc.Handle  # Windows PowerShell 5.1 only reports ExitCode if the handle was opened while running
if (-not $proc.WaitForExit($TimeoutMinutes * 60 * 1000)) {
    Stop-Process -Id $proc.Id -Force
    Write-Host "Smoke test timed out after $TimeoutMinutes min (log: $log)"
    exit 2
}
$result = Select-String -Path $log -Pattern "NEXORA_UI_SMOKE result=.*" | Select-Object -Last 1
Select-String -Path $log -Pattern "NEXORA_UI_SMOKE step: .*" | ForEach-Object { "  " + $_.Matches[0].Value }
if ($result) { $result.Matches[0].Value } else { Write-Host "No NEXORA_UI_SMOKE result line in the log." }
Write-Host ("Exit code {0}; screenshot {1}; log {2}" -f $proc.ExitCode, ($(if (Test-Path $shot) { $shot } else { "MISSING" })), $log)
if ($proc.ExitCode -eq 0 -and $result -and $result.Matches[0].Value -match "result=PASS") { exit 0 }
exit 1
