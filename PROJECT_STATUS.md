# Project Status

_Last updated: 2026-11-30_

## Environment (Phase A — inspected 2026-11-30)

| Item | Found |
|---|---|
| Unreal Engine | 5.8.3 (launcher build), C:\Program Files\Epic Games\UE_5.8 |
| C++ toolchain | VS 2022 Build Tools, MSVC 14.44.35207, Windows SDK 10.0.22621 / 10.0.26100 |
| Blender | 5.3 |
| Python | 3.12 (numpy, opencv-python-headless, websockets, faster-whisper present) |
| Git / LFS / gh | present |
| CPU / RAM | Intel i7-8700 (6 cores), 64 GB |
| GPU | **Intel UHD Graphics 630 only (integrated)** |
| Session | **Remote Desktop (RDP)** |
| Webcam | **none detected** (only RDP camera redirection bus) |
| Microphone | **RDP "Remote Audio" only** |

### Constraints that affect the plan
1. **GPU:** an integrated UHD 630 cannot render the "realistic" target (Lumen, Nanite, virtual
   shadow maps) at usable frame rates. Development can continue (compile, headless tests,
   low-scalability preview), but visual quality must be judged on a discrete-GPU machine.
   A target PC still needs to be chosen and documented.
2. **No local webcam/mic:** live motion tracking and voice can only be tested if the RDP client
   redirects its camera/microphone, or on a machine with local devices. Tracking logic is
   developed and tested with synthetic landmark data.

## Done
- Design pack imported into `Documentation/Design/`.
- Tracking event protocol v1 specified (`Documentation/Technical/Tracking_Event_Protocol.md`).
- Repository structure, `.gitignore`, `.gitattributes` (LFS for binary assets).
- UE 5.8 project skeleton: `Nexora.uproject`, `NexoraCore` + `NexoraBoxing` modules, targets, config.
- GitHub auto-sync tooling (`Scripts/nexora_sync.py`) with transcript redaction and secret scan.

## In progress
- Motion-tracking service (`MotionTracking/`) — being implemented with synthetic-data tests.

## Not yet verified
- **The UE project has not been confirmed to compile.** The first build was interrupted.
- Nothing has been launched in the editor; no level, character, audio or UI exists yet.

## Blockers / manual prerequisites
- GitHub: `gh` must be logged in as `skdreamdev-src` for auto-push (one-time).
- Discrete-GPU target PC for visual work; webcam + microphone for live input testing.
