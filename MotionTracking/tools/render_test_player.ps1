# Renders the tracker's test player (see render_test_player.py): numbered pictures and truth.json
# into the TEMP folder nexora_test_player (not committed; what MediaPipe measured on it is kept in
# tests/data/test_player_landmarks.npz). Needs Blender + MPFB.
param([string]$OutDir = "")
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "..\..\BlenderAssets\blender_common.ps1")
if (-not $OutDir) { $OutDir = Join-Path $env:TEMP "nexora_test_player" }
$log = Join-Path $env:TEMP "nexora_test_player.log"
$exe = Resolve-NexoraBlender
$env:BLENDER_USER_RESOURCES = Join-Path (Resolve-NexoraTools) "blender"
& $exe --background --python-exit-code 1 --python (Join-Path $PSScriptRoot "render_test_player.py") -- (Join-Path $NexoraRepoRoot "BlenderAssets\Characters\Opponent01") $OutDir *> $log
Select-String -Path $log -Pattern "TESTPLAYER|Error|Traceback" | ForEach-Object { $_.Line } | Select-Object -Last 8
exit $LASTEXITCODE
