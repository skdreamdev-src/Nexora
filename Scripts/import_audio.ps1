<#
.SYNOPSIS
  Imports AudioAssets (voice takes, effects, ambience, music) into /Game/Nexora/Audio and
  builds the sound classes and mixes, by running Scripts\ue\import_audio.py in an editor
  commandlet. Needs the editor target (Scripts\build_editor.ps1). Voice takes come from
  VoiceService (python -m nexora_voice render-lines); effects from AudioAssets\build_audio.py.
#>
[CmdletBinding()]
param([string]$EngineDir = "")

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$editorCmd = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
# Forward slashes: UE's command-line parser treats a backslash before "u" as an escape.
$script = (Join-Path $PSScriptRoot "ue\import_audio.py").Replace('\', '/')
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("import-audio-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))

& $editorCmd $NexoraUProject -run=pythonscript "-script=$script" -unattended -nosplash -nop4 -nosound "-abslog=$log" | Out-Null
$code = $LASTEXITCODE
$pass = Select-String -Path $log -Pattern "NEXORA_AUDIO_IMPORT result=PASS" -Quiet
Select-String -Path $log -Pattern "\[nexora\]|NEXORA_AUDIO_IMPORT|Error:" | ForEach-Object { $_.Line }
Write-Host "Editor exit code: $code (log: $log)"
if (-not $pass) { exit 1 }
exit 0
