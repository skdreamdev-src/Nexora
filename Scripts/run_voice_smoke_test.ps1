<#
.SYNOPSIS
  End-to-end voice test: the real voice service and the real game, no microphone needed.

  1. Starts VoiceService (python -m nexora_voice serve) on a dedicated port with a simulated
     microphone: it synthesizes the player's phrases with a different voice and feeds them,
     with background noise and at real-time pace, through its real voice-activity detector
     and Whisper speech recognition. The dialogue model is the deterministic mock provider
     (no API key needed); -Llm anthropic uses Claude if credentials are set.
  2. Starts the game (-game) with -NexoraVoiceSmoke. When the round runs, the game turns the
     microphone on; the phrases then arrive as utterances.
  3. The game checks: phrases understood, "pause"/"resume" voice commands applied, model
     replies validated and spoken with synthesized voice, recorded takes played, subtitles
     shown for both sides; saves UnrealProject\Saved\Smoke\NexoraVoiceSmoke.png; exits 0 on PASS.
  Needs a GPU and a desktop session, and the voice venv (VoiceService\.venv) with the Kokoro
  and Whisper models (VoiceService\scripts\setup_voice_models.ps1).
#>
[CmdletBinding()]
param(
    [string]$EngineDir = "",
    [int]$Port = 47791,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [ValidateSet("mock", "anthropic", "ollama", "none")]
    [string]$Llm = "mock",
    [int]$TimeoutMinutes = 40
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$editor = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor.exe"
$voiceDir = Join-Path $NexoraRepoRoot "VoiceService"
$python = Join-Path $voiceDir ".venv\Scripts\python.exe"
if (-not (Test-Path $python)) { throw "Voice service venv not found: $python (see VoiceService\README.md)" }

$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$log = Join-Path $logDir "voice-smoke-$stamp.log"
$svcOut = Join-Path $logDir "voice-smoke-$stamp-service.out.txt"
$svcErr = Join-Path $logDir "voice-smoke-$stamp-service.err.txt"
$shot = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke\NexoraVoiceSmoke.png"
if (Test-Path $shot) { Remove-Item $shot -Force }

# What the "player" says, in order: greeting, taunt, factual question, two commands, praise, taunt.
$phrases = "Hello Tobi.|You're too slow!|What's your name?|Pause the game.|Resume.|Nice punch.|Bring it on!"
$svcArgs = @("-m", "nexora_voice", "serve", "--port", "$Port", "--llm", $Llm, "--simulate-mic", "`"$phrases`"", "--simulate-start", "1.5")
$service = Start-Process -FilePath $python -ArgumentList $svcArgs -WorkingDirectory $voiceDir -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput $svcOut -RedirectStandardError $svcErr
$null = $service.Handle
$game = $null
try {
    $deadline = (Get-Date).AddSeconds(60)
    while (-not (Select-String -Path $svcOut -Pattern "NEXORA_VOICE ready" -Quiet -ErrorAction SilentlyContinue)) {
        if ($service.HasExited) { throw "Voice service exited (exit $($service.ExitCode); see $svcErr)" }
        if ((Get-Date) -gt $deadline) { throw "Voice service not ready after 60 s (see $svcErr)" }
        Start-Sleep -Milliseconds 300
    }
    Write-Host "Voice service listening on 127.0.0.1:$Port (dialogue model: $Llm)"

    $gameArgs = @("`"$NexoraUProject`"", "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-NexoraVoiceSmoke", "-NexoraVoiceDebug",
                  "-NexoraVoicePort=$Port", "-NoNexoraTracking", "-nosplash", "-unattended", "-nop4", "`"-abslog=$log`"")
    $game = Start-Process -FilePath $editor -ArgumentList $gameArgs -PassThru
    $null = $game.Handle
    if (-not $game.WaitForExit($TimeoutMinutes * 60 * 1000)) {
        Stop-Process -Id $game.Id -Force
        Write-Host "Voice smoke test timed out after $TimeoutMinutes min (log: $log)"
        exit 2
    }
}
finally {
    if (-not $service.HasExited) { Stop-Process -Id $service.Id -Force }
}
$result = Select-String -Path $log -Pattern "NEXORA_VOICE_SMOKE result=.*" | Select-Object -Last 1
if ($result) { $result.Matches[0].Value } else { Write-Host "No NEXORA_VOICE_SMOKE result line in the log." }
Select-String -Path $log -Pattern "Dialogue: " | Select-Object -First 40 | ForEach-Object { "  " + ($_.Line -replace '^.*LogNexora: ', '') }
Write-Host ("Exit code {0}; screenshot {1}; log {2}; service log {3}" -f $game.ExitCode, ($(if (Test-Path $shot) { $shot } else { "MISSING" })), $log, $svcErr)
if ($game.ExitCode -eq 0 -and $result -and $result.Matches[0].Value -match "result=PASS") { exit 0 }
exit 1
