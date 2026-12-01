<#
.SYNOPSIS
  Regenerates /Game/Nexora/Maps/L_BoxingGym (and the surface material if missing)
  by running Scripts\ue\create_boxing_gym_level.py in an editor commandlet.
  Build the editor target first (Scripts\build_editor.ps1).
#>
[CmdletBinding()]
param([string]$EngineDir = "")

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$editorCmd = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
# Forward slashes: UE's command-line parser treats a backslash before "u" as an escape.
$script = (Join-Path $PSScriptRoot "ue\create_boxing_gym_level.py").Replace('\', '/')
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("generate-level-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))

& $editorCmd $NexoraUProject -run=pythonscript "-script=$script" -unattended -nosplash -nop4 -nosound "-abslog=$log" | Out-Null
$code = $LASTEXITCODE
$pass = Select-String -Path $log -Pattern "NEXORA_LEVEL_GENERATION result=PASS" -Quiet
Select-String -Path $log -Pattern "\[nexora\]|NEXORA_LEVEL_GENERATION|Error:" | ForEach-Object { $_.Line }
Write-Host "Editor exit code: $code (log: $log)"
if (-not $pass) { exit 1 }
exit 0
