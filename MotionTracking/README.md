# Nexora Motion Tracking Service

Python service that turns a webcam view of the player into boxing input events
for the Unreal Engine game, using the **Tracking Event Protocol v1**
(`../Documentation/Technical/Tracking_Event_Protocol.md`): one JSON object per
UDP datagram to `127.0.0.1:47777`.

```
camera -> MediaPipe PoseLandmarker -> live body following (no calibration)
       |-> arms + head, every picture        -> Pose Stream, UDP port 47778
       '-> punches / guard / slips           -> Tracking Event Protocol, UDP port 47777
```

> **Verification status.** The live path (`run`) is tested end to end on pictures: a filmed
> character with known joint positions (`tools/render_test_player.py`, 20 s of arm movements, a
> guard, six punches, two leans) and Wikimedia videos of real people. On the film every punch is
> recognised with the right hand, plus both leans and the guard, at 30, 15, 10 and 8 pictures per
> second, with no false moves; on 51 s of a real person signing there are no false moves either.
> `Scripts/run_follow_test.ps1` runs it through the real game and compares the drawn gloves with
> the true hands. **Not tested yet:** a physical webcam on the development PC (it has none), poor
> light, loose clothes, several people in view.
>
> Until 2026-12-02 `run` needed a two-second calibration that real movement never passed, sent
> no arm positions, and only tried camera 0. That detector is still there as `run --calibrated`
> and drives the recorded `synthetic` scenarios.

## Setup (Windows, Python 3.12)

From this `MotionTracking/` folder, in PowerShell:

```powershell
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements-dev.txt   # runtime + pytest (exact pins)
.venv\Scripts\python -m pip install -e . --no-deps            # makes `python -m nexora_tracking` importable
.venv\Scripts\python scripts\download_model.py                # pose model -> models/ (SHA-256 verified)
```

The model download is needed only for the live `run` command. Tests and
`synthetic` mode need neither the model nor a camera.

## Commands

All commands: `.venv\Scripts\python -m nexora_tracking <command> [options]`
(add `--log-level DEBUG` for more detail).

| Command | Purpose |
|---|---|
| `run [--camera N] [--preview] [--host H] [--port P] [--config FILE] [--model FILE] [--save-calibration FILE] [--duration S]` | Live webcam tracking. |
| `synthetic [--scenario demo\|punches\|guard\|dodge\|stress] [--loop] [--iterations N] [--fast] [--seed N] [--host H] [--port P] [--quiet]` | Streams events produced by the **real classifier** from synthetic landmarks. Nothing is hand-written. |
| `listen [--host H] [--port P] [--count N] [--duration S] [--no-heartbeats]` | Debug receiver modelling receiver rules 1–7: fields, retired sessions, seq, 60 actions/s plus 200 datagrams/s, heartbeat state reconciliation, connection state. Prints every datagram, including each heartbeat's state and any state it had to correct. Exits 1 if anything was rejected. |

### Testing the Unreal receiver without a camera

The game's receiver is `UPlayerTrackingSubsystem` (`UnrealProject/Source/NexoraCore`). Start
the game, run one of these, and press F3 in the game to watch each event arrive:

```powershell
# Streams calibration, punches, guard, dodges, tracking lost/restored to 127.0.0.1:47777 in real time (~15 s)
.venv\Scripts\python -m nexora_tracking synthetic --scenario demo
# Keep it going (new noise every loop):
.venv\Scripts\python -m nexora_tracking synthetic --scenario demo --loop
```

To watch the stream yourself without Unreal, run `listen` in one terminal and
`synthetic` in another (use the same `--port`). `--scenario stress` sends
punches faster than the cooldown, rapid dodges, glitches and occlusions. Use it
to check that the receiver copes with bursts. The tracker still stays under
60 msg/s.

`..\Scripts\run_tracking_smoke_test.ps1` automates this: it launches the game, streams one
`demo` session, stops for longer than the 2 s connection timeout, restarts the tracker, and
passes only if both sessions reached the fight with nothing rejected.

### Live mode

```powershell
.venv\Scripts\python -m nexora_tracking run --preview
```

