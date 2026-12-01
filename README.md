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
Nothing here is a playable build yet.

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
- A USB webcam and microphone to play with motion and voice (keyboard/gamepad fallback planned)

## Auto-sync

This repository is pushed automatically by `Scripts/nexora_sync.py` after every Claude Code turn
and once a day. Session transcripts are redacted (e-mail addresses, secrets, private strings,
embedded images) before they are committed, and every commit is scanned for secrets before push.
