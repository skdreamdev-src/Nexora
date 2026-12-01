<#
.SYNOPSIS
  Prepares the local Blender tool environment used to build Nexora's characters.

  - Blender 5.x runs with its own user profile (BLENDER_USER_RESOURCES), so the user's normal
    Blender settings and add-ons are never touched.
  - Installs MPFB (MakeHuman Plugin For Blender, GPL-3.0 code) from extensions.blender.org.
  - Installs the MakeHuman "system assets" pack (CC0 skins, eyes, eyebrows, eyelashes, hair...).
  Both downloads are pinned by SHA-256. Neither is committed: only the characters generated
  from them are (CC0 core assets; see Assets/ASSET_MANIFEST.csv).

  The profile lives in %LOCALAPPDATA%\NexoraTools (or $env:NEXORA_TOOLS): MPFB's data paths are
  deep, and inside the repository they would exceed Windows' 260-character path limit.
#>
[CmdletBinding()]
param(
    [string]$Blender = "",
    [string]$ToolsDir = ""
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "blender_common.ps1")

$blenderExe = Resolve-NexoraBlender -Blender $Blender
$tools = Resolve-NexoraTools -ToolsDir $ToolsDir
$downloads = Join-Path $tools "downloads"
New-Item -ItemType Directory -Force $downloads | Out-Null

$pins = @(
    @{ Name = "add-on-mpfb-v2.0.18.zip";
       Url = "https://extensions.blender.org/download/sha256:c075b3e9b94b8e5556a5f03f4653602d02ea306de08126e8f55ed6dee28a2dad/add-on-mpfb-v2.0.18.zip";
       Sha256 = "c075b3e9b94b8e5556a5f03f4653602d02ea306de08126e8f55ed6dee28a2dad" },
    @{ Name = "makehuman_system_assets_cc0.zip";
       Url = "https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip";
       Sha256 = "b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107" }
)

$ProgressPreference = "SilentlyContinue"
foreach ($pin in $pins) {
    $file = Join-Path $downloads $pin.Name
    if (-not (Test-Path $file) -or (Get-FileHash $file -Algorithm SHA256).Hash.ToLower() -ne $pin.Sha256) {
        Write-Host "Downloading $($pin.Name)..."
        Invoke-WebRequest -UseBasicParsing -Uri $pin.Url -OutFile $file
    }
    $hash = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
    if ($hash -ne $pin.Sha256) { throw "SHA-256 mismatch for $($pin.Name): $hash" }
    Write-Host "OK  $($pin.Name)  sha256 $hash"
}

$env:BLENDER_USER_RESOURCES = Join-Path $tools "blender"
New-Item -ItemType Directory -Force $env:BLENDER_USER_RESOURCES | Out-Null

$mpfbDir = Join-Path $env:BLENDER_USER_RESOURCES "extensions\user_default\mpfb"
if (-not (Test-Path (Join-Path $mpfbDir "__init__.py"))) {
    Write-Host "Installing MPFB into the Nexora Blender profile..."
    & $blenderExe --background --factory-startup --command extension install-file -r user_default -e (Join-Path $downloads $pins[0].Name) | Out-Null
    if (-not (Test-Path (Join-Path $mpfbDir "__init__.py"))) { throw "MPFB install failed" }
}
Write-Host "OK  MPFB installed: $mpfbDir"

# MPFB reads asset packs from its extension user directory: <profile>\extensions\.user\user_default\mpfb\data
$mpfbData = Join-Path $env:BLENDER_USER_RESOURCES "extensions\.user\user_default\mpfb\data"
$marker = Join-Path $mpfbData "packs\makehuman_system_assets.json"
if (-not (Test-Path $marker)) {
    Write-Host "Extracting the MakeHuman system assets pack..."
    New-Item -ItemType Directory -Force $mpfbData | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $downloads $pins[1].Name))
    try {
        foreach ($entry in $zip.Entries) {
            $target = Join-Path $mpfbData ($entry.FullName -replace '/', '\')
            if ($entry.FullName.EndsWith("/")) { New-Item -ItemType Directory -Force $target | Out-Null; continue }
            New-Item -ItemType Directory -Force (Split-Path $target -Parent) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
        }
    } finally { $zip.Dispose() }
}
Write-Host "OK  Asset packs: $mpfbData"
Write-Host "Blender tool environment ready ($blenderExe)."
