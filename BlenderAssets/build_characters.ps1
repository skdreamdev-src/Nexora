<#
.SYNOPSIS
  Builds the Nexora boxers in Blender: source .blend, FBX for Unreal, textures, animations
  and preview renders. Run BlenderAssets\setup_blender_tools.ps1 once first.

  -Character Opponent01   build one character (default: every folder with a character.json;
                          PlayerArms is the player's first-person arms)
  -SkipAnimations         character only
  -NoPreviews             skip preview renders (faster)
#>
[CmdletBinding()]
param(
    [string]$Character = "",
    [switch]$SkipAnimations,
    [switch]$NoPreviews,
    [string]$Blender = "",
    [string]$ToolsDir = ""
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "blender_common.ps1")

$charRoot = Join-Path $PSScriptRoot "Characters"
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$targets = if ($Character) { @(Join-Path $charRoot $Character) } else {
    Get-ChildItem $charRoot -Directory | Where-Object { Test-Path (Join-Path $_.FullName "character.json") } | ForEach-Object { $_.FullName }
}
$failed = 0
foreach ($dir in $targets) {
    $name = Split-Path $dir -Leaf
    $kind = (Get-Content -Raw (Join-Path $dir "character.json") | ConvertFrom-Json).kind
    if ($kind -eq "player_arms") {
        # The player's first-person arms: no clips (the game poses them).
        $steps = @(@{ Script = "build_player_arms.py"; Marker = "NEXORA_CHARACTER_BUILD" })
    } else {
        $steps = @(@{ Script = "build_character.py"; Marker = "NEXORA_CHARACTER_BUILD" })
    }
    if ($kind -ne "player_arms" -and -not $SkipAnimations -and (Test-Path (Join-Path $charRoot "build_animations.py"))) {
        $steps += @{ Script = "build_animations.py"; Marker = "NEXORA_ANIMATION_BUILD" }
    }
    foreach ($step in $steps) {
        $log = Join-Path $logDir ("blender-{0}-{1}-{2}.log" -f $name, ($step.Script -replace '\.py$', ''), (Get-Date -Format "yyyyMMdd-HHmmss"))
        $scriptArgs = @($dir)
        if ($NoPreviews) { $scriptArgs += "--no-previews" }
        Write-Host "$name : $($step.Script) ..."
        $code = Invoke-NexoraBlender -Script (Join-Path $charRoot $step.Script) -ScriptArgs $scriptArgs -Blender $Blender -ToolsDir $ToolsDir -Log $log
        if ($code -lt 0) {
            # A native crash (seen in Eevee preview renders over Remote Desktop OpenGL): retry once.
            Write-Host "  Blender crashed (exit $code); retrying once"
            $code = Invoke-NexoraBlender -Script (Join-Path $charRoot $step.Script) -ScriptArgs $scriptArgs -Blender $Blender -ToolsDir $ToolsDir -Log $log
        }
        $line = Select-String -Path $log -Pattern "$($step.Marker) result=.*" | Select-Object -Last 1
        if ($line) { Write-Host "  $($line.Matches[0].Value)" } else { Write-Host "  no result line (log: $log)" }
        if ($code -ne 0 -or -not $line -or $line.Matches[0].Value -notmatch "result=PASS") {
            Write-Host "  FAILED (exit $code, log: $log)"
            $failed++
            break
        }
    }
}
if ($failed -gt 0) { exit 1 }
exit 0
