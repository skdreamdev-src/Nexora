<#
.SYNOPSIS
  Starts Nexora for playing: the voice service and (when Windows reports a webcam) the webcam
  tracker in the background, then the game. Closing the game stops both helpers.
  Players double-click "Play Nexora.cmd" in the project folder, which runs this script.

  -NoVoice      do not start the voice service (he answers from his recorded lines)
  -NoTracking   do not start the webcam tracker (keyboard / gamepad only)
  -GameArgs     extra arguments for the game (used by tests, e.g. "-NexoraSmokeTest -nosound")
#>
[CmdletBinding()]
param([switch]$NoVoice, [switch]$NoTracking, [string]$GameArgs = "")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "Packaged\Windows\Nexora.exe"
$logDir = Join-Path $root ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"

function Say([string]$Text, [string]$Color = "Gray") { Write-Host $Text -ForegroundColor $Color }

function Stop-Helper($Process) {
    # A venv's python.exe starts the real interpreter as a child: stop the whole tree.
    if ($Process -and -not $Process.HasExited) { & taskkill.exe /PID $Process.Id /T /F 2>$null | Out-Null }
}

Say ""
Say "  N E X O R A" Cyan
Say ""
if (-not (Test-Path $exe)) {
    Say "The game has not been built on this PC yet (Packaged\Windows\Nexora.exe is missing)." Yellow
    Say "Build it once with:  powershell -ExecutionPolicy Bypass -File Scripts\package_game.ps1" Yellow
    exit 1
}

$helpers = @()
try {
    # 1. Voice service: hears you (once you allow the microphone in the game) and gives him a voice.
    $voicePy = Join-Path $root "VoiceService\.venv\Scripts\python.exe"
    if ($NoVoice) {
        Say "Voice service:  skipped. He answers from his recorded lines; press T to type to him."
    } elseif (-not (Test-Path $voicePy)) {
        Say "Voice service:  not installed (see VoiceService\README.md). He answers from his recorded lines; press T to type to him."
    } elseif (Get-NetTCPConnection -LocalPort 47781 -State Listen -ErrorAction SilentlyContinue) {
        Say "Voice service:  already running."
    } else {
        $voiceArgs = @("-m", "nexora_voice", "serve")
        if ($env:ANTHROPIC_API_KEY) {
            $voiceArgs += @("--llm", "anthropic")
            $ai = "AI replies from Claude"
        } else {
            $ai = "no AI key set, so he picks from his line library"
        }
        $log = Join-Path $logDir "play-voice-$stamp.log"
        $helpers += Start-Process -FilePath $voicePy -ArgumentList $voiceArgs -WorkingDirectory (Join-Path $root "VoiceService") `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput $log -RedirectStandardError "$log.err"
        Say "Voice service:  started ($ai)."
    }

    # 2. Webcam tracker: always. It finds the camera itself (also one plugged in later) and tells
    #    the game what it sees or what is wrong.
    $trackPy = Join-Path $root "MotionTracking\.venv\Scripts\python.exe"
    $models = @("full", "lite") | ForEach-Object { Join-Path $root "MotionTracking\models\pose_landmarker_$_.task" } | Where-Object { Test-Path $_ }
    $tracking = $false
    if ($NoTracking) {
        Say "Webcam:         skipped. Play with the keyboard or a gamepad."
    } elseif (-not (Test-Path $trackPy) -or @($models).Count -eq 0) {
        Say "Webcam:         tracker not installed (see MotionTracking\README.md). Play with the keyboard or a gamepad."
    } else {
        $log = Join-Path $logDir "play-tracker-$stamp.log"
        $t = Start-Process -FilePath $trackPy -ArgumentList @("-m", "nexora_tracking", "run") `
            -WorkingDirectory (Join-Path $root "MotionTracking") -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput $log -RedirectStandardError "$log.err"
        try { $t.PriorityClass = "AboveNormal" } catch { }
        $helpers += $t
        $tracking = $true
        Say "Webcam:         looking for your camera. The game shows your figure when it sees you."
    }

    # 3. The game. Without a tracker, webcam tracking is switched off for this run.
    $gameArgs = @()
    if (-not $tracking) { $gameArgs += "-NoNexoraTracking" }
    if ($GameArgs) { $gameArgs += $GameArgs }
    Say ""
    Say "Starting the game... (close it with Esc > Quit, or Alt+F4)" Green
    $game = Start-Process -FilePath $exe -ArgumentList $gameArgs -PassThru
    $null = $game.Handle  # lets Windows PowerShell 5.1 read the exit code
    $game.WaitForExit()
    Say "Game closed (exit code $($game.ExitCode))."
    exit $game.ExitCode
} finally {
    foreach ($h in $helpers) { Stop-Helper $h }
    if ($helpers.Count -gt 0) { Say "Helpers stopped." }
}
