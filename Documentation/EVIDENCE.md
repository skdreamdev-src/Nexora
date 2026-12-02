# Nexora: evidence

What the game looks like and what was checked, recorded from the **packaged Windows build**
on 2026-12-01 (except the voice and webcam-tracking tests, which run in the editor with the
real voice service and the real tracker). Every screenshot was taken by the game itself during
an automated test; every result line below is copied verbatim from that test's log.

Development machine: Intel UHD 630 integrated graphics (about 10 FPS), so the visuals are
those of the lowest-end setup; no physical webcam or microphone (those inputs were simulated
through the real software).

## Guide video (7 minutes, narrated, with captions)

[![Guide video: click to open](Media/evidence/guide-video-poster.jpg)](Video/Nexora_Guide.mp4)

**[Open the video: Documentation/Video/Nexora_Guide.mp4](Video/Nexora_Guide.mp4)** (38 MB).
GitHub cannot play a video stored in a repository inside the page: open the link, then use
**Download** (or "View raw"). Captions are also in [Nexora_Guide.srt](Video/Nexora_Guide.srt).
The footage is recorded from the game frame by frame; how it is made:
[Video/README.md](Video/README.md).

Highlights from the video (27 seconds: the hub, a sparring exchange, then each of the other
seven games):

![Highlights: the hub, sparring and the seven other games](Media/evidence/nexora-highlights.gif)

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

## All checks

| Check | Result |
|---|---|
| Tracker tests (pytest) | 469 passed |
| Unreal automation `Nexora.*` | 46 run, 0 failed |
| Voice service tests (pytest) | 51 passed |
| Sparring, audio, voice, webcam tracking, UI smoke tests | all PASS (lines above) |
| The seven other games, launched from the hub | 7/7 PASS in the editor and 7/7 in the packaged build |
| Packaged build (Windows, Development, 1026 MB) | every smoke test PASS; no missing-material fallback |
| Guide video | narration transcribed back with Whisper at 1.4 % word error; no clipping |
| Private-string check of every published file | 0 matches |

Full details: [PROJECT_STATUS.md](../PROJECT_STATUS.md). Open items that need people or
hardware (a playtest, a physical webcam and microphone, a discrete-GPU PC, live AI credentials):
[TASKS.md](../TASKS.md).

## Reproduce it

```
powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1                   # unit tests
powershell -ExecutionPolicy Bypass -File Scripts\package_game.ps1                # package + every smoke test in it
powershell -ExecutionPolicy Bypass -File Scripts\run_games_smoke_test.ps1        # the seven games in the editor
powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_footage.ps1 # footage for the video
```

Screenshots land in `UnrealProject\Saved\Smoke` (editor) or `Packaged\Windows\Nexora\Saved\Smoke`
(package); logs in `.build-logs`.
