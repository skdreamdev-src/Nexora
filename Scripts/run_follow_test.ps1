<#
.SYNOPSIS
  End-to-end camera test: do the virtual arms move as the player does?

  The real tracker (pose detection on pictures) watches a recorded player instead of a webcam
  (MotionTracking\tools\render_test_player.ps1: a filmed character whose true joint positions are
  known), the real game runs and draws the arms, and follow_compare.py compares every drawn glove
  with where that hand truly was at that moment: accuracy, delay, and which moves were recognised.

  -Exe         the packaged game (default: the editor build with -game)
  -Python/-TrackerScript  another tracker, e.g. the one bundled in the portable build
#>
[CmdletBinding()]
param(
    [string[]]$Activity = @("Boxing"),
    [string]$Exe = "",
    [string]$Python = "",
    [string]$TrackerScript = "",
    [string]$Video = "",
    [int]$Seconds = 26,
    [int]$Port = 47787,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [string]$SmokeDir = "",
    [string[]]$GameArgs = @()
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")
$trackDir = Join-Path $NexoraRepoRoot "MotionTracking"
if (-not $Video) { $Video = Join-Path $env:TEMP "nexora_test_player\frames" }
if (-not (Test-Path $Video)) { throw "no test player: run MotionTracking\tools\render_test_player.ps1" }
$trackArgs = @("-m", "nexora_tracking")
if ($TrackerScript) { $trackArgs = @("-I", "`"$TrackerScript`""); $trackDir = Split-Path $TrackerScript }
if (-not $Python) { $Python = Join-Path $trackDir ".venv\Scripts\python.exe" }
$editor = $null
if (-not $Exe) { $editor = Join-Path (Resolve-NexoraEngine) "Engine\Binaries\Win64\UnrealEditor.exe" }
if (-not $SmokeDir) { $SmokeDir = Join-Path $NexoraRepoRoot $(if ($Exe) { "Packaged\Windows\Nexora\Saved\Smoke" } else { "UnrealProject\Saved\Smoke" }) }
$logs = Join-Path $NexoraRepoRoot ".build-logs"
$failed = 0
foreach ($id in $Activity) {
    foreach ($f in "SmokeResults.txt", "PoseLog.csv") { $p = Join-Path $SmokeDir $f; if (Test-Path $p) { Remove-Item $p -Force } }
    $tlog = Join-Path $logs "follow-tracker-$id.log"
    $args1 = $trackArgs + @("run", "--port", "$Port", "--video", "`"$Video`"")
    $tracker = Start-Process -FilePath $Python -ArgumentList $args1 -WorkingDirectory $trackDir -WindowStyle Hidden -PassThru -RedirectStandardError $tlog -RedirectStandardOutput "$tlog.out"
    $null = $tracker.Handle
    try {
        $g = @("-NexoraFollowSmoke=$Seconds", "-NexoraHubLaunch=$id", "-NexoraPoseLog", "-NexoraTrackingPort=$Port", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-nosound", "-nosplash", "-unattended") + $GameArgs
        if ($editor) { $g = @("`"$NexoraUProject`"", "-game", "-nop4", "`"-abslog=$(Join-Path $logs "follow-$id.log")`"") + $g; $run = $editor } else { $run = $Exe }
        $game = Start-Process -FilePath $run -ArgumentList $g -PassThru
        $null = $game.Handle
        if (-not $game.WaitForExit(420000)) { Get-Process -Id $game.Id -ErrorAction SilentlyContinue | Stop-Process -Force; Get-Process -Name "Nexora-Win64-Shipping" -ErrorAction SilentlyContinue | Stop-Process -Force; Write-Host "$id : game timed out"; $failed++ ; continue }
    }
    finally { if (-not $tracker.HasExited) { Stop-Process -Id $tracker.Id -Force } }
    $line = Get-Content (Join-Path $SmokeDir "SmokeResults.txt") -ErrorAction SilentlyContinue | Select-String "NEXORA_FOLLOW_SMOKE activity=$id" | Select-Object -Last 1
    if ($line) { Write-Host $line.Line } else { Write-Host "$id : no result line (exit $($game.ExitCode))" }
    if ($game.ExitCode -ne 0 -or -not $line -or $line.Line -notmatch "result=PASS") { $failed++ ; continue }
    $truth = Join-Path (Split-Path $Video) "truth.json"
    if (Test-Path $truth) {
        & (Join-Path $NexoraRepoRoot "MotionTracking\.venv\Scripts\python.exe") -I (Join-Path $NexoraRepoRoot "MotionTracking\tools\follow_compare.py") --truth $truth --pose-log (Join-Path $SmokeDir "PoseLog.csv") --tracker-log $tlog --name $id
        if ($LASTEXITCODE -ne 0) { $failed++ }
    }
}
Write-Host "FOLLOW_TEST failed=$failed of $($Activity.Count)"
exit $(if ($failed) { 1 } else { 0 })
