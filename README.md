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
shapes, a procedurally animated placeholder opponent, rounds, stamina, scoring and a HUD. Webcam
tracking, voice, real characters, audio and final art come in later phases.

![Phase C baseline: first-person view of the blockout ring and placeholder opponent](Documentation/Media/phase-c-baseline.png)

*Phase C baseline captured by the automated launch smoke test (blockout art).*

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

Combat basics: the opponent telegraphs each strike, and the attacking glove glows. To deal with it,
guard to block, slip to dodge, or punch late in the wind-up to land a counter. Every punch costs
stamina.

## Auto-sync

This repository is pushed automatically by `Scripts/nexora_sync.py` after every Claude Code turn
and once a day. Session transcripts are redacted (e-mail addresses, secrets, private strings,
embedded images) before they are committed, and every commit is scanned for secrets before push.
