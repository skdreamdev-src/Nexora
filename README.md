# NEXORA — Interactive Gaming Universe

A modular interactive games hub built with **Unreal Engine 5.8**, starting with the flagship
**AI Interactive Boxing Simulator**: a fictional boxer who reacts to your real punches, guard and
dodges (webcam motion tracking) and talks back to you (speech recognition + contextual AI
dialogue + voice).

![NEXORA visual concept](a_polished_cinematic_promotional_poster_gui_colla.png)

*AI-generated visual concept for the hub. Concept only — not final art; characters in the final
game are original designs.*

## Quick start

1. **Watch the guide video:** [Documentation/Video/Nexora_Guide.mp4](Documentation/Video/Nexora_Guide.mp4)
   (10 minutes, narrated, with captions: downloading and starting, the camera and how your
   arms move the gloves, what the small figure shows, the menus, the moves, a fight, talking to
   Tobi, each of the other seven games, settings, what to do if the arms do not follow you).
2. **Play:** download **[Nexora.exe](https://github.com/skdreamdev-src/Nexora/releases/latest/download/Nexora.exe)**
   from the [latest release](https://github.com/skdreamdev-src/Nexora/releases/latest) (about
   1 GB: game, Tobi's voice and the webcam tracker in one file, nothing to install) and
   double-click it; the first start unpacks it once. Windows may warn that the file is not
   code-signed: "More info", then "Run anyway". The same file in 11 smaller zip parts (under
   100 MB each) is in the [Download](Download/) folder, with a script that joins them.
   `Scripts\build_portable.ps1` builds it from source.
   Or, in the project folder, double-click **`Play Nexora.cmd`**: it starts the voice service
   and the webcam tracker in the background, then the packaged game
   (`Scripts\package_game.ps1` builds it); closing the game stops them.
3. **Read:** [Documentation/User_Guide.md](Documentation/User_Guide.md) has everything in writing.
4. **See the evidence:** [Documentation/EVIDENCE.md](Documentation/EVIDENCE.md): screenshots of
   all eight games and the menus from the packaged build, each test's result, and the video.

![Highlights: the arms follow the player, sparring and the seven other games](Documentation/Media/evidence/nexora-highlights.gif)

*Half a minute from the guide video: a player in front of the camera (computer-made) beside the
game at the same moment, the boxing moves, a sparring exchange, then Reflex Lights, Target Range,
Slip Line, Training Circuit, Goalkeeper, Corner Quiz and Beat Pads. Full video (10 min): click
below, then Download.*

[![Guide video](Documentation/Media/evidence/guide-video-poster.jpg)](Documentation/Video/Nexora_Guide.mp4)

## Status

All planned phases (A-L) are implemented and verified by automated tests and in-game smoke
tests on the development machine; see [PROJECT_STATUS.md](PROJECT_STATUS.md) for what was
verified and how, and [TASKS.md](TASKS.md) for what still needs people, hardware or credentials
(a physical webcam and microphone, a discrete-GPU target PC, live AI credentials, playtests).

A standalone single file, `Nexora.exe` (about 1 GB: the Shipping game with the voice service
and the webcam tracker, each with its own Python and models), is built by
`Scripts\build_portable.ps1`. All 15 checks run through that file pass, from unpacking to
webcam tracking ([evidence](Documentation/EVIDENCE.md#the-standalone-file-one-nexoraexe)).

What you can play:

- **Sparring with Tobi "The Metronome" Adeyemi**, an original boxer built by scripts from CC0
  MakeHuman assets ([character record](Documentation/Characters/Opponent01_Tobi_Adeyemi.md)).
  With a webcam your virtual arms and head follow you; or use keyboard or gamepad. He telegraphs each strike
  (the glove glows), reacts to every hit, and talks: 119 recorded lines, live replies through an
  optional dialogue model (Claude, a local Ollama model, or none), voiced by a local neural voice.
- **He hears you.** Speak (or type with T): the local voice service recognises speech with Whisper;
  the game understands taunts, questions, praise and voice commands ("pause", "resume", "end the
  session", which asks to confirm). His mood (anger, confidence, focus, respect) shifts with what
  you say and how the fight goes, and nudges his tactics within fair, clamped bounds.
- **Seven more games in the hub, eight kinds in all** (each its own rules model, props, sounds,
  tests and smoke test, on a shared framework in the `NexoraDrills` module):

  | Game | Kind | In one line |
  |---|---|---|
  | Sparring | fighting an AI boxer | the boxing session above |
  | Reflex Lights | reaction | answer each lamp with the right move before it fades |
  | Target Range | accuracy and timing | punch each disc while it is inside the frame in front of your fist; let red ones pass |
  | Slip Line | footwork and dodging | slip the swinging bags, guard the heavy red ones; three lives |
  | Training Circuit | timed fitness challenge | four 20 s stations (speed punches, slips, guard and counter, combos), a medal at each |
  | Goalkeeper | sports skill | save ten penalties from a ball machine by reading its aim lamp |
  | Corner Quiz | dialogue and knowledge | Tobi reads eight questions aloud; answer A, B or C by voice, typing or moves |
  | Beat Pads | rhythm | hit five pads on the beat of an original 112 BPM track |
- **A real front end**: hub, first-run safety and microphone consent, settings (audio, voice and
  microphone, gameplay, accessibility), calibration, pause, results and credits, all usable with
  keyboard, gamepad or mouse.
- **Sound**: gym ambience, music that follows the fight, layered punches and blocks, a real ring
  bell, a duck that keeps his voice clear, and volume sliders per category.

![The hub over the gym: eight games](Documentation/Media/evidence/menu-hub.jpg)

*The hub (packaged build, UI smoke test capture): the eight games with their inputs and
duration, then calibration, settings, controls and safety, credits and quit.*

![Talking to the opponent](Documentation/Media/phase-g-voice.png)

*Voice smoke test: the player's words (recognised by Whisper from speech, here synthesized
and fed through the real detector) and his reply as subtitles; F4 shows the voice link,
providers, latencies and his mood.*

![Reflex Lights](Documentation/Media/phase-l-drill.png)

*Reflex Lights: the lamp board calls a move; Tobi watches from his corner.*

![Phase F: the opponent in game: wind-up telegraph, strike, hit reaction and guard](Documentation/Media/phase-f-in-game.png)

*The opponent's animation states, captured by the launch smoke test from the clips playing.*

Limits to know: the development machine has an integrated GPU (about 55 FPS at low quality), no webcam and no
microphone, so motion and voice were verified with synthetic input through the real pipelines,
and visual quality must be judged on a discrete-GPU PC.

## Repository layout

| Path | What |
|---|---|
| `UnrealProject/` | UE 5.8 C++ project (`Nexora.uproject`): `NexoraCore` (shared services: tracking, voice link, dialogue rules, personality, settings, front end, hub), `NexoraBoxing` (the boxing game), `NexoraDrills` (Reflex Lights) |
| `UnrealProject/Data/Personas/` | Persona files: who the opponent is, his line library and recorded-take envelopes |
| `MotionTracking/` | Python webcam tracking service (pose -> live arms and head, punch/guard/slip moves, over local UDP) |
| `VoiceService/` | Python voice service: microphone, Whisper speech recognition, Kokoro voice, dialogue model providers ([README](VoiceService/README.md)) |
| `AudioAssets/` | Licensed audio sources, the scripted audio build, the recorded voice lines |
| `BlenderAssets/` | Scripted character pipeline (Blender + MPFB): characters, animation clips, exports ([README](BlenderAssets/README.md)) |
| `Documentation/Characters/` | Character records (identity, construction, licences) |
| `Documentation/Design/` | The original design pack (vision, rules, gameplay, architecture, roadmap, audio, AI) |
| `Documentation/Technical/` | Specs: [tracking event protocol](Documentation/Technical/Tracking_Event_Protocol.md), [voice link protocol](Documentation/Technical/Voice_Link_Protocol.md) |
| `Documentation/User_Guide.md` | Setting up and playing, safety, privacy, troubleshooting |
| `Assets/ASSET_MANIFEST.csv`, `CREDITS.md` | Source and licence record for every third-party asset; credits |
| `Scripts/` | Build, import, test, smoke-test and packaging scripts; the GitHub auto-sync |
| `ClaudeSessions/` | Redacted exports of the Claude Code sessions that build this project |

## Requirements (development machine)

- Unreal Engine 5.8, Visual Studio 2022 Build Tools (MSVC 14.44+), Windows SDK 10.0.22621+
- Python 3.12, Git + Git LFS
- Blender 5.x for asset scripts
- A USB webcam and microphone to play with motion and voice (keyboard and gamepad always work)

## Build, test and play (Windows)

All scripts find UE 5.8 automatically. You can also pass `-EngineDir` or set `NEXORA_UE_ROOT`.
Logs go to `.build-logs/`.

```powershell
# Build and unit tests
powershell -ExecutionPolicy Bypass -File Scripts\build_editor.ps1        # editor target (all modules)
powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1           # tracker pytest + Unreal "Nexora.*" automation
VoiceService\.venv\Scripts\python -m pytest VoiceService\tests         # voice service tests

# Smoke tests: each launches the real game, plays, takes screenshots, exits 0 on PASS
powershell -ExecutionPolicy Bypass -File Scripts\run_smoke_test.ps1          # scripted fight, animation captures, audio checks
powershell -ExecutionPolicy Bypass -File Scripts\run_ui_smoke_test.ps1       # drives the menus with key presses
powershell -ExecutionPolicy Bypass -File Scripts\run_games_smoke_test.ps1    # the seven other games, each with a scripted player
powershell -ExecutionPolicy Bypass -File Scripts\run_audio_smoke_test.ps1    # records the game's audio output and analyses it
powershell -ExecutionPolicy Bypass -File Scripts\run_tracking_smoke_test.ps1 # the real tracker (synthetic landmarks) over UDP
powershell -ExecutionPolicy Bypass -File Scripts\run_voice_smoke_test.ps1    # the real voice service, simulated microphone

# Packaged build (Windows, Development) plus smoke tests of the package
powershell -ExecutionPolicy Bypass -File Scripts\package_game.ps1

# Portable single file for players (Shipping game + voice service + webcam tracker, each helper
# with its own Python and models): Packaged\Portable\Nexora.exe, then every smoke test through it
powershell -ExecutionPolicy Bypass -File Scripts\build_portable.ps1
```

How the portable file works: a small launcher (`Scripts/portable/NexoraLauncher.cs`, compiled
with the C# compiler that comes with Windows) followed by a ZIP of the Shipping game, a Python
3.12 runtime, the voice service with Whisper and Kokoro, and the tracker with its pose model. The
first start unpacks the ZIP into `%LOCALAPPDATA%\Nexora\App\<version>`; every start then runs the
helpers and the game like `Play Nexora.cmd`. The build fails if any staged file contains a
private string or this PC's folder paths (it blanks the build folder compiled into the game's
own code). `Scripts/portable/test_portable.ps1` unpacks it from scratch and runs the sparring,
UI, seven games, voice (bundled service) and tracking (bundled tracker) smoke tests through it;
Shipping has no log, so each test also writes its result line to `Saved/Smoke/SmokeResults.txt`.

Content is generated by scripts and committed, so it only needs rebuilding when its sources
change:

```powershell
powershell -ExecutionPolicy Bypass -File Scripts\generate_level.ps1                 # the gym level from the C++ actors
powershell -ExecutionPolicy Bypass -File BlenderAssets\setup_blender_tools.ps1      # once: Blender profile with MPFB + CC0 assets
powershell -ExecutionPolicy Bypass -File BlenderAssets\build_characters.ps1         # characters and animation clips
powershell -ExecutionPolicy Bypass -File Scripts\import_characters.ps1              # into /Game/Nexora/Characters
VoiceService\.venv\Scripts\python -m nexora_voice render-lines --persona Opponent01 --out AudioAssets\Voice\Opponent01 --check
VoiceService\.venv\Scripts\python AudioAssets\build_audio.py --check-speech        # effects, bell, ambience, music
powershell -ExecutionPolicy Bypass -File Scripts\import_audio.ps1                   # into /Game/Nexora/Audio
```

To play, double-click `Play Nexora.cmd` (the packaged game with its helpers), run the packaged
`Packaged\Windows\Nexora.exe` on its own, open `UnrealProject/Nexora.uproject` in the editor and
press Play, or run `UnrealEditor.exe UnrealProject\Nexora.uproject -game -windowed`. The game opens on the hub; the first start asks about safety
and the microphone. The full guide: [Documentation/User_Guide.md](Documentation/User_Guide.md).

| Action | Keyboard / mouse | Gamepad |
|---|---|---|
| Left / right punch | Q / E, or left / right mouse | LB / RB |
| Guard (hold) | Space or Left Shift | LT |
| Slip left / right | A / D or arrow keys | D-pad left / right |
| Pause menu | P or Esc | Start / Menu |
| Start / restart | Enter | A |
| Talk (push-to-talk mode) | hold V | right stick button |
| Type to the opponent | T, then Enter | |
| Tracking / voice debug overlays | F3 / F4 | View / Select (F3) |

Combat basics: the opponent telegraphs each strike, and the attacking glove glows. To deal with it,
guard to block, slip to dodge, or punch late in the wind-up to land a counter. Every punch costs
stamina.

### Playing with the webcam

Start Nexora; the tracker finds the camera by itself and **the virtual arms and head move as you
do, at once, with nothing to calibrate**. A small figure in the lower right shows what the camera
sees, and a message says what is wrong if it does not see you (no camera, too dark, hands not in
view, too close). Punch, raise your fists, lean: the same movements are the moves of every game.

If your left arm moves the right glove (some cameras deliver a mirrored picture), use
Settings > Gameplay > "Swap left and right". By hand: `MotionTracking\.venv\Scripts\python -m
nexora_tracking run --preview`. The game listens on `udp://127.0.0.1:47777` (moves) and `47778`
(arms), loopback only; F3 shows the link.

Without a camera, `python -m nexora_tracking synthetic --scenario demo --loop` drives the game
with generated movements. To change the port, use `-NexoraTrackingPort=N` on the game and
`--port N` on the tracker. `-NoNexoraTracking` turns the receiver off.

### Talking to the opponent

Start the voice service next to the game (setup: [VoiceService/README.md](VoiceService/README.md)):
`VoiceService\.venv\Scripts\python -m nexora_voice serve` (add `--llm anthropic` with an
`ANTHROPIC_API_KEY`, or `--llm ollama`, for free replies; without a model he answers from his
line library). Turn the microphone on in Settings > Voice. Without the service he still talks
(recorded lines, subtitles), and you can type to him with T.

## Auto-sync

This repository is pushed automatically by `Scripts/nexora_sync.py` after every Claude Code turn
and once a day. Session transcripts are redacted (e-mail addresses, secrets, private strings,
embedded images) before they are committed, and every commit is scanned for secrets before push.
