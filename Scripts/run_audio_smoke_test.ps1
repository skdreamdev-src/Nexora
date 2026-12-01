<#
.SYNOPSIS
  Audio smoke test: the launch smoke test's scripted fight with sound on, recording the
  game's mixed output (-NexoraRecordAudio) to UnrealProject\Saved\Smoke\NexoraAudioSmoke.wav;
  then Scripts\analyze_audio.py checks it: not silent, no clipping, a continuous music and
  ambience bed, combat impacts clearly above the bed, and the overall level. Needs an audio
  output device (any, including a remote-desktop one) and VoiceService\.venv for numpy.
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
$log = Join-Path $logDir ("audio-smoke-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))
$shot = Join-Path $NexoraRepoRoot "UnrealProject\Saved\Smoke\NexoraAudioSmoke.wav"
if (Test-Path $shot) { Remove-Item $shot -Force }

$args = @("`"$NexoraUProject`"", "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-NexoraSmokeTest", "-NexoraRecordAudio", "-NoNexoraTracking", "-NoNexoraVoice", "-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0",
          "-nosplash", "-unattended", "-nop4", "`"-abslog=$log`"")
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
if (-not ($proc.ExitCode -eq 0 -and $result -and $result.Matches[0].Value -match "result=PASS")) { exit 1 }
$python = Join-Path $NexoraRepoRoot "VoiceService\.venv\Scripts\python.exe"
& $python (Join-Path $PSScriptRoot "analyze_audio.py") $shot
exit $LASTEXITCODE
