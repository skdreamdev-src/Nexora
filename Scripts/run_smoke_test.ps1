<#
.SYNOPSIS
  Launch smoke test: starts the game (uncooked, -game) on the default map with
  -NexoraSmokeTest. ANexoraBoxingGameMode plays a short scripted fight, saves
  UnrealProject\Saved\Smoke\NexoraSmoke.png and exits with 0 (PASS) or 1 (FAIL).
  Needs a GPU and a desktop session. The first run also compiles shaders (slow).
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
$log = Join-Path $logDir ("smoke-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))
$shot = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke\NexoraSmoke.png"
if (Test-Path $shot) { Remove-Item $shot -Force }

$args = @("`"$NexoraUProject`"", "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-NexoraSmokeTest",
          "-nosound", "-nosplash", "-unattended", "-nop4", "`"-abslog=$log`"")
$proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru
$null = $proc.Handle  # Windows PowerShell 5.1 only reports ExitCode if the handle was opened while running
if (-not $proc.WaitForExit($TimeoutMinutes * 60 * 1000)) {
    Stop-Process -Id $proc.Id -Force
    Write-Host "Smoke test timed out after $TimeoutMinutes min (log: $log)"
    exit 2
}
$result = Select-String -Path $log -Pattern "NEXORA_SMOKE_TEST result=.*" | Select-Object -Last 1
if ($result) { $result.Matches[0].Value } else { Write-Host "No NEXORA_SMOKE_TEST result line in the log." }
Write-Host ("Exit code {0}; screenshot {1}; log {2}" -f $proc.ExitCode, ($(if (Test-Path $shot) { $shot } else { "MISSING" })), $log)
# A material missing a usage its mesh needs (skeletal mesh, morph targets) is recompiled on every
# launch here and renders as the default material in a cooked game.
$fallbacks = @(Select-String -Path $log -Pattern "Default Material will be used")
foreach ($f in $fallbacks) { Write-Host "Default material fallback: $($f.Line)" }
if ($proc.ExitCode -eq 0 -and $result -and $result.Matches[0].Value -match "result=PASS" -and $fallbacks.Count -eq 0) { exit 0 }
exit 1
