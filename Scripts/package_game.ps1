<#
.SYNOPSIS
  Packages Nexora for Windows (build, cook, stage, pak, archive) and smoke-tests the package.

  Output: <repo>\Packaged\Windows\Nexora.exe (gitignored). Calls AutomationTool.exe directly
  (RunUAT.bat mis-parses the parentheses in this workspace's path). After packaging it runs
  the packaged game with -NexoraSmokeTest and -NexoraUiSmoke, then each of the hub's other seven
  games (Scripts\run_games_smoke_test.ps1 -Packaged), and reports the results.

  -Configuration Development|Shipping   (Shipping strips logs and the console; the smoke tests
                                         need Development to read their result line)
  -SkipPackage                          only re-run the smoke tests on an existing package
#>
[CmdletBinding()]
param(
    [ValidateSet("Development", "Shipping")]
    [string]$Configuration = "Development",
    [string]$EngineDir = "",
    [switch]$SkipPackage,
    # A release build for players (Scripts\build_portable.ps1): Shipping, no debug symbols, the
    # Microsoft C++ runtime staged next to the game, into Packaged\Release. Shipping strips the
    # log, so the log-based smoke tests below are skipped; build_portable.ps1 tests the release.
    [switch]$Release,
    [int]$TimeoutMinutes = 180
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")

$engine = Resolve-NexoraEngine -EngineDir $EngineDir
$uat = Join-Path $engine "Engine\Binaries\DotNET\AutomationTool\AutomationTool.exe"
if (-not (Test-Path $uat)) { throw "AutomationTool not found: $uat" }
$out = Join-Path $NexoraRepoRoot "Packaged"
if ($Release) {
    $Configuration = "Shipping"
    $out = Join-Path $NexoraRepoRoot "Packaged\Release"
}
$logDir = Join-Path $NexoraRepoRoot ".build-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"

if (-not $SkipPackage) {
    # 1. The game target, through the same script as the editor (UBT with -WaitMutex: another
    #    build on the machine makes it wait instead of failing).
    $buildArgs = @("-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot "build_editor.ps1"), "-Target", "Nexora", "-Configuration", $Configuration, "-FullUnity")
    if ($EngineDir) { $buildArgs += @("-EngineDir", $EngineDir) }
    & powershell @buildArgs
    if ($LASTEXITCODE -ne 0) { Write-Host "Game target build failed"; exit 1 }
    # 2. Cook, stage, pak and archive (no build step here).
    $log = Join-Path $logDir "package-$stamp.log"
    $uatArgs = @("BuildCookRun", "-project=`"$NexoraUProject`"", "-noP4", "-platform=Win64", "-clientconfig=$Configuration",
                 "-cook", "-stage", "-pak", "-archive", "-archivedirectory=`"$out`"", "-utf8output", "-unattended", "-nocompileeditor", "-nocompile", "-skipbuild")
    if ($Release) {
        $appLocal = Join-Path $engine "Engine\Binaries\ThirdParty\AppLocalDependencies"
        $uatArgs += @("-nodebuginfo", "-applocaldirectory=`"$appLocal`"")
    }
    Write-Host "Packaging ($Configuration) -> $out  (log: $log)"
    $t0 = Get-Date
    $p = Start-Process -FilePath $uat -ArgumentList $uatArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $log -RedirectStandardError "$log.err"
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutMinutes * 60 * 1000)) { Stop-Process -Id $p.Id -Force; throw "Packaging timed out" }
    $minutes = [math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
    Select-String -Path $log -Pattern "BUILD SUCCESSFUL|BUILD FAILED|AutomationTool exiting with ExitCode|Error:" | Select-Object -Last 8 | ForEach-Object { $_.Line }
    Write-Host "Packaging exit code $($p.ExitCode) after $minutes min"
    if ($p.ExitCode -ne 0) { exit 1 }
}

$exe = Join-Path $out "Windows\Nexora.exe"
if (-not (Test-Path $exe)) { throw "Packaged game not found: $exe" }
$size = [math]::Round(((Get-ChildItem (Join-Path $out "Windows") -Recurse | Measure-Object Length -Sum).Sum) / 1MB)
Write-Host "Package: $exe ($size MB)"
if ($Release) {
    Write-Host "Release package ready (Shipping; tested by Scripts\build_portable.ps1)"
    exit 0
}

$results = @()
foreach ($mode in @(@{ Flag = "-NexoraSmokeTest"; Tag = "NEXORA_SMOKE_TEST" }, @{ Flag = "-NexoraUiSmoke"; Tag = "NEXORA_UI_SMOKE" })) {
    $log = Join-Path $logDir ("packaged-{0}-{1}.log" -f $mode.Tag.ToLower(), $stamp)
    $gameArgs = @($mode.Flag, "-NoNexoraTracking", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", "-nosplash", "-unattended", "`"-abslog=$log`"")
    $g = Start-Process -FilePath $exe -ArgumentList $gameArgs -PassThru
    $null = $g.Handle
    if (-not $g.WaitForExit(40 * 60 * 1000)) { Stop-Process -Id $g.Id -Force; Write-Host "$($mode.Tag): timed out"; $results += $false; continue }
    $line = Select-String -Path $log -Pattern "$($mode.Tag) result=.*" | Select-Object -Last 1
    if ($line) { Write-Host $line.Matches[0].Value } else { Write-Host "$($mode.Tag): no result line (log: $log)" }
    # A material without the usage a mesh needs (skeletal mesh, morph targets) renders as the
    # engine's default material in a cooked game: fail on it.
    $fallbacks = @(Select-String -Path $log -Pattern "Default Material will be used")
    foreach ($f in $fallbacks) { Write-Host "  default material fallback: $($f.Line)" }
    $results += ($g.ExitCode -eq 0 -and $line -and $line.Matches[0].Value -match "result=PASS" -and $fallbacks.Count -eq 0)
}
if ($results -contains $false) { exit 1 }
Write-Host "Packaged game: both smoke tests PASS"
# The hub's seven other games, each launched from the hub inside the package.
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "run_games_smoke_test.ps1") -Packaged
if ($LASTEXITCODE -ne 0) { Write-Host "Packaged game: a game's smoke test failed"; exit 1 }
Write-Host "Packaged game: all smoke tests PASS"
exit 0
