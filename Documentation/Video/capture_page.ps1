<#
.SYNOPSIS
  Pictures of the public download pages for the guide video, 1280 x 720 each, in Work\stills:
  release_top.png and release_assets.png (the latest release) and download_folder.png (the
  repository's Download folder with Nexora.exe in parts). Uses Microsoft Edge without a window, a
  fresh profile and no login, so only what any visitor sees can be in the pictures. Look at them
  before building the video.
#>
[CmdletBinding()]
param(
    [string]$Url = "https://github.com/skdreamdev-src/Nexora/releases/latest",
    [string]$FolderUrl = "https://github.com/skdreamdev-src/Nexora/tree/main/Download"
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$stills = Join-Path $PSScriptRoot "Work\stills"
New-Item -ItemType Directory -Force $stills | Out-Null
$edge = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe", "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) { throw "Microsoft Edge not found" }

function Save-Page([string]$PageUrl, [string]$Png) {
    $userData = Join-Path $env:TEMP "nexora_page_profile"
    Remove-Item -Force $Png -ErrorAction SilentlyContinue
    $a = @("--headless=new", "--disable-gpu", "--user-data-dir=`"$userData`"", "--no-first-run", "--inprivate", "--hide-scrollbars", "--window-size=1280,2700",
           "--virtual-time-budget=20000", "--screenshot=`"$Png`"", $PageUrl)
    $p = Start-Process -FilePath $edge -ArgumentList $a -PassThru -WindowStyle Hidden
    $null = $p.Handle
    if (-not $p.WaitForExit(120000)) { $p.Kill() }
    Start-Sleep -Seconds 2
    Remove-Item -Recurse -Force $userData -ErrorAction SilentlyContinue
    if (-not (Test-Path $Png)) { throw "no picture of $PageUrl" }
}

$release = Join-Path $stills "release_page.png"
$folder = Join-Path $stills "download_page.png"
Save-Page $Url $release
Save-Page $FolderUrl $folder
& (Join-Path $root "MotionTracking\.venv\Scripts\python.exe") -I -c @"
import sys
from PIL import Image
import numpy as np
im = Image.open(sys.argv[1]).convert('RGB')
im.crop((0, 0, 1280, 720)).save(sys.argv[2])
# The list of files ends where the page's last framed block ends; show the 720 rows around it.
rows = np.flatnonzero((np.asarray(im.convert('L')) < 250).any(1))
bottom = min(im.height, int(rows[-1]) + 60)
im.crop((0, bottom - 720, 1280, bottom)).save(sys.argv[3])
# The folder page: from the folder's name to the last part.
Image.open(sys.argv[4]).convert('RGB').crop((0, 180, 1280, 900)).save(sys.argv[5])
"@ $release (Join-Path $stills "release_top.png") (Join-Path $stills "release_assets.png") $folder (Join-Path $stills "download_folder.png")
Write-Host "download page pictures in Work\stills"
