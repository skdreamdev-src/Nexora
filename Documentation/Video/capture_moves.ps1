<#
.SYNOPSIS
  Records, live, the camera picture and the game at the same moments, for the guide video.

  The real tracker watches the filmed test player instead of a webcam (its window shows the mirrored
  picture with the detected arms, as Nexora.exe --nexora-camera-check does), the packaged game runs
  and draws the arms, and ffmpeg captures exactly these two windows (Windows Graphics Capture; no
  other window, not the desktop) with one clock, 30 pictures a second. Nothing is slowed down: the
  delay between player and gloves in the recording is the real one.

  Recordings: boxing, targets, keeper, beats (the game follows the film for -Seconds),
  menus (the game's menus driven with key messages sent to its own window: Calibration with the
  live figure, then Settings) and off (boxing for 20 s with the switch "Arms and head follow you"
  turned off in the packaged game's settings file, which is put back afterwards: the figure then
  draws the arms grey and says why).

  Output: Documentation\Video\Work\<name>\game\*.jpg and cam\*.jpg (Work is gitignored); then run
  prepare_moves.py. Needs the packaged game (Scripts\package_game.ps1), the test film
  (MotionTracking\tools\render_test_player.ps1), ffmpeg 8 or newer, and a connected desktop session.
#>
[CmdletBinding()]
param([string[]]$Names = @("boxing", "targets", "keeper", "beats", "menus", "off"), [int]$Seconds = 46, [int]$Port = 47787, [int]$Graphics = -1)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$exe = Join-Path $root "Packaged\Windows\Nexora.exe"
if (-not (Test-Path $exe)) { throw "Packaged game not found: run Scripts\package_game.ps1 first" }
$film = Join-Path $env:TEMP "nexora_test_player\frames"
if (-not (Test-Path $film)) { throw "no test film: run MotionTracking\tools\render_test_player.ps1" }
$trackDir = Join-Path $root "MotionTracking"
$python = Join-Path $trackDir ".venv\Scripts\python.exe"
$work = Join-Path $PSScriptRoot "Work"
$activity = @{ boxing = "Boxing"; targets = "TargetRange"; keeper = "Goalkeeper"; beats = "BeatPads"; menus = ""; off = "Boxing" }
$settingsIni = Join-Path $root "Packaged\Windows\Nexora\Saved\Config\Windows\GameUserSettings.ini"

Add-Type -Namespace NexoraVideo -Name Win -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern System.IntPtr FindWindow(string cls, string title);
[DllImport("user32.dll")] public static extern bool PostMessage(System.IntPtr h, uint msg, System.IntPtr w, System.IntPtr l);
[DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
'@
$previewTitle = "Nexora camera (q or Esc closes this window)"

function Send-Key([IntPtr]$Window, [int]$Vk) {
    $scan = [NexoraVideo.Win]::MapVirtualKey($Vk, 0)
    $down = [IntPtr](1 + ($scan -shl 16))
    $up = [IntPtr]([int64]0xC0000001 + ([int64]$scan -shl 16))
    [void][NexoraVideo.Win]::PostMessage($Window, 0x100, [IntPtr]$Vk, $down)
    Start-Sleep -Milliseconds 70
    [void][NexoraVideo.Win]::PostMessage($Window, 0x101, [IntPtr]$Vk, $up)
    Start-Sleep -Milliseconds 260
}

function Get-GameWindow {
    $p = Get-Process -Name "Nexora" -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne [IntPtr]::Zero -and $_.Path -like "*Binaries\Win64\Nexora.exe" } | Select-Object -First 1
    if ($p) { $p.MainWindowHandle } else { [IntPtr]::Zero }
}

function Stop-Game {
    foreach ($p in @(Get-Process -Name "Nexora" -ErrorAction SilentlyContinue)) {
        if ($p.Path -like (Join-Path $root "Packaged\Windows\*")) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    }
}

