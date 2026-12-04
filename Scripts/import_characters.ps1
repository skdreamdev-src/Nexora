<#
.SYNOPSIS
  Imports the Blender-built boxers (BlenderAssets\Characters\<id>\Export) into
  /Game/Nexora/Characters by running Scripts\ue\import_characters.py in an editor commandlet.
  Needs the editor target (Scripts\build_editor.ps1), the level material (generate_level.ps1)
  and the built characters (BlenderAssets\build_characters.ps1).
  -Only PlayerArms imports only the named character folders.
#>
[CmdletBinding()]
param([string]$EngineDir = "", [string]$Only = "")

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
# -Only PlayerArms: import just these character folders (comma-separated).
$env:NEXORA_IMPORT_ONLY = $Only
$editorCmd = Join-Path $engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
# Forward slashes: UE's command-line parser treats a backslash before "u" as an escape.
$script = (Join-Path $PSScriptRoot "ue\import_characters.py").Replace('\', '/')
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("import-characters-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))

& $editorCmd $NexoraUProject -run=pythonscript "-script=$script" -unattended -nosplash -nop4 -nosound "-abslog=$log" | Out-Null
$code = $LASTEXITCODE
$pass = Select-String -Path $log -Pattern "NEXORA_CHARACTER_IMPORT result=PASS" -Quiet
Select-String -Path $log -Pattern "\[nexora\]|NEXORA_CHARACTER_IMPORT|Error:" | ForEach-Object { $_.Line }
Write-Host "Editor exit code: $code (log: $log)"
if (-not $pass) { exit 1 }
exit 0
