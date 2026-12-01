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
A blockout baseline is playable with keyboard or gamepad. It has a gym and ring built from basic
shapes, a procedurally animated placeholder opponent, rounds, stamina, scoring and a HUD.

The webcam tracker is now connected to the game: punches, guard and slips detected by
`MotionTracking/` arrive over UDP and drive the fight, while keyboard and gamepad stay active.
This is verified end to end with the tracker's synthetic mode. It has not yet been tried with a
real webcam, because the development machine has none. Voice, real characters, audio and final
art come in later phases.

![Phase C baseline: first-person view of the blockout ring and placeholder opponent](Documentation/Media/phase-c-baseline.png)

*Phase C baseline captured by the automated launch smoke test (blockout art).*

![Phase E: the fight driven by the tracker over UDP, with the F3 tracking debug overlay](Documentation/Media/phase-e-tracking.png)

*Phase E tracking smoke test: the Python tracker plays the fight over UDP. The F3 overlay
shows the link, the tracker's state, the last event and its latency, and what the fight did with it.*

## Repository layout

| Path | What |
|---|---|
| `UnrealProject/` | UE 5.8 C++ project (`Nexora.uproject`): `NexoraCore` (shared services) and `NexoraBoxing` (boxing game module) |
| `MotionTracking/` | Python webcam tracking service (pose → punch/guard/dodge events over local UDP) |
| `BlenderAssets/` | Scripted/procedural Blender sources for original assets |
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

The game listens for the tracker on `udp://127.0.0.1:7777` (loopback only). The bottom-right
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
