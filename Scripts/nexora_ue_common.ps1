# Shared helpers for the Nexora build/test scripts. Dot-source this file.

$NexoraRepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$NexoraUProject = Join-Path $NexoraRepoRoot "UnrealProject\Nexora.uproject"

function Resolve-NexoraEngine {
    param([string]$EngineDir = "")
    if ($EngineDir) {
        if (-not (Test-Path (Join-Path $EngineDir "Engine"))) { throw "Not an engine root: $EngineDir" }
        return (Resolve-Path $EngineDir).Path
    }
    if ($env:NEXORA_UE_ROOT) {
        if (-not (Test-Path (Join-Path $env:NEXORA_UE_ROOT "Engine"))) { throw "NEXORA_UE_ROOT is not an engine root: $env:NEXORA_UE_ROOT" }
        return $env:NEXORA_UE_ROOT
    }
    $assoc = (Get-Content $NexoraUProject -Raw | ConvertFrom-Json).EngineAssociation
    foreach ($base in @("$env:ProgramFiles\Epic Games", "${env:ProgramFiles(x86)}\Epic Games")) {
        $candidate = Join-Path $base "UE_$assoc"
        if (Test-Path (Join-Path $candidate "Engine")) { return $candidate }
    }
    throw "Unreal Engine $assoc not found. Pass -EngineDir or set NEXORA_UE_ROOT."
}
