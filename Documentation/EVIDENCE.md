# Nexora: evidence

What the game looks like and what was checked, recorded from the **packaged Windows build**
on 2026-12-01 (except the voice and webcam-tracking tests, which run in the editor with the
real voice service and the real tracker). Every screenshot was taken by the game itself during
an automated test; every result line below is copied verbatim from that test's log.

Development machine: Intel UHD 630 integrated graphics (about 10 FPS), so the visuals are
those of the lowest-end setup; no physical webcam or microphone (those inputs were simulated
through the real software).

## Guide video (10 minutes, narrated, with captions)

[![Guide video: click to open](Media/evidence/guide-video-poster.jpg)](Video/Nexora_Guide.mp4)

**[Open the video: Documentation/Video/Nexora_Guide.mp4](Video/Nexora_Guide.mp4)** (59 MB).
GitHub cannot play a video stored in a repository inside the page: open the link, then use
**Download** (or "View raw"). Captions are also in [Nexora_Guide.srt](Video/Nexora_Guide.srt).
It shows the current version (release `standalone-2026-12-05`, renewed on 2026-12-05): download
and start (also from the zip parts), the camera, the arm model following the player, what a
coloured or grey arm in the small figure means and the switch "Arms and head follow you", the
moves, all eight games, settings, and the two report files. The arms-follow scenes are recorded
live, camera picture and game at the same moment (the player in front of the camera is
computer-made); the fight and the games are recorded frame by frame. How it is made:
[Video/README.md](Video/README.md).

Highlights from the video (half a minute: the arms following the player, the boxing moves, a
sparring exchange, then each of the other seven games):

![Highlights: the arms follow the player, sparring and the seven other games](Media/evidence/nexora-highlights.gif)

## The hub: eight games

![The hub with eight game cards](Media/evidence/menu-hub.jpg)

The UI test drives this screen with real key presses and checks that all eight registered
games are listed (`NEXORA_UI_SMOKE result=PASS steps=12 screenshots=[Safety,Hub,Settings,Calibration,Controls,Pause,Results]`).

## The eight games

Each game below was launched from the hub inside the packaged build and played by its
scripted test player (`Scripts/run_games_smoke_test.ps1 -Packaged`); the game checks its own
rules and the results screen. Left: during play. Right: the results screen.

### 1. Sparring (fighting an AI boxer)

<img src="Media/evidence/sparring-windup.jpg" width="49%"> <img src="Media/evidence/sparring-strike.jpg" width="49%">
<img src="Media/evidence/sparring-hitreaction.jpg" width="49%"> <img src="Media/evidence/sparring-talking.jpg" width="49%">

Wind-up with the glowing glove, his strike, a hit reaction, and Tobi talking (his mouth moves
with each recorded line).

```
NEXORA_SMOKE_TEST result=PASS punches=16 landed=15 blocked=1 counters=5 hits_taken=1 strikes_blocked=2 dodged=0 score=297 events=33 captured=[WindUp,Strike,HitReaction,Talking,Guard] avg_fps=9.9 worst_frame_ms=546.8 memory_mb=689 mouth_max=1.00 audio_variants=46 cues=29 cues_missing=0 duck=2/2 music=1 ambience=1 mix=1
```

<img src="Media/evidence/sparring-voice.jpg" width="49%"> <img src="Media/evidence/sparring-webcam-tracking.jpg" width="49%">

Left: talking to Tobi through the real voice service (speech fed through the real voice
detector and Whisper); the F4 overlay shows the voice link and his mood. Right: the fight
driven by the real webcam tracker over the network (synthetic body landmarks; no camera on
this machine).

