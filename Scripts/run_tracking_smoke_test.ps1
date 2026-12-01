<#
.SYNOPSIS
  End-to-end tracking test: the real Python tracker drives the real game over UDP.

  1. Starts the game (-game) with -NexoraTrackingSmoke on a dedicated port.
  2. Waits for "NEXORA_TRACKING_SMOKE ready" (the round is running).
  3. Streams one synthetic tracker session (python -m nexora_tracking synthetic --scenario demo):
     calibration, punches, guard, slips, player leaving and returning.
  4. Pauses longer than the protocol's 2 s connection timeout (disconnect).
  5. Starts a second tracker session (new session id = tracker restart) and keeps it running.
  The game checks that both sessions reached the fight through UPlayerTrackingSubsystem and
  the player controller with nothing rejected, saves
  UnrealProject\Saved\Smoke\NexoraTrackingSmoke.png (debug overlay shown) and exits 0 on PASS.
  Needs a GPU and a desktop session, and the tracker venv (MotionTracking\.venv). No camera.
#>
[CmdletBinding()]
param(
    [string]$EngineDir = "",
    [int]$Port = 7787,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [int]$StartupTimeoutMinutes = 40,
    [double]$DisconnectGapSeconds = 3.5
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$editor = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor.exe"
$trackerDir = Join-Path $NexoraRepoRoot "MotionTracking"
$python = Join-Path $trackerDir ".venv\Scripts\python.exe"
if (-not (Test-Path $python)) { throw "Tracker venv not found: $python (see MotionTracking\README.md)" }

$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$log = Join-Path $logDir "tracking-smoke-$stamp.log"
$shot = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke\NexoraTrackingSmoke.png"
if (Test-Path $shot) { Remove-Item $shot -Force }

function Start-Tracker([string]$Name, [string[]]$Extra) {
    $trackerArgs = @("-m", "nexora_tracking", "synthetic", "--scenario", "demo", "--port", "$Port", "--quiet") + $Extra
    $p = Start-Process -FilePath $python -ArgumentList $trackerArgs -WorkingDirectory $trackerDir -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $logDir "tracking-smoke-$stamp-$Name.out.txt") `
        -RedirectStandardError (Join-Path $logDir "tracking-smoke-$stamp-$Name.err.txt")
    $null = $p.Handle  # Windows PowerShell 5.1 only reports ExitCode if the handle was opened while running
    return $p
}

$gameArgs = @("`"$NexoraUProject`"", "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-NexoraTrackingSmoke",
              "-NexoraTrackingDebug", "-NexoraTrackingPort=$Port", "-nosound", "-nosplash", "-unattended", "-nop4", "`"-abslog=$log`"")
$game = Start-Process -FilePath $editor -ArgumentList $gameArgs -PassThru
$null = $game.Handle
$second = $null
try {
    # 2. Wait for the round.
    $deadline = (Get-Date).AddMinutes($StartupTimeoutMinutes)
    $ready = $null
    while (-not $ready) {
        if ($game.HasExited) { throw "Game exited before it was ready (exit $($game.ExitCode); log: $log)" }
        if ((Get-Date) -gt $deadline) { throw "Game not ready after $StartupTimeoutMinutes min (log: $log)" }
        Start-Sleep -Seconds 1
        if (Test-Path $log) { $ready = Select-String -Path $log -Pattern "NEXORA_TRACKING_SMOKE ready.*" | Select-Object -First 1 }
    }
    Write-Host $ready.Matches[0].Value

    # 3. First tracker session, to completion (~15 s).
    Write-Host "Tracker session 1: synthetic demo scenario -> udp://127.0.0.1:$Port"
    $first = Start-Tracker "session1" @("--seed", "1")
    $first.WaitForExit()
    if ($first.ExitCode -ne 0) { throw "Tracker session 1 failed (exit $($first.ExitCode))" }

    # 4. Silence longer than the 2 s connection timeout.
    Write-Host "Tracker stopped; waiting $DisconnectGapSeconds s (receiver must report a disconnect)"
    Start-Sleep -Milliseconds ([int]($DisconnectGapSeconds * 1000))

    # 5. Second session (tracker restart), kept running until the game has finished.
    Write-Host "Tracker session 2 (restart): looping demo scenario"
    $second = Start-Tracker "session2" @("--seed", "2", "--loop")
    if (-not $game.WaitForExit(5 * 60 * 1000)) {
        Stop-Process -Id $game.Id -Force
        throw "Game did not finish within 5 min after the second session started (log: $log)"
    }
}
finally {
    if ($second -and -not $second.HasExited) { Stop-Process -Id $second.Id -Force }
    if (-not $game.HasExited) { Stop-Process -Id $game.Id -Force }
}

$result = Select-String -Path $log -Pattern "NEXORA_TRACKING_SMOKE result=.*" | Select-Object -Last 1
if ($result) { $result.Matches[0].Value } else { Write-Host "No NEXORA_TRACKING_SMOKE result line in the log." }
Write-Host ("Exit code {0}; screenshot {1}; log {2}" -f $game.ExitCode, ($(if (Test-Path $shot) { $shot } else { "MISSING" })), $log)
if ($game.ExitCode -eq 0 -and $result -and $result.Matches[0].Value -match "result=PASS") { exit 0 }
exit 1
