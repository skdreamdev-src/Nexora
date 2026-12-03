<#
.SYNOPSIS
  Tests the portable Nexora.exe the way a player starts it (run by Scripts\build_portable.ps1).

  1. Unpacking: removes %LOCALAPPDATA%\Nexora\App, starts Nexora.exe --nexora-extract-only
     (timed), then once more (must not unpack again).
  2. Through Nexora.exe: the sparring smoke test, the UI smoke test and the seven other games.
  3. Voice: Nexora.exe starts the bundled voice service (bundled Python, Whisper and Kokoro) with
     a simulated microphone; the game's voice smoke test talks to it over the voice link.
  4. Webcam tracking: the game's tracking smoke test, fed by the bundled tracker running on the
     bundled Python (two sessions with a disconnect in between, like the Development test).
  5. Camera, in every game: the bundled tracker watches a filmed player through the real pose
     model, and the drawn gloves are compared with where the hands truly were.
  After every run, no helper of the portable build may still be running.

  Shipping builds have no log: each result line is read from Saved\Smoke\SmokeResults.txt. All
  of them are written to Packaged\Portable\test-results.txt.
#>
[CmdletBinding()]
param(
    [string]$Exe = "",
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [int]$VoicePort = 47791,
    [int]$TrackingPort = 7787,
    [double]$DisconnectGapSeconds = 3.5,
    [switch]$KeepApp,
    [string]$Only = ""   # comma-separated subset: unpack,fight,ui,games,voice,tracking,follow
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $Exe) { $Exe = Join-Path $repo "Packaged\Portable\Nexora.exe" }
if (-not (Test-Path $Exe)) { throw "Portable build not found: $Exe (run Scripts\build_portable.ps1)" }
$base = Join-Path $env:LOCALAPPDATA "Nexora"
$appRoot = Join-Path $base "App"
$smokeDir = Join-Path $base "Saved\Smoke"
$resultsFile = Join-Path $smokeDir "SmokeResults.txt"
$report = Join-Path (Split-Path $Exe) "test-results.txt"
$common = "-windowed -ResX=$ResX -ResY=$ResY -nosplash -unattended"
$rows = New-Object System.Collections.ArrayList
$lines = New-Object System.Collections.ArrayList
$leftovers = 0

function Want([string]$Name) { return (-not $Only) -or (($Only -split ",") -contains $Name) }

function Add-Row([string]$Test, [bool]$Pass, [string]$Detail) {
    $r = if ($Pass) { "PASS" } else { "FAIL" }
    [void]$rows.Add([pscustomobject]@{ Test = $Test; Result = $r; Detail = $Detail })
    Write-Host ("{0,-26} {1}  {2}" -f $Test, $r, $Detail)
}

function Get-Helpers {
    # Python processes of the portable build only (identified by their folder; nothing is printed).
    return @(Get-Process -Name python, pythonw -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith($appRoot, [StringComparison]::OrdinalIgnoreCase) })
}

function Stop-Everything {
    Get-Process -Name "Nexora-Win64-Shipping", "Nexora" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    Get-Helpers | Stop-Process -Force -ErrorAction SilentlyContinue
}

function Start-Nexora([string]$ArgLine) {
    $p = Start-Process -FilePath $Exe -ArgumentList $ArgLine -PassThru
    $null = $p.Handle
    return $p
}

function Wait-Exit($Proc, [int]$Minutes) {
    if (-not $Proc.WaitForExit($Minutes * 60 * 1000)) { Stop-Everything; return "timeout" }
    return $Proc.ExitCode
}

function Get-ResultLine([string]$Pattern) {
    if (-not (Test-Path $resultsFile)) { return $null }
    $m = Select-String -Path $resultsFile -Pattern $Pattern | Select-Object -Last 1
    if ($m) { return $m.Line } else { return $null }
}