```
NEXORA_VOICE_SMOKE result=PASS heard=7 last_heard="Bring it on." commands=2 applied=2 paused_resumed=1 generated=4 rejected=0 fallbacks=0 model_failures=0 timeouts=0 recorded=7 synthesized=4 subtitle_only=0 barks=3 mood=confident stt_ms=1109 tts_ms=973 llm_ms=300 avg_fps=8.9 worst_frame_ms=1113.3 memory_mb=2307
NEXORA_TRACKING_SMOKE result=PASS sessions=2 disconnects=1 received=60 accepted=60 rejected=0 heartbeats=43 heartbeat_fixes=0 punch_events=8 dodge_events=2 fight_punches=8/8 fight_slips=2/2 fight_guard=2/2 landed=7 score=132 expired=0 last_dispatch_ms=58.1 avg_fps=4.9 worst_frame_ms=1024.3 memory_mb=2231
NEXORA_AUDIO_ANALYSIS result=PASS {"seconds": 14.8, "rate": 48000, "channels": 2, "overall_rms_dbfs": -29.1, "peak_dbfs": -9.88, "clipped_percent": 0.0, "quietest_second_dbfs": -36.4, "loudest_second_dbfs": -26.1, "transients": 12}
```

### 2. Reflex Lights (reaction)

<img src="Media/evidence/game-reflex-lights-play.jpg" width="49%"> <img src="Media/evidence/game-reflex-lights-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=ReflexLights result=PASS cues=12 hits=11 wrong=1 late=0 score=2233 avg_ms=367 best_streak=9
```

### 3. Target Range (accuracy)

<img src="Media/evidence/game-target-range-play.jpg" width="49%"> <img src="Media/evidence/game-target-range-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=TargetRange result=PASS hits=23 perfect=17 gold=1 accuracy=0.83 decoy_hits=1 decoys_avoided=3 escaped=0 whiffs=0 score=4426
```

### 4. Slip Line (footwork)

<img src="Media/evidence/game-slip-line-play.jpg" width="49%"> <img src="Media/evidence/game-slip-line-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=SlipLine result=PASS slipped=15 blocked=8 hits=1 lives=2 best_streak=14 survived_s=30 score=3970
```

### 5. Training Circuit (timed fitness challenge)

<img src="Media/evidence/game-training-circuit-play.jpg" width="49%"> <img src="Media/evidence/game-training-circuit-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=TrainingCircuit result=PASS speed=33 slips=20 counters=3 combos=5 medals=3,3,3,3 wrong=2 score=2010
```

### 6. Goalkeeper (sports skill)

