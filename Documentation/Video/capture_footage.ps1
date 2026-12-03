<#
.SYNOPSIS
  Records game footage for the guide video, frame by frame, from the packaged game.

  Runs Packaged\Windows\Nexora.exe once per clip (the scripted fight, then each of the other
  seven games launched from the hub) with -dumpmovie (every frame saved as an image) and -UseFixedTimeStep -FPS=30 (each
  frame advances the game exactly 1/30 s), so the footage is smooth 30 fps however slowly this
  PC renders. -NexoraCueLog logs every sound with its frame number; make_guide_video.py rebuilds
  the soundtrack from that log. The voice service runs during the fight, as with Play Nexora.

  Output: Documentation\Video\Work\<clip>\frames\*.png and game.log (Work is gitignored).
  Needs the packaged game (Scripts\package_game.ps1).
#>
[CmdletBinding()]
param([string[]]$Clips = @("fight", "drill", "range", "slip", "circuit", "keeper", "quiz", "beat"), [int]$TimeoutMinutes = 60)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$exe = Join-Path $root "Packaged\Windows\Nexora.exe"
if (-not (Test-Path $exe)) { throw "Packaged game not found: run Scripts\package_game.ps1 first" }
$saved = Join-Path $root "Packaged\Windows\Nexora\Saved"
$shots = Join-Path $saved "Screenshots"
$work = Join-Path $PSScriptRoot "Work"

$common = @("-NoNexoraTracking", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", "-nosplash", "-unattended",
            "-dumpmovie", "-UseFixedTimeStep", "-FPS=30", "-NexoraCueLog", "-NexoraGraphics=2")  # High: these clips are not recorded in real time
$modes = @{
    fight = @("-NexoraSmokeTest")
    drill = @("-NexoraDrillSmoke", "-NexoraHubLaunch=ReflexLights", "-NoNexoraVoice")
    range = @("-NexoraDrillSmoke", "-NexoraHubLaunch=TargetRange", "-NoNexoraVoice")
    slip = @("-NexoraDrillSmoke", "-NexoraHubLaunch=SlipLine", "-NoNexoraVoice")
    circuit = @("-NexoraDrillSmoke", "-NexoraHubLaunch=TrainingCircuit", "-NoNexoraVoice")
    keeper = @("-NexoraDrillSmoke", "-NexoraHubLaunch=Goalkeeper", "-NoNexoraVoice")
    quiz = @("-NexoraDrillSmoke", "-NexoraHubLaunch=CornerQuiz", "-NoNexoraVoice")
    beat = @("-NexoraDrillSmoke", "-NexoraHubLaunch=BeatPads", "-NoNexoraVoice")
}

$voice = $null
$failed = $false
foreach ($clip in $Clips) {
    if (-not $modes.ContainsKey($clip)) { throw "unknown clip $clip" }
    $dest = Join-Path $work $clip
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Force (Join-Path $dest "frames") | Out-Null
    if (Test-Path $shots) { Remove-Item -Recurse -Force $shots }

    if ($clip -eq "fight") {
        # The voice service, as Play Nexora starts it (the HUD then shows the voice status a player sees).
        $py = Join-Path $root "VoiceService\.venv\Scripts\python.exe"
        if (Test-Path $py) {
            $voice = Start-Process -FilePath $py -ArgumentList @("-m", "nexora_voice", "serve") -WorkingDirectory (Join-Path $root "VoiceService") `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $dest "voice.log") -RedirectStandardError (Join-Path $dest "voice.err.log")
            Start-Sleep -Seconds 8  # let it load its models before the game connects
        }
    }
    $log = Join-Path $dest "game.log"
    $gameArgs = $modes[$clip] + $common + @("`"-abslog=$log`"")
    Write-Host "Capturing $clip ..."
    $t0 = Get-Date
    $g = Start-Process -FilePath $exe -ArgumentList $gameArgs -PassThru
    $null = $g.Handle
    if (-not $g.WaitForExit($TimeoutMinutes * 60 * 1000)) { Stop-Process -Id $g.Id -Force; Write-Host "  timed out"; $failed = $true }
    if ($voice) { & taskkill.exe /PID $voice.Id /T /F 2>$null | Out-Null; $voice = $null }

    $frames = @(Get-ChildItem -Path $shots -Recurse -Filter "MovieFrame*.png" -ErrorAction SilentlyContinue | Sort-Object Name)
    foreach ($f in $frames) { Move-Item -LiteralPath $f.FullName -Destination (Join-Path $dest "frames") }
    $cues = @(Select-String -Path $log -Pattern "NEXORA_CUE " -ErrorAction SilentlyContinue).Count
    $result = Select-String -Path $log -Pattern "(NEXORA_SMOKE_TEST|NEXORA_GAME_SMOKE activity=\w+) result=\w+" -ErrorAction SilentlyContinue | Select-Object -Last 1
    $minutes = [math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
    Write-Host ("  {0}: {1} frames ({2:N1} s of footage), {3} cue log lines, {4}, exit {5}, {6} min" -f $clip, $frames.Count, ($frames.Count / 30.0), $cues,
        $(if ($result) { $result.Matches[0].Value } else { "no result line" }), $g.ExitCode, $minutes)
    if ($frames.Count -lt 150 -or $cues -lt 3) { $failed = $true }
}
if ($failed) { Write-Host "CAPTURE result=FAIL"; exit 1 }
Write-Host "CAPTURE result=PASS"
exit 0