function Test-Leftovers {
    Start-Sleep -Milliseconds 500
    $n = (Get-Helpers).Count
    if ($n -gt 0) { Write-Host "  $n helper process(es) still running after the game closed"; Get-Helpers | Stop-Process -Force }
    $script:leftovers += $n
}

function Invoke-Smoke([string]$Name, [string]$ArgLine, [string]$Pattern, [int]$Minutes = 40) {
    if (Test-Path $resultsFile) { Remove-Item $resultsFile -Force }
    $t0 = Get-Date
    $code = Wait-Exit (Start-Nexora $ArgLine) $Minutes
    $line = Get-ResultLine $Pattern
    $shots = @(Get-ChildItem $smokeDir -Filter *.png -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $t0 }).Count
    if ($line) { [void]$lines.Add($line) }
    $pass = ($code -eq 0) -and $line -and ($line -match "result=PASS")
    Add-Row $Name $pass ("exit {0}, {1} screenshot(s), {2:N0} s" -f $code, $shots, ((Get-Date) - $t0).TotalSeconds)
    if ($line) { Write-Host "  $line" } else { Write-Host "  no result line in $resultsFile" }
    Test-Leftovers
}

Stop-Everything

# 1. Unpacking.
if (Want "unpack") {
    if (-not $KeepApp -and (Test-Path $appRoot)) { Remove-Item $appRoot -Recurse -Force }
    $t0 = Get-Date
    $code = Wait-Exit (Start-Nexora "--nexora-extract-only") 30
    $sec = ((Get-Date) - $t0).TotalSeconds
    $done = @(Get-ChildItem $appRoot -Directory -ErrorAction SilentlyContinue | Where-Object { Test-Path (Join-Path $_.FullName ".complete") })
    $gb = if ($done.Count -eq 1) { (Get-ChildItem $done[0].FullName -Recurse -File | Measure-Object Length -Sum).Sum / 1e9 } else { 0 }
    $files = if ($done.Count -eq 1) { @(Get-ChildItem $done[0].FullName -Recurse -File).Count } else { 0 }
    Add-Row "Unpack (first start)" ($code -eq 0 -and $done.Count -eq 1) ("exit {0}, {1:N0} s, {2:N2} GB, {3} files, version {4}" -f $code, $sec, $gb, $files, $(if ($done.Count -eq 1) { $done[0].Name } else { "?" }))
    $t0 = Get-Date
    $code = Wait-Exit (Start-Nexora "--nexora-extract-only") 5
    $sec = ((Get-Date) - $t0).TotalSeconds
    Add-Row "Second start (no unpack)" ($code -eq 0 -and $sec -lt 10) ("exit {0}, {1:N1} s" -f $code, $sec)
}
$app = Get-ChildItem $appRoot -Directory -ErrorAction SilentlyContinue | Where-Object { Test-Path (Join-Path $_.FullName ".complete") } | Select-Object -First 1
if (-not $app) { throw "Nexora is not unpacked in $appRoot" }

# 2. Game smoke tests through the launcher (no helpers: these tests do not use them).
if (Want "fight") {
    # With the tracker started as for a player: on a PC without a camera it must say so, quietly.
    Invoke-Smoke "Sparring" "--nexora-no-voice -NexoraSmokeTest $common -nosound" "NEXORA_SMOKE_TEST result="
    $tl = Join-Path (Join-Path $base "Logs") "tracker.log"
    $cam = if (Test-Path $tl) { @(Select-String -Path $tl -Pattern "Camera: NO_CAMERA|Camera \d+ open|Traceback" | ForEach-Object { $_.Line }) } else { @() }
    Add-Row "Camera search" (@($cam).Count -gt 0 -and -not ($cam -match "Traceback")) ("tracker says: " + $(if (@($cam).Count) { ("$($cam | Select-Object -First 1)" -replace "^.*live_capture: ", "") } else { "nothing" }))
}
if (Want "ui") {
    Invoke-Smoke "Menus (UI test)" "--nexora-no-voice --nexora-no-tracking -NexoraUiSmoke $common -nosound" "NEXORA_UI_SMOKE result="
}
if (Want "games") {
    foreach ($id in @("ReflexLights", "TargetRange", "SlipLine", "TrainingCircuit", "Goalkeeper", "CornerQuiz", "BeatPads")) {
        Invoke-Smoke $id "--nexora-no-voice --nexora-no-tracking -NexoraDrillSmoke -NexoraHubLaunch=$id $common -nosound" "NEXORA_GAME_SMOKE activity=$id result="
    }
}

