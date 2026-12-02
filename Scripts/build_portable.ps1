<#
.SYNOPSIS
  Builds the portable, single-file Nexora.exe: the game, Tobi's voice service and the webcam
  tracker (each helper with its own Python and models) in one file a player double-clicks.

  Output (gitignored): Packaged\Portable\Nexora.exe, with README.txt and THIRD_PARTY_NOTICES.txt.
  On a player's PC the first start unpacks it into %LOCALAPPDATA%\Nexora\App\<version>; later
  starts run from there at once. No installer, no administrator rights.

  1. Scripts\package_game.ps1 -Release: the Shipping package (skip with -SkipPackage)
  2. compiles the launcher (Scripts\portable\NexoraLauncher.cs) with the C# compiler that comes
     with Windows (.NET Framework 4)
  3. Scripts\portable\assemble_portable.py: stages everything, blanks this PC's build folder in
     the game's binaries, fails on any private string, zips and appends the ZIP to the launcher
  4. Scripts\portable\test_portable.ps1: unpacks it as a player would and runs every smoke test
     through it (skip with -SkipTests)

  -RelinkOnly: only recompile the launcher and put it in front of the existing payload (same
  version, so an unpacked copy stays valid). For launcher changes; implies -SkipPackage.
#>
[CmdletBinding()]
param(
    [switch]$SkipPackage,
    [switch]$SkipTests,
    [switch]$RelinkOnly,
    [string]$EngineDir = ""
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "nexora_ue_common.ps1")
$portableDir = Join-Path $PSScriptRoot "portable"
$outDir = Join-Path $NexoraRepoRoot "Packaged\Portable"
New-Item -ItemType Directory -Force $outDir | Out-Null

# 1. Shipping package.
if ($RelinkOnly) { $SkipPackage = $true }
if (-not $SkipPackage) {
    $pkgArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot "package_game.ps1"), "-Release")
    if ($EngineDir) { $pkgArgs += @("-EngineDir", $EngineDir) }
    & powershell @pkgArgs
    if ($LASTEXITCODE -ne 0) { Write-Host "Shipping package failed"; exit 1 }
}

# 2. Launcher.
$csc = Join-Path $env:WINDIR "Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path $csc)) { throw "C# compiler of .NET Framework 4 not found: $csc" }
$launcher = Join-Path $outDir "NexoraLauncher.exe"
& $csc /nologo /target:winexe /optimize+ "/out:$launcher" "/win32icon:$(Join-Path $portableDir 'Nexora.ico')" `
    "/win32manifest:$(Join-Path $portableDir 'NexoraLauncher.manifest')" `
    /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll /r:System.Management.dll `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll (Join-Path $portableDir "NexoraLauncher.cs")
if ($LASTEXITCODE -ne 0) { Write-Host "Launcher did not compile"; exit 1 }

# 3. Stage, check, pack. Any Python 3.12 runs the assembler (standard library only).
$python = Join-Path $NexoraRepoRoot "VoiceService\.venv\Scripts\python.exe"
$asmArgs = @("-I", (Join-Path $portableDir "assemble_portable.py"), "--launcher", $launcher, "--out", (Join-Path $outDir "Nexora.exe"))
if ($RelinkOnly) { $asmArgs += "--relink" }
& $python @asmArgs
if ($LASTEXITCODE -ne 0) { Write-Host "Assembling the portable build failed"; exit 1 }
Remove-Item $launcher -Force

# 4. Test it as a player would start it.
if (-not $SkipTests) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $portableDir "test_portable.ps1")
    if ($LASTEXITCODE -ne 0) { Write-Host "Portable build: a test failed"; exit 1 }
}
exit 0
