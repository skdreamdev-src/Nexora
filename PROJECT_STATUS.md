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

- Motion-tracking service (`MotionTracking/`, Phase D): MediaPipe 1.2.3 Tasks `PoseLandmarker`,
  One Euro smoothing, calibration, punch/guard/dodge classifier, UDP sender, synthetic scenarios,
  `run` / `synthetic` / `listen` CLI. **290 tests pass** (synthetic data). Synthetic → UDP → listener
  verified end to end (43/43 datagrams accepted).
- Protocol v1 amended: heartbeat carries guard/tracking/calibration state; action vs state event
  rules; integer encoding; retired session ids.

- Tracker updated for the protocol amendments (heartbeat state fields, integral-number handling,
  retired session ids, action/state rate limits). A dropped GUARD_OFF is corrected by the next
  heartbeat within 500 ms (tested over real UDP).

## In progress
- Nothing running. Next: Phase C (UE project compile + baseline level).

## Known limitations of the tracker
- **Never run against a real camera** (none on this machine). Recognition accuracy is unknown;
  punch detection leans on MediaPipe's noisy wrist depth (`z`) and all thresholds are tuned on
  synthetic data — they must be re-tuned with real footage.
- Uses `opencv-contrib-python` (mediapipe dependency; GUI needed for preview), not the headless build.
- Pose model licence must be confirmed before release (see `Assets/ASSET_MANIFEST.csv`).

## Not yet verified
- **The UE project has not been confirmed to compile.** The first build was interrupted.
- Nothing has been launched in the editor; no level, character, audio or UI exists yet.

## Blockers / manual prerequisites
- GitHub: `gh` must be logged in as `skdreamdev-src` for auto-push (one-time).
- Discrete-GPU target PC for visual work; webcam + microphone for live input testing.