Sit or stand 0.7 - 2.5 m from the camera with head, shoulders and hands in the picture and light
in front of you. There is nothing to calibrate. `--preview` shows the mirrored picture with the
detected arms; processing always uses the unmirrored one. Other options: `--camera N` (default:
the first camera that shows a real picture), `--video FILE_OR_FOLDER` (a recording instead of the
camera), `--duration S`.

* **Arms** (`live.py`): where the joints are in the picture is accurate to a few pixels; how far
  they are towards the camera comes from foreshortening (bones do not change length; the longest
  each bone has looked is learnt while playing) and the estimator's own 3D guess decides towards
  or away. Directions are sent as unit vectors, so every player gets the full reach of the game's
  arms.
* **Moves** are read from the same signals over a fixed time, so 10 and 30 pictures per second
  behave the same.
* **Camera** (`live_capture.py`): tries every camera and both Windows camera systems, skips black
  ones (virtual cameras, closed shutters), re-opens after unplugging, and with several cameras
  moves on when nobody is in view. Pose model "full"; "lite" when a picture takes over 85 ms.
* **Status**: the game is told five times a second what is wrong (no camera, black picture, too
  dark, nobody in view, hands not visible, too close), even when nothing works.

If the camera is missing or unplugged, the service logs it, retries every
2 s, keeps sending heartbeats and sends `TRACKING_LOST`. It resumes once the
camera comes back.

## What is sent

| Event | When | confidence |
|---|---|---|
| `HEARTBEAT` | every 500 ms, always (even with no camera); carries `guard_active`, `tracking_ok`, `calibrated` | 1.0 |
| `CALIBRATED` | calibration succeeded | 1.0 |
| `LEFT_PUNCH` / `RIGHT_PUNCH` | forward punch by the player's left/right hand; per-hand cooldown 250 ms | classifier, >= `min_confidence` |
| `GUARD_ON` | both wrists in the calibrated face zone for >= 200 ms | classifier, >= `min_confidence` |
| `GUARD_OFF` | guard released (also sent **before** `TRACKING_LOST` and on recalibration if guard was on) | 1.0 |
| `DODGE_LEFT` / `DODGE_RIGHT` | (experimental) shoulder midpoint shifted >= 0.35 shoulder widths to the player's left/right; shared cooldown 600 ms | classifier, >= `min_confidence` |
| `TRACKING_LOST` / `TRACKING_RESTORED` | torso visibility below 0.5 for 300 ms / back above 0.65 for 300 ms, or no camera frames for 500 ms | 1.0 |

* `min_confidence` (default 0.6) gates the *action* events (punches, dodges,
  `GUARD_ON`). State events (`GUARD_OFF`, `CALIBRATED`, `TRACKING_*`,
  `HEARTBEAT`) are always sent with confidence 1.0, matching the protocol's
  "Action vs state events" table.
* Every `HEARTBEAT` carries the tracker's current `guard_active`,
  `tracking_ok` and `calibrated` state, read after that loop iteration's
  events were sent. A receiver therefore corrects a lost `GUARD_OFF` or
  `TRACKING_RESTORED` within 500 ms. A test drops a `GUARD_OFF` from a real
  stream and checks this.
* `timestamp_ms` is the sender's monotonic clock at send time (ms since the
  tracker process started). `capture_latency_ms` = send time minus camera
  frame capture time. It is present on events produced from a frame and absent
  on `HEARTBEAT`.
* Integer fields are always encoded as plain integers (`42`, never `42.0`).
  The validator models the receiver: it accepts integral floats and rejects
  non-integral values and booleans.
* `session_id` is random per process start (16 chars). `seq` starts at 0 and
  increments by 1 per message.
* Total output is capped at 60 datagrams per rolling second. Action events may
  use at most 50 of those, so state events always have room. The sender never
  blocks on the network: UDP sends are non-blocking, and failures are counted
  and logged (rate-limited).

## Coordinates, left/right and mirroring

* MediaPipe names landmarks by the person's anatomical side. In an
  **unmirrored** webcam image the player's left appears on the image's right.
  The service processes unmirrored frames, so `LEFT_*` means the player's left.