# 3. Voice: the launcher starts the bundled voice service, with a simulated microphone.
if (Want "voice") {
    $phrases = "Hello Tobi.|You're too slow!|What's your name?|Pause the game.|Resume.|Nice punch.|Bring it on!"
    $voiceArgs = '--port {0} --llm mock --simulate-mic \"{1}\" --simulate-start 1.5' -f $VoicePort, $phrases
    $argLine = '"--nexora-voice-args={0}" --nexora-no-tracking -NexoraVoiceSmoke -NexoraVoiceDebug -NexoraVoicePort={1} {2}' -f $voiceArgs, $VoicePort, $common
    Invoke-Smoke "Voice (bundled service)" $argLine "NEXORA_VOICE_SMOKE result="
    $voiceLog = Join-Path $base "Logs\voice.log"
    if (Test-Path $voiceLog) {
        $models = @(Select-String -Path $voiceLog -Pattern "whisper model .* loaded|kokoro .*loaded|NEXORA_VOICE ready|cannot load|Traceback" | ForEach-Object { $_.Line })
        $models | Select-Object -First 6 | ForEach-Object { Write-Host "  voice.log: $_" }
        Add-Row "Voice models (bundled)" (($models -match "whisper model").Count -gt 0 -and ($models -match "cannot load|Traceback").Count -eq 0) "Whisper + Kokoro from the bundle, no download"
    }
    else { Add-Row "Voice models (bundled)" $false "no voice.log" }
}

# 4. Webcam tracking: the game listens; the bundled tracker (bundled Python) sends two sessions.
if (Want "tracking") {
    if (Test-Path $resultsFile) { Remove-Item $resultsFile -Force }
    $py = Join-Path $app.FullName "Python\python.exe"
    $tracker = Join-Path $app.FullName "Tracking\run_tracker.py"
    $logs = Join-Path $base "Logs"
    $t0 = Get-Date
    $game = Start-Nexora ("--nexora-no-voice --nexora-tracker-external -NexoraTrackingSmoke -NexoraTrackingDebug -NexoraTrackingPort={0} {1} -nosound" -f $TrackingPort, $common)
    $second = $null
    $code = "?"
    try {
        $deadline = (Get-Date).AddMinutes(40)
        while (-not (Get-ResultLine "NEXORA_TRACKING_SMOKE ready")) {
            if ($game.HasExited) { throw "game exited before it was ready (exit $($game.ExitCode))" }
            if ((Get-Date) -gt $deadline) { throw "game not ready after 40 min" }
            Start-Sleep -Seconds 1
        }
        Write-Host "  $(Get-ResultLine 'NEXORA_TRACKING_SMOKE ready')"
        $first = Start-Process -FilePath $py -ArgumentList @("-I", "`"$tracker`"", "synthetic", "--scenario", "demo", "--port", "$TrackingPort", "--quiet", "--seed", "1") `
            -WorkingDirectory (Split-Path $tracker) -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $logs "tracker-test-1.out.txt") -RedirectStandardError (Join-Path $logs "tracker-test-1.err.txt")
        $null = $first.Handle
        $first.WaitForExit()
        if ($first.ExitCode -ne 0) { throw "tracker session 1 failed (exit $($first.ExitCode); $logs\tracker-test-1.err.txt)" }
        Start-Sleep -Milliseconds ([int]($DisconnectGapSeconds * 1000))
        $second = Start-Process -FilePath $py -ArgumentList @("-I", "`"$tracker`"", "synthetic", "--scenario", "demo", "--port", "$TrackingPort", "--quiet", "--seed", "2", "--loop") `
            -WorkingDirectory (Split-Path $tracker) -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $logs "tracker-test-2.out.txt") -RedirectStandardError (Join-Path $logs "tracker-test-2.err.txt")
        $code = Wait-Exit $game 5
    }
    catch { Write-Host "  $_"; Stop-Everything }
    finally { if ($second -and -not $second.HasExited) { Stop-Process -Id $second.Id -Force } }
    $line = Get-ResultLine "NEXORA_TRACKING_SMOKE result="
    if ($line) { [void]$lines.Add($line); Write-Host "  $line" }
    $shots = @(Get-ChildItem $smokeDir -Filter *.png -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $t0 }).Count
    Add-Row "Webcam tracking (bundled)" (($code -eq 0) -and $line -and ($line -match "result=PASS")) ("exit {0}, {1} screenshot(s), {2:N0} s" -f $code, $shots, ((Get-Date) - $t0).TotalSeconds)
    Test-Leftovers
}