$failed = $false
foreach ($name in @($Names -split ",")) {
    if (-not $activity.ContainsKey($name)) { throw "unknown recording $name" }
    $dest = Join-Path $work "move_$name"
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Force $dest | Out-Null
    Write-Host "Recording $name ..."
    $secs = if ($name -eq "off") { 20 } else { $Seconds }
    $iniBackup = $null
    if ($name -eq "off") {
        if (-not (Test-Path $settingsIni)) { throw "no settings file of the packaged game: start it once" }
        $iniBackup = [IO.File]::ReadAllText($settingsIni)
        $lines = Get-Content $settingsIni
        if (-not ($lines -match '^bFollowArms=')) { throw "bFollowArms not in the settings file" }
        Set-Content -Path $settingsIni -Value ($lines -replace '^bFollowArms=\w+', 'bFollowArms=False') -Encoding ASCII
    }
    $tracker = Start-Process -FilePath $python -ArgumentList @("-m", "nexora_tracking", "run", "--port", "$Port", "--video", "`"$film`"", "--preview") `
        -WorkingDirectory $trackDir -NoNewWindow -PassThru -RedirectStandardError (Join-Path $dest "tracker.log") -RedirectStandardOutput (Join-Path $dest "tracker.out")
    $null = $tracker.Handle
    # As Nexora.exe starts it: the tracker above normal priority (the virtual environment's python.exe starts a child).
    Start-Sleep -Milliseconds 1500
    $ids = @($tracker.Id) + @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$($tracker.Id)" | ForEach-Object { $_.ProcessId })
    foreach ($i in $ids) { try { (Get-Process -Id $i).PriorityClass = "AboveNormal" } catch {} }
    $ff = $null
    $voice = $null
    try {
        $common = @("-NexoraTrackingPort=$Port", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", "-nosplash", "`"-abslog=$(Join-Path $dest 'game.log')`"")
        if ($Graphics -ge 0) { $common += "-NexoraGraphics=$Graphics" }
        $id = $activity[$name]
        if ($id) { $common += @("-unattended", "-NexoraFollowSmoke=$secs", "-NexoraHubLaunch=$id", "-NexoraPoseLog") }
        if ($name -in "boxing", "menus", "off") {
            # The voice service too, as Nexora.exe starts it (the fight and Calibration show its state).
            $voice = Start-Process -FilePath (Join-Path $root "VoiceService\.venv\Scripts\python.exe") -ArgumentList @("-m", "nexora_voice", "serve") -WorkingDirectory (Join-Path $root "VoiceService") `
                -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $dest "voice.log") -RedirectStandardError (Join-Path $dest "voice.err.log")
            $null = $voice.Handle
            Start-Sleep -Seconds 12
        }
        $game = Start-Process -FilePath $exe -ArgumentList $common -PassThru
        $null = $game.Handle
        # Both windows, then let the game load and the tracker find the player.
        $deadline = (Get-Date).AddSeconds(120)
        do {
            Start-Sleep -Milliseconds 500
            $hg = Get-GameWindow
            $hc = [NexoraVideo.Win]::FindWindow([NullString]::Value, $previewTitle)
        } while (($hg -eq [IntPtr]::Zero -or $hc -eq [IntPtr]::Zero) -and (Get-Date) -lt $deadline)
        if ($hg -eq [IntPtr]::Zero -or $hc -eq [IntPtr]::Zero) { throw "the game or camera window did not appear" }
        Start-Sleep -Seconds 4
        $g = "gfxcapture=hwnd=$($hg.ToInt64()):capture_cursor=0:max_framerate=60,hwdownload,format=bgra,fps=30,scale=1280:720,format=yuv420p[g]"
        $c = "gfxcapture=hwnd=$($hc.ToInt64()):capture_cursor=0:max_framerate=60,hwdownload,format=bgra,fps=30,scale=640:480,format=yuv420p[c]"
        $video = @("-c:v", "libx264", "-preset", "ultrafast", "-crf", "12", "-threads", "2")
        $t = if ($id) { $secs + 8 } else { 85 }
        $ffArgs = @("-y", "-hide_banner", "-loglevel", "warning", "-filter_complex", "`"$g;$c`"", "-map", "`"[g]`"", "-t", "$t") + $video + @("`"$(Join-Path $dest 'game.mp4')`"",
            "-map", "`"[c]`"", "-t", "$t") + $video + @("`"$(Join-Path $dest 'cam.mp4')`"")
        $ff = Start-Process -FilePath "ffmpeg" -ArgumentList $ffArgs -PassThru -WindowStyle Hidden -RedirectStandardError (Join-Path $dest "ffmpeg.log")
        $null = $ff.Handle
        if ($id) {
            if (-not $game.WaitForExit(300000)) { Write-Host "  game timed out"; $failed = $true }
        }
        else {
            # Hub: down past the four rows of games (to Settings), left to Calibration.
            Start-Sleep -Seconds 4
            1..4 | ForEach-Object { Send-Key $hg 0x28 }
            Send-Key $hg 0x25
            Start-Sleep -Milliseconds 800
            Send-Key $hg 0x0D
            Start-Sleep -Seconds 30   # one full round of the film: every move gets its tick
            Send-Key $hg 0x1B
            Start-Sleep -Seconds 2
            1..4 | ForEach-Object { Send-Key $hg 0x28 }
            Start-Sleep -Milliseconds 800
            Send-Key $hg 0x0D
            Start-Sleep -Seconds 4
            1..22 | ForEach-Object { Send-Key $hg 0x28; Start-Sleep -Milliseconds 250 }
            Start-Sleep -Seconds 2
        }
        # The capture ends when its window closes, or after its time.
        if (-not $ff.WaitForExit(90000)) { $ff.Kill() }
    }
    finally {
        Stop-Game
        if ($null -ne $iniBackup) { Start-Sleep -Seconds 1; [IO.File]::WriteAllText($settingsIni, $iniBackup) }
        if ($ff -and -not $ff.HasExited) { $ff.Kill() }
        if ($voice -and -not $voice.HasExited) { & taskkill.exe /PID $voice.Id /T /F 2>$null | Out-Null }
        if (-not $tracker.HasExited) { & taskkill.exe /PID $tracker.Id /T /F 2>$null | Out-Null }
    }
    foreach ($v in "game", "cam") {
        New-Item -ItemType Directory -Force (Join-Path $dest $v) | Out-Null
        & ffmpeg -y -v error -i (Join-Path $dest "$v.mp4") -q:v 2 (Join-Path $dest "$v\%05d.jpg")
    }
    $n1 = @(Get-ChildItem (Join-Path $dest "game") -Filter *.jpg).Count
    $n2 = @(Get-ChildItem (Join-Path $dest "cam") -Filter *.jpg).Count
    $line = Select-String -Path (Join-Path $dest "game.log") -Pattern "NEXORA_FOLLOW_SMOKE activity=.*" -ErrorAction SilentlyContinue | Select-Object -Last 1
    Write-Host ("  {0}: game {1} frames, camera {2} frames{3}" -f $name, $n1, $n2, $(if ($line) { "; " + $line.Matches[0].Value } else { "" }))
    if ($n1 -lt 600 -or $n2 -lt 600) { $failed = $true }
}
if ($failed) { Write-Host "CAPTURE_MOVES result=FAIL"; exit 1 }
Write-Host "CAPTURE_MOVES result=PASS"
exit 0