* If your camera driver or vendor app delivers an already-mirrored ("selfie")
  image, set `camera.mirrored_input = true`. Frames are then flipped back
  before pose estimation. Otherwise punches and dodges would come out
  left/right swapped. This cannot be detected automatically.
* After calibration, landmarks are normalised to a player-centric frame:
  * origin: current shoulder midpoint
  * unit: calibrated shoulder width (sw)
  * axes: +x is the player's right, +y is up, +z is toward the camera

  Dodges use the shoulder midpoint's offset from the calibrated neutral
  position.

## Recognition rules (summary)

* **Punch.** A stroke starts when the wrist's forward (toward-camera) velocity
  exceeds 1.5 sw/s. Confidence combines three cues:
  `0.4·velocity + 0.3·elbow opening beyond the calibrated guard angle + 0.3·wrist displacement from the calibrated guard position`.
  The event fires mid-stroke at confidence >= 0.8, or at stroke end if the
  peak is >= `min_confidence`. A stroke must last >= 50 ms and move the wrist
  >= 0.2 sw forward, which rejects feints and single-frame glitches.
* **Guard.** The zone is an ellipse in the frontal plane around the calibrated
  face position. The exit zone is 1.25 times larger (hysteresis). A wrist more
  than 0.45 sw in front of its guard position counts as punching, not guarding.
* **Dodge (experimental).** Lateral shift beyond 0.35 sw. The shift must return
  within 0.2 sw before the next dodge. The neutral position slowly follows
  slow drift.
* **Calibration failure reasons:**

  | Reason | Meaning |
  |---|---|
  | `NOT_ENOUGH_FRAMES` | too few camera frames in the window |
  | `TOO_DARK` / `TOO_BRIGHT` | mean brightness outside 40–220 |
  | `LOW_VISIBILITY` | face, shoulders, elbows or wrists not visible in >= 80% of frames |
  | `TOO_FAR` / `TOO_CLOSE` | shoulder span < 8% or > 60% of the image width |
  | `TOO_MUCH_MOTION` | the player did not hold still |
  | `HANDS_NOT_IN_GUARD` | arms hanging down or straight |

## Configuration

`config/default.toml` is the reference: every key has a comment with its units.
Pass another file with `--config my.toml` (or a `.json` with the same
structure). Omitted keys keep their defaults, and unknown keys are rejected so
typos fail loudly.

| Section | Contents |
|---|---|
| `[transport]` | host and port, heartbeat interval, rate cap |
| `[events]` | `min_confidence` |
| `[camera]` | index, resolution, backend, `mirrored_input`, reconnect interval, frame timeout, model path, MediaPipe thresholds |
| `[smoothing]` | One Euro filter parameters, glitch gate |
| `[calibration]` | duration and the sanity-check limits |
| `[tracking]` | lost/restore thresholds and hold times |
| `[punch]`, `[guard]`, `[dodge]` | all recognition thresholds, weights and cooldowns |

## Running the tests

```powershell
.venv\Scripts\python -m pytest -q
```

The tests never open a camera, never import mediapipe and never sleep: time
is injected with a fake clock. They cover:

* protocol encoding: byte-exact match with the documented example, the
  event-name table cross-checked against the protocol document, every field
  rule, and the datagram size limit
* the heartbeat schedule, rate limiting, and non-blocking/failing UDP sends
* One Euro filter behaviour
* calibration success and every failure reason
* each action detected from synthetic sequences with the correct side
* no false actions during idle, guard or noise, and glitch rejection
* cooldowns, tracking lost/restored, and GUARD_OFF before TRACKING_LOST
* capture-loop control flow with a fake camera (unavailable, connect,
  disconnect)
* end-to-end loopback over a real UDP socket, where every datagram is
  validated by a reference receiver model
* the `synthetic` and `listen` CLIs run as subprocesses
* protocol conformance: 137 vectors in
  `../Documentation/Technical/Tracking_Protocol_v1_Vectors.json`, each a raw datagram plus the
  verdict the spec requires. They are generated from a hand-written list by
  `scripts/make_protocol_vectors.py` (`--check` reports a stale file). The Unreal test
  `Nexora.Tracking.Protocol.ConformanceVectors` checks the C++ receiver against the same file.

## Known limitations