# 5. Camera: the launcher starts the bundled tracker, which watches a filmed player (a virtual webcam
#    film with known joint positions) through the real pose model; nothing is scripted in the game.
if (Want "follow") {
    $film = Join-Path $env:TEMP "nexora_test_player\frames"
    $truth = Join-Path $env:TEMP "nexora_test_player\truth.json"
    $compare = Join-Path $repo "MotionTracking\tools\follow_compare.py"
    $py = Join-Path $repo "MotionTracking\.venv\Scripts\python.exe"
    if (-not (Test-Path $truth)) { Add-Row "Camera follows the player" $false "no film: run MotionTracking\tools\render_test_player.ps1" }
    else {
        foreach ($id in @("Boxing", "ReflexLights", "TargetRange", "SlipLine", "TrainingCircuit", "Goalkeeper", "CornerQuiz", "BeatPads")) {
            $pl = Join-Path $smokeDir "PoseLog.csv"
            if (Test-Path $pl) { Remove-Item $pl -Force }
            $argLine = '--nexora-no-voice "--nexora-tracker-args=--port {0} --video \"{1}\"" -NexoraFollowSmoke=22 -NexoraPoseLog -NexoraHubLaunch={2} -NexoraTrackingPort={0} {3} -nosound' -f ($TrackingPort + 40), $film, $id, $common
            Invoke-Smoke "Camera: $id" $argLine "NEXORA_FOLLOW_SMOKE activity=$id" 8
            $out = & $py -I $compare --truth $truth --pose-log $pl --tracker-log (Join-Path $base "Logs\tracker.log") --name $id
            $ok = $LASTEXITCODE -eq 0
            if ($out) { [void]$lines.Add("$out") }
            Add-Row "Arms follow: $id" $ok ("$out" -replace "^FOLLOW_REPORT \S+ (PASS|FAIL) ", "")
        }
    }
}

Add-Row "Helpers stopped" ($leftovers -eq 0) "$leftovers left running after the game closed"

$passed = @($rows | Where-Object { $_.Result -eq "PASS" }).Count
$summary = "PORTABLE_TESTS passed=$passed/$($rows.Count)"
$out = @("Nexora portable build: test results ($(Get-Date -Format 'yyyy-MM-dd HH:mm'))", "File: $(Split-Path $Exe -Leaf) ($([math]::Round((Get-Item $Exe).Length / 1MB)) MB)", "")
$out += $rows | ForEach-Object { "{0,-26} {1}  {2}" -f $_.Test, $_.Result, $_.Detail }
$out += @("", "Result lines (Saved\Smoke\SmokeResults.txt of each run):") + $lines + @("", $summary)
$out | Set-Content -Path $report -Encoding utf8
Write-Host $summary
Write-Host "Report: $report"
if ($passed -ne $rows.Count) { exit 1 }
exit 0
