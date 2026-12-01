# NEXORA — Interactive Gaming Universe

A modular interactive games hub built with **Unreal Engine 5.8**, starting with the flagship
**AI Interactive Boxing Simulator**: a fictional boxer who reacts to your real punches, guard and
dodges (webcam motion tracking) and talks back to you (speech recognition + contextual AI
dialogue + voice).

![NEXORA visual concept](a_polished_cinematic_promotional_poster_gui_colla.png)

*AI-generated visual concept for the hub. Concept only — not final art; characters in the final
game are original designs.*

## Status

Early development — see [PROJECT_STATUS.md](PROJECT_STATUS.md) and [TASKS.md](TASKS.md).
The fight is playable with keyboard or gamepad: rounds, stamina, scoring and a HUD in a blockout
gym and ring.

The opponent is now a rigged, animated character: Tobi "The Metronome" Adeyemi, an original boxer
built entirely by scripts from CC0 MakeHuman assets
([character record](Documentation/Characters/Opponent01_Tobi_Adeyemi.md)). He has 13 authored
clips: loops, four strikes whose wind-up is timed to the combat model with a glowing glove
telegraph, and hit, block and stagger reactions.

The webcam tracker is now connected to the game: punches, guard and slips detected by
`MotionTracking/` arrive over UDP and drive the fight, while keyboard and gamepad stay active.
This is verified end to end with the tracker's synthetic mode. It has not yet been tried with a
real webcam, because the development machine has none. Voice, audio, the player's own arms and
final environment art come in later phases.

![Phase F: the opponent in game: wind-up telegraph, strike, hit reaction and guard](Documentation/Media/phase-f-in-game.png)

*Phase F, captured by the launch smoke test from the animation actually playing: the glowing
wind-up glove, a strike reaching the player, a head-snap reaction and the high guard.*

![Phase E: the fight driven by the tracker over UDP, with the F3 tracking debug overlay](Documentation/Media/phase-e-tracking.png)

*Phase E tracking smoke test: the Python tracker plays the fight over UDP, and here a tracked
punch is blocked by the opponent's guard. The F3 overlay shows the link, the tracker's state,
the last event and its latency, and what the fight did with it.*

## Repository layout

| Path | What |
|---|---|
| `UnrealProject/` | UE 5.8 C++ project (`Nexora.uproject`): `NexoraCore` (shared services) and `NexoraBoxing` (boxing game module) |
| `MotionTracking/` | Python webcam tracking service (pose → punch/guard/dodge events over local UDP) |
| `BlenderAssets/` | Scripted character pipeline (Blender + MPFB): characters, animation clips, exports ([README](BlenderAssets/README.md)) |
| `Documentation/Characters/` | Character records (identity, construction, licences) |
| `Documentation/Design/` | The original design pack (vision, rules, gameplay, architecture, roadmap, audio, AI) |
| `Documentation/Technical/` | Technical specs, e.g. the [tracking event protocol](Documentation/Technical/Tracking_Event_Protocol.md) |
| `Assets/ASSET_MANIFEST.csv` | Source and licence record for every third-party asset |
| `Scripts/` | Tooling, including the GitHub auto-sync script |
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
# 1. Compile the editor target (NexoraCore + NexoraBoxing)
powershell -ExecutionPolicy Bypass -File Scripts\build_editor.ps1

# 2. (Re)generate the gym level from the C++ actors (only needed after layout changes)
powershell -ExecutionPolicy Bypass -File Scripts\generate_level.ps1

# 3. Run all automated tests: tracker (pytest) + Unreal automation "Nexora.*" (headless)
powershell -ExecutionPolicy Bypass -File Scripts\run_tests.ps1

# 4. Launch smoke test: plays a scripted fight, saves a screenshot, exits 0 on PASS
powershell -ExecutionPolicy Bypass -File Scripts\run_smoke_test.ps1

# 5. Tracking smoke test: the real Python tracker (synthetic mode, no camera) plays the fight
#    over UDP, disconnects and restarts; exits 0 on PASS. Needs MotionTracking\.venv.
powershell -ExecutionPolicy Bypass -File Scripts\run_tracking_smoke_test.ps1
```

The launch smoke test also saves `NexoraSmoke_WindUp/Strike/HitReaction/Guard.png`: screenshots
of the opponent's animation states, taken from the clips actually playing.

Characters are only rebuilt when their design changes; their Unreal assets are committed. To
rebuild one:

```powershell
powershell -ExecutionPolicy Bypass -File BlenderAssets\setup_blender_tools.ps1   # once: Blender profile with MPFB + CC0 assets
powershell -ExecutionPolicy Bypass -File BlenderAssets\build_characters.ps1      # character, clips, previews
powershell -ExecutionPolicy Bypass -File Scripts\import_characters.ps1           # into /Game/Nexora/Characters
```

To play, open `UnrealProject/Nexora.uproject` in the editor and press Play. You can also run
`UnrealEditor.exe UnrealProject\Nexora.uproject -game -windowed`.

| Action | Keyboard / mouse | Gamepad |
|---|---|---|
| Left / right punch | Q / E, or left / right mouse | LB / RB |
| Guard (hold) | Space or Left Shift | LT |
| Slip left / right | A / D or arrow keys | D-pad left / right |
| Pause | P or Esc | Start / Menu |
| Start / restart | Enter | A |
| Tracking debug overlay | F3 | View / Select |

Combat basics: the opponent telegraphs each strike, and the attacking glove glows. To deal with it,
guard to block, slip to dodge, or punch late in the wind-up to land a counter. Every punch costs
stamina.

### Playing with the webcam

The game listens for the tracker on `udp://127.0.0.1:47777` (loopback only). The bottom-right
status line shows whether it is connected.

1. Set up the tracker once (see [MotionTracking/README.md](MotionTracking/README.md)).
2. Start the game, then start the tracker:
   `MotionTracking\.venv\Scripts\python -m nexora_tracking run --preview`
3. Calibrate in the tracker's preview window: hold your guard stance still for about 2 s. The
   game shows "CALIBRATING" until calibration is done, and "TRACKING LOST" if you leave the view.
4. Punch, raise your guard and slip. Press F3 to see each event, its confidence and latency, and
   what the fight did with it.

Without a camera, `python -m nexora_tracking synthetic --scenario demo --loop` drives the game
with generated movements. To change the port, use `-NexoraTrackingPort=N` on the game and
`--port N` on the tracker. `-NoNexoraTracking` turns the receiver off.

## Auto-sync

This repository is pushed automatically by `Scripts/nexora_sync.py` after every Claude Code turn
and once a day. Session transcripts are redacted (e-mail addresses, secrets, private strings,
embedded images) before they are committed, and every commit is scanned for secrets before push.