* **Live accuracy is unverified.** It has not been tested with a real camera,
  and every threshold was tuned on synthetic data. In particular, MediaPipe's
  monocular depth (`z`) for wrists is noisy and tends to underestimate motion
  toward the camera. Both the forward-velocity cue and the elbow angle depend
  on it, so real punches may score lower than synthetic ones.
* **A single webcam cannot measure punch force or speed** in physical units.
  Confidence is a heuristic score, not a probability, and must not be
  presented as a biomechanical or health metric (doc 09).
* Poor or back lighting, occlusion (arms crossing the body, loose clothing,
  other people in view), camera angle and distance all degrade tracking.
  Hooks and uppercuts are not modelled. Only straight forward punches are
  recognised, and a hook may be missed or misread.
* Distances are normalised by the shoulder width captured at calibration.
  Recalibrate (`c`) after moving notably closer to or further from the camera.
* Dodge detection is experimental. Walking sideways quickly will register as a
  dodge.
* The service follows one person (`num_poses = 1`).

## Dependencies and licenses

| Package | Version | License | Notes |
|---|---|---|---|
| mediapipe | 1.2.3 | Apache-2.0 | Tasks API `PoseLandmarker`. The legacy `mp.solutions` API no longer exists in 1.x. |
| opencv-contrib-python | 5.1.0.95 | Apache-2.0 (wheel bundles LGPL FFmpeg) | Required by mediapipe 1.2.3. Gives camera access and the preview window. Do not also install `opencv-python(-headless)`. |
| numpy | 2.5.5 | BSD-3-Clause | |
| pytest (dev) | 9.2.0 | MIT | |

Transitive pins are listed in `requirements.txt`.

**Model asset (for the asset manifest):**

| Field | Value |
|---|---|
| File | `models/pose_landmarker_lite.task` (5,777,746 bytes) |
| Source | https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task |
| SHA-256 | `59929e1d1ee95287735ddd833b19cf4ac46d29bc7afddbbf6753c459690d574a` (verified by `scripts/download_model.py`; the same hash is listed on the Hugging Face mirror `litert-community/MediaPipe-PoseLandmarker-Lite`) |
| Creator | Google (MediaPipe, BlazePose GHUM 3D) |
| License | Apache-2.0, confirmed 2026-12-01: Google's model card "Model Card BlazePose GHUM 3D" (covers Lite, Full and Heavy; PDF in https://huggingface.co/litert-community/MediaPipe-PoseLandmarker-Lite, SHA-256 e982460cedece5ad9a46aa8f13523328e9ab95d7d5b2b8c99b33f13f6a79ca86) states "LICENSED UNDER Apache License, Version 2.0". Google's Pose Landmarker page links that card for each model. Nexora's use is within its intended uses (one person, fitness/entertainment, within 4 m; no identification or surveillance). The model is not committed or bundled with the game; anyone redistributing it keeps the Apache-2.0 licence text. |
| Optional variant | `--variant full`: `pose_landmarker_full.task`, SHA-256 `5134a3aad27a58b93da0088d431f366da362b44e3ccfbe3462b3827a839011b1` |

`models/` is git-ignored. The tests do not need the model.

## Layout

```
MotionTracking/
  config/default.toml          documented configuration
  scripts/download_model.py    model fetch + SHA-256 verification
  scripts/make_protocol_vectors.py  cross-language protocol conformance vectors
  src/nexora_tracking/
    protocol.py    wire format, enums, validator, session/seq
    transport.py   non-blocking UDP sender, heartbeat scheduler, emitter (min_confidence, rate cap)
    landmarks.py   landmark indices, frame types, coordinate conventions
    filters.py     One Euro filter + glitch gate
    calibration.py neutral-stance calibration, normalisation
    classifier.py  punch / guard / dodge / tracking detectors (pure, deterministic)
    pipeline.py    frames -> calibration/classifier -> emitter (shared by live + synthetic)
    synthetic.py   synthetic skeleton generator + scenario library
    runner.py      synthetic scenario streaming
    listener.py    reference receiver model + `listen`
    capture.py     OpenCV camera thread, MediaPipe estimator, preview, live loop
    cli.py         `python -m nexora_tracking ...`
  tests/                       pytest suite
```