<img src="Media/evidence/game-goalkeeper-play.jpg" width="49%"> <img src="Media/evidence/game-goalkeeper-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=Goalkeeper result=PASS shots=10 saves=8 goals=2 avg_ms=300 best_streak=3 score=1136
```

### 7. Corner Quiz (dialogue and knowledge)

<img src="Media/evidence/game-corner-quiz-play.jpg" width="49%"> <img src="Media/evidence/game-corner-quiz-results.jpg" width="49%">

Tobi reads each question aloud (recorded lines, subtitled); the four test answers came by a
typed sentence, a move, a wrong number key (on purpose) and spoken option words.

```
NEXORA_GAME_SMOKE activity=CornerQuiz result=PASS questions=4 pool=18 correct=3 wrong=1 timed_out=0 lines_spoken=14 recorded=51 missing=0 score=464
```

### 8. Beat Pads (rhythm)

<img src="Media/evidence/game-beat-pads-play.jpg" width="49%"> <img src="Media/evidence/game-beat-pads-results.jpg" width="49%">

```
NEXORA_GAME_SMOKE activity=BeatPads result=PASS notes=46 perfect=35 good=6 miss=5 strays=0 max_combo=8 accuracy=0.83 grade=B score=11400 track=yes
```

The deliberate mistakes in these runs (a wrong answer, a missed note, one hit taken, a wrong
dive) are part of each test: they prove that mistakes are counted, not only successes.

## Menus

<img src="Media/evidence/menu-safety.jpg" width="49%"> <img src="Media/evidence/menu-settings.jpg" width="49%">
<img src="Media/evidence/menu-calibration.jpg" width="49%"> <img src="Media/evidence/menu-controls.jpg" width="49%">
<img src="Media/evidence/menu-pause.jpg" width="49%"> <img src="Media/evidence/menu-results.jpg" width="49%">

First-run safety and microphone question, settings, webcam calibration, controls and safety,
pause, and sparring results.

## The virtual arms follow the player (2026-12-02)

A player reported that the camera did nothing and the virtual arms did not move with theirs. Both
were true: the first version recognised only finished moves, needed a calibration that real
movement never passed (zero events on 20 s of clear footage), and never sent arm positions to the
game. Now the arms and head follow continuously, with nothing to calibrate. Left: the filmed player
as the camera sees them, mirrored, with the detected arms. Right: the game at the same moment,
recorded live from the packaged game (Target Range, Beat Pads, the fight, Goalkeeper).

![Filmed player and game side by side: arms up, guard, punches and a lean](Media/evidence/camera-arms-follow.jpg)

How it was checked: the real tracker watched a film of a player whose true joint positions are known
(the camera path from picture to pose detection to game, nothing scripted), the real game drew the
arms, and every drawn glove was compared with the true hand (`Scripts/run_follow_test.ps1`; through
the standalone file in all eight games: `Scripts/portable/test_portable.ps1`).

| Check | Before | Now |
|---|---|---|
| Moves recognised on the film (6 punches, 2 leans, guard) | 0 | all, with the right hand, at 30, 15, 10 and 8 pictures/s |
| False moves in 51 s of a real person signing | - | 0 |
| Arms followed | never | 99-100 % of the time, in all eight games |
| Drawn gloves against true hands (correlation up/down, sideways) | none | 0.96, 0.88 |
| Picture taken to glove drawn | - | 70-100 ms |
| Frame rate on integrated graphics (UHD 630, 720p) | 5-11 FPS | 53-57 FPS |

The frame rate came from one setting: the engine's default anti-aliasing (TSR) took 80 % of the
frame on an integrated GPU. The picture quality now adjusts itself to the PC.

Not tested: a physical webcam on the development PC (it has none). Depth (how far a hand is towards
the camera) is an estimate, as with any single webcam.

## Real arms and gloves (2026-12-04)

The arms the player sees were tubes and balls. They are now a model of real forearms and
gloves (`SK_PlayerArms`): cut from the same kind of computer-made human as the opponent (MakeHuman,
CC0), with one skin from the shoulder over the elbow and wrist to the glove, built by
`BlenderAssets/Characters/build_player_arms.py`. The game bends it to the arm it draws (the same
positions as before, so the camera and keyboard play exactly as they did): fixed bone lengths, the
elbow bending towards where the player's elbow is, and the fist turning over as the arm
straightens. Gameplay is unchanged; only the drawing is new. Below: two runs of the same test
film, the old shapes (the game still has them, `-NexoraShapeArms`) and the model. The runs are not
in step frame by frame, so similar moments are shown side by side.

![The same test film with the old shape arms and with the arm model: guard, an arm raised, both arms forward](Media/evidence/player-arms-before-after.jpg)

| Check (2026-12-04, editor build) | Result |
|---|---|
| Arm model tests (`Nexora.Pose.ArmModel`, `ArmModelAsset`): bone lengths kept, glove where the game puts it, fist turned over in a punch, no flips over a sweep of 200 positions, the asset's rest pose and bones | PASS |
| All Unreal tests / tracker tests | 53/53 / PASS |
| Fight, menus, the seven games (smoke tests) | PASS, PASS, 7/7 |
| Camera path from film to glove, all eight games | 8/8: arms followed 100 % of the time, correlation up/down 0.95-0.96, sideways 0.86-0.88 (as before) |
| Frame rate on integrated graphics (UHD 630, 720p) | 53-56 FPS (as before) |
| Through the new standalone file (`Nexora.exe` version 20261204-1354-a85ede1b, `Scripts/portable/test_portable.ps1`; published as release `standalone-2026-12-04`) | PASS 32/32: unpacking, sparring, menus, the seven games, voice, tracker, camera path in all eight games (up/down 0.96-0.97, sideways 0.87-0.88, 54-57 FPS), helpers stopped |

Older pictures on this page show the earlier arms; the guide video shows the model (renewed
2026-12-05).

## Arms that stood still while the camera figure moved (2026-12-05)

With release `standalone-2026-12-04` a player saw the small camera figure move with them while
the arms in the game did not move at all. The figure and the arms used different rules, so three
things could do exactly that. All three are fixed:

- **The switch "Arms and head follow you" (Settings > Gameplay) was kept from an earlier
  version.** When it was off, the figure moved and the arms stood still. The settings now start
  once from the defaults (switch on); the safety and microphone answers are kept.
- **An arm whose elbow the camera could not see was not sent to the game at all**, even with
  the hand in clear view, and a webcam close to the player often cuts the elbows off. Now the arm
  follows the hand: sideways and up/down from the picture, out towards the camera from how short
  the arm looks and the pose model's 3D guess. Punches are still read only from whole arms.
- **A slow camera program**: the arms now accept a pose up to 1 s old (was 0.6 s).

The figure now shows what the game does: an arm drawn in colour is one the game is moving, a grey
one is not, and its bottom line says why ("Arms follow: OFF (Settings)", "Hands not seen",
"Camera slow"). Two files record it for a report from a player's PC: `tracker.log` (every 30 s:
pictures per second, and per arm how often it was followed and why not) and
`Saved\Logs\ArmsReport.txt` (every 10 s: what reached the game; the Shipping build has no log).

![A close desk webcam (elbows cut off), the figure with both arms followed, and the figure with the switch off](Media/evidence/arms-follow-status.jpg)

| Check (2026-12-05) | Result |
|---|---|
| Tracker tests (3 new: elbows cut off, the report) / Unreal tests | 489 PASS / 53/53 |
| Fight, menus, the seven games (smoke tests) | PASS, PASS, 7/7 |
| Camera path, all eight games (editor build) | 8/8: arms followed 100 % of the time, up/down 0.95-0.96, sideways 0.86-0.87 (as before) |
| Old settings file with the switch off | reset to on; arms followed 100 %, PASS |
| Switch off | arms not moved; figure grey with "Arms follow: OFF (Settings)"; `ArmsReport.txt` says "follow arms OFF" |
| Film cropped like a close desk webcam (elbows cut off), real game, tracker before / now | arms moved 82 % / 95 % of the time; sideways 0.04 / 0.20, up/down 0.69 / 0.61, out 0.32 / 0.40; punches 5+4 / 3+2 (film 3+3). At this framing both stay below the test's precision bar |
| Through the new standalone file (`Nexora.exe` version 20261205-0711-f2a9678b; release `standalone-2026-12-05`, the latest) | PASS 32/32: camera path in all eight games 99-100 % live, up/down 0.96, sideways 0.87-0.88, 52-56 FPS; the desk film 92 % live; both report files written |

Not tested: a physical webcam and the player's own PC. Whether it was the switch, the elbows or a
slow camera there is not known; the two report files will tell if the arms still stand still.

## The standalone file: one `Nexora.exe`

The whole game in a single file of about 1 GB: the Shipping build, Tobi's voice service (with
Whisper and Kokoro) and the webcam tracker (with its pose model), each helper with its own
Python. Double-click it: the first start unpacks it once into `%LOCALAPPDATA%\Nexora` (no
installer, no administrator rights), and later starts begin at once. Built by
`Scripts/build_portable.ps1`. Download it from the
[latest release](https://github.com/skdreamdev-src/Nexora/releases/latest) (it is too large for
the repository itself).

![First start: the one-time unpacking window](Media/evidence/portable-first-start.png)

Then every test was run through that file, the way a player starts it
(`Scripts/portable/test_portable.ps1`, 2026-12-02, version 20261202-2108-3ae9dc63, the file in
release `standalone-2026-12-02b`; the arms model above was tested the same way). The release build has no log, so the game writes each result line to
`Saved/Smoke/SmokeResults.txt`; these are copied verbatim:

| Check (through `Nexora.exe`) | Result |
|---|---|
| First start: unpack 1.68 GB, 11,125 files | PASS, 39 s |
| Second start | PASS, 0.1 s (no unpacking) |
| Sparring, menus, the seven games | PASS 9/9 |
| Voice: the bundled service (simulated microphone) | PASS: 7/7 heard, Whisper and Kokoro loaded from the bundle |
| Recognised moves over UDP: the bundled tracker | PASS: 59/59 datagrams, 8/8 punches, disconnect and restart |
| Camera path from film to glove, all eight games | PASS 8/8 runs, 8/8 comparisons with the true joints |
| No camera connected | PASS: says so and looks again every 2 s |
| Helpers stopped when the game closed | PASS: none left running |
| Private strings in the bundled files | 0 |

The first public version of this file (`standalone-2026-12-02`) passed 15 checks, but its camera
test fed ready-made body positions, so it missed that the camera did not work on real pictures.

```
NEXORA_SMOKE_TEST result=PASS punches=16 landed=15 blocked=1 counters=6 hits_taken=1 strikes_blocked=2 dodged=0 score=312 events=33 captured=[WindUp,Strike,HitReaction,Talking,Guard] avg_fps=57.1 worst_frame_ms=139.1 memory_mb=483 mouth_max=1.00 audio_variants=46 cues=29 cues_missing=0 duck=2/2 music=1 ambience=1 mix=1
NEXORA_UI_SMOKE result=PASS steps=12 screenshots=[Safety,Hub,Settings,Calibration,Controls,Pause,Results] avg_fps=0.0 worst_frame_ms=0.0 memory_mb=474
NEXORA_GAME_SMOKE activity=ReflexLights result=PASS cues=12 hits=11 wrong=1 late=0 score=2233 avg_ms=367 best_streak=9
NEXORA_GAME_SMOKE activity=TargetRange result=PASS hits=23 perfect=18 gold=1 accuracy=0.83 decoy_hits=1 decoys_avoided=3 escaped=0 whiffs=0 score=4431
NEXORA_GAME_SMOKE activity=SlipLine result=PASS slipped=15 blocked=8 hits=1 lives=2 best_streak=14 survived_s=30 score=3970
NEXORA_GAME_SMOKE activity=TrainingCircuit result=PASS speed=33 slips=20 counters=3 combos=5 medals=3,3,3,3 wrong=2 score=2010
NEXORA_GAME_SMOKE activity=Goalkeeper result=PASS shots=10 saves=8 goals=2 avg_ms=300 best_streak=3 score=1136
NEXORA_GAME_SMOKE activity=CornerQuiz result=PASS questions=4 pool=18 correct=3 wrong=1 timed_out=0 lines_spoken=14 recorded=51 missing=0 score=464
NEXORA_GAME_SMOKE activity=BeatPads result=PASS notes=46 perfect=35 good=6 miss=5 strays=0 max_combo=8 accuracy=0.83 grade=B score=11400 track=yes
NEXORA_VOICE_SMOKE result=PASS heard=7 last_heard="Bring it on." commands=2 applied=2 paused_resumed=1 generated=4 rejected=0 fallbacks=0 model_failures=0 timeouts=0 recorded=5 synthesized=4 subtitle_only=0 barks=2 mood=confident stt_ms=790 tts_ms=726 llm_ms=300 avg_fps=55.9 worst_frame_ms=147.2 memory_mb=479
NEXORA_TRACKING_SMOKE result=PASS sessions=2 disconnects=1 received=59 accepted=59 rejected=0 heartbeats=42 heartbeat_fixes=0 punch_events=8 dodge_events=2 fight_punches=8/8 fight_slips=2/2 fight_guard=2/2 landed=5 score=96 expired=0 last_dispatch_ms=1.5 avg_fps=57.2 worst_frame_ms=141.2 memory_mb=471
NEXORA_FOLLOW_SMOKE activity=Boxing result=PASS poses=661 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=42 left_punches=4 right_punches=3 guards=1 slips_left=1 slips_right=1 avg_fps=56.5 worst_ms=153 graphics=Low
NEXORA_FOLLOW_SMOKE activity=ReflexLights result=PASS poses=661 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=43 left_punches=4 right_punches=4 guards=1 slips_left=1 slips_right=1 avg_fps=57.1 worst_ms=142 graphics=Low
NEXORA_FOLLOW_SMOKE activity=TargetRange result=PASS poses=660 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=42 left_punches=3 right_punches=4 guards=1 slips_left=1 slips_right=1 avg_fps=57.3 worst_ms=157 graphics=Low
NEXORA_FOLLOW_SMOKE activity=SlipLine result=PASS poses=661 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=41 left_punches=4 right_punches=3 guards=2 slips_left=1 slips_right=1 avg_fps=57.0 worst_ms=156 graphics=Low
NEXORA_FOLLOW_SMOKE activity=TrainingCircuit result=PASS poses=656 rejected=0 pose_hz=29.8 arms_live=1.00 age_ms=42 left_punches=3 right_punches=3 guards=2 slips_left=1 slips_right=1 avg_fps=56.6 worst_ms=152 graphics=Low
NEXORA_FOLLOW_SMOKE activity=Goalkeeper result=PASS poses=661 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=42 left_punches=4 right_punches=5 guards=1 slips_left=1 slips_right=1 avg_fps=57.0 worst_ms=149 graphics=Low
NEXORA_FOLLOW_SMOKE activity=CornerQuiz result=PASS poses=662 rejected=0 pose_hz=30.1 arms_live=1.00 age_ms=42 left_punches=3 right_punches=3 guards=2 slips_left=1 slips_right=1 avg_fps=55.4 worst_ms=158 graphics=Low
NEXORA_FOLLOW_SMOKE activity=BeatPads result=PASS poses=661 rejected=0 pose_hz=30.0 arms_live=1.00 age_ms=41 left_punches=3 right_punches=3 guards=2 slips_left=1 slips_right=1 avg_fps=53.4 worst_ms=154 graphics=Low
```

![The release build talking with the bundled voice service](Media/evidence/portable-voice-bundled.jpg)

The voice test inside the standalone file: the F4 overlay shows the bundled speech model
(`models/whisper-base.en`) and voice (Kokoro, `bm_george`), connected over the local link. The
first release build was also leaner: 452 MB on disk instead of 1026 MB, and 566 MB of memory in the
sparring test instead of 689 MB for the Development package.

## All checks

| Check | Result |
|---|---|
| Tracker tests (pytest) | 489 passed |
| Unreal automation `Nexora.*` | 53 run, 0 failed |
| Voice service tests (pytest) | 51 passed |
| Sparring, audio, voice, webcam tracking, UI smoke tests | all PASS (lines above) |
| The seven other games, launched from the hub | 7/7 PASS in the editor and 7/7 in the packaged build |
| Packaged build (Windows, Development, 1026 MB) | every smoke test PASS; no missing-material fallback |
| Standalone `Nexora.exe` (Shipping + voice + tracker, about 1 GB) | 32/32 PASS through the file, from unpacking to the arms following in all eight games |
| Guide video (10 min 28 s, renewed 2026-12-05) | the finished film's sound transcribed back with Whisper at 0.9 % word error (109 captions); peak -3.6 dB, no clipping; sound and picture aligned to the frame |
| Private-string check of every published file | 0 matches |

Full details: [PROJECT_STATUS.md](../PROJECT_STATUS.md). Open items that need people or
hardware (a playtest, a physical webcam and microphone, a discrete-GPU PC, live AI credentials):
[TASKS.md](../TASKS.md).

## Reproduce it

```
powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1                   # unit tests
powershell -ExecutionPolicy Bypass -File Scripts\package_game.ps1                # package + every smoke test in it
powershell -ExecutionPolicy Bypass -File Scripts\build_portable.ps1              # standalone Nexora.exe + every test through it
powershell -ExecutionPolicy Bypass -File Scripts\run_games_smoke_test.ps1        # the seven games in the editor
powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_footage.ps1 # footage for the video
powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_moves.ps1 # live recordings: camera beside game
```

Screenshots land in `UnrealProject\Saved\Smoke` (editor) or `Packaged\Windows\Nexora\Saved\Smoke`
(package); logs in `.build-logs`.
