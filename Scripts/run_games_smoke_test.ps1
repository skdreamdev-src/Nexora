<#
.SYNOPSIS
  Smoke-tests the hub's games besides boxing (Reflex Lights, Target Range, Slip Line, Training
  Circuit, Goalkeeper, Corner Quiz, Beat Pads). For each one it starts Nexora on the hub and
  chooses that game there (-NexoraHubLaunch=<Id>), as a player would; -NexoraDrillSmoke then plays
  a short session with the game's scripted player (on a fixed 30 fps game clock, so the result does
  not depend on this PC's frame rate), checks the game's own verdict and the results screen, saves
  Saved\Smoke\Nexora<Id>_Play.png and _Results.png, and exits 0 on PASS.

  -Activity <Id>   one game; default: all seven
  -Packaged        test the packaged build (Packaged\Windows\Nexora.exe) instead of the editor
#>
[CmdletBinding()]
param(
    [string]$Activity = "all",
    [switch]$Packaged,
    [string]$EngineDir = "",
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [int]$TimeoutMinutes = 20
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$games = @("ReflexLights", "TargetRange", "SlipLine", "TrainingCircuit", "Goalkeeper", "CornerQuiz", "BeatPads")
if ($Activity -ne "all") { $games = @($Activity) }
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"

if ($Packaged) {
    $exe = Join-Path $NexoraRepoRoot "Packaged\Windows\Nexora.exe"
    if (-not (Test-Path $exe)) { throw "Packaged game not found: run Scripts\package_game.ps1" }
    $smokeDir = Join-Path $NexoraRepoRoot "Packaged\Windows\Nexora\Saved\Smoke"
} else {
    $engine = Resolve-NexoraEngine -EngineDir $EngineDir
    $exe = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor.exe"
    $smokeDir = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke"
}

$passed = 0
foreach ($id in $games) {
    $log = Join-Path $logDir ("games-smoke-{0}-{1}{2}.log" -f $id, $stamp, $(if ($Packaged) { "-packaged" } else { "" }))
    $shot = Join-Path $smokeDir "Nexora${id}_Results.png"
    if (Test-Path $shot) { Remove-Item $shot -Force }
    $gameArgs = @("-NexoraDrillSmoke", "-NexoraHubLaunch=$id", "-NoNexoraTracking", "-windowed", "-ResX=$ResX", "-ResY=$ResY",
                  "-nosound", "-nosplash", "-unattended", "`"-abslog=$log`"")
    if (-not $Packaged) { $gameArgs = @("`"$NexoraUProject`"", "-game", "-nop4") + $gameArgs }
    $t0 = Get-Date
    $proc = Start-Process -FilePath $exe -ArgumentList $gameArgs -PassThru
    $null = $proc.Handle  # Windows PowerShell 5.1 only reports ExitCode if the handle was opened while running
    if (-not $proc.WaitForExit($TimeoutMinutes * 60 * 1000)) {
        Stop-Process -Id $proc.Id -Force
        Write-Host "$id : timed out after $TimeoutMinutes min (log: $log)"
        continue
    }
    $line = Select-String -Path $log -Pattern "NEXORA_GAME_SMOKE activity=$id result=.*" | Select-Object -Last 1
    $fallbacks = @(Select-String -Path $log -Pattern "Default Material will be used")
    $ok = $proc.ExitCode -eq 0 -and $line -and $line.Matches[0].Value -match "result=PASS" -and $fallbacks.Count -eq 0 -and (Test-Path $shot)
    $minutes = [math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
    if ($line) { Write-Host ("{0}  ({1} min)" -f $line.Matches[0].Value, $minutes) } else { Write-Host "$id : no result line (log: $log)" }
    foreach ($f in $fallbacks) { Write-Host "  default material fallback: $($f.Line)" }
    if (-not (Test-Path $shot)) { Write-Host "  results screenshot missing: $shot" }
    if ($ok) { $passed++ }
}
Write-Host ("GAMES_SMOKE passed={0}/{1}{2}" -f $passed, $games.Count, $(if ($Packaged) { " (packaged)" } else { "" }))
if ($passed -eq $games.Count) { exit 0 }
exit 1
