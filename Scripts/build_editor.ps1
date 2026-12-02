<#
.SYNOPSIS
  Builds the Nexora editor (or game) target with UnrealBuildTool.

.DESCRIPTION
  Calls UnrealBuildTool.exe directly instead of Build.bat, because cmd batch files
  mis-parse the parentheses in this workspace's path. The engine is found through
  -EngineDir, then $env:NEXORA_UE_ROOT, then the default launcher install for the
  EngineAssociation in Nexora.uproject.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File Scripts\build_editor.ps1
  powershell -ExecutionPolicy Bypass -File Scripts\build_editor.ps1 -Target Nexora -Configuration Shipping
#>
[CmdletBinding()]
param(
    [string]$Target = "NexoraEditor",
    [ValidateSet("Debug", "DebugGame", "Development", "Shipping", "Test")]
    [string]$Configuration = "Development",
    [string]$EngineDir = "",
    # Compile every file in unity blobs, also files with uncommitted changes (UBT's adaptive unity
    # otherwise builds those alone, which hides name clashes between files until they are committed).
    [switch]$FullUnity
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$ubt = Join-Path $engine "Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
if (-not (Test-Path $ubt)) { throw "UnrealBuildTool not found: $ubt" }

$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("ubt-{0}-{1}.log" -f $Target, (Get-Date -Format "yyyyMMdd-HHmmss"))

Write-Host "Building $Target $Configuration with $ubt"
$extra = @()
if ($FullUnity) { $extra += "-DisableAdaptiveUnity" }
& $ubt $Target Win64 $Configuration "-Project=$NexoraUProject" -WaitMutex -NoHotReloadFromIDE "-Log=$log" @extra
$code = $LASTEXITCODE
Write-Host "UnrealBuildTool exit code: $code (log: $log)"
exit $code
