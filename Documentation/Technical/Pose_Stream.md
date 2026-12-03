# Pose Stream v1

How the virtual arms follow the player. A continuous, loopback-only UDP channel from the webcam
tracker to the game, next to the [Tracking Event Protocol](Tracking_Event_Protocol.md) (which
carries discrete moves and is unchanged). Port: event port + 1 (default 47778).

One compact JSON datagram (at most 1024 bytes, plain ASCII) per processed camera picture, and at
least five per second when there is no picture. Each is complete, so losing some is harmless.

| Field | Meaning |
|---|---|
| `v`, `k` | `1`, `"pose"` |
| `sid`, `seq` | tracker session id (8-32 characters), increasing integer; older `seq` in a session is ignored |
| `t`, `lat` | sender milliseconds; milliseconds from the picture's capture to sending |
| `st` | `starting`, `no_camera`, `no_person`, `partial` (no hands), `ok` |
| `hint` | `NO_CAMERA`, `CAMERA_BLACK`, `TOO_DARK`, `NO_PERSON`, `SHOW_HANDS`, `STEP_BACK`, `COME_CLOSER` or empty |
| `cam`, `fps` | camera number (-1: none), pictures processed per second |
| `al`, `ar` | left / right arm `[ux,uy,uz, fx,fy,fz, confidence]`: unit vectors shoulder to elbow and elbow to wrist in player axes (x = the player's right, y = up, z = towards the camera); absent while unseen |
| `hd` | head and shoulders relative to the resting place, in shoulder widths: right, up, closer |
| `fig` | nine points `x, y, visibility` (0..1, mirrored): nose, then left and right shoulder, elbow, wrist, hip |

The game (`NexoraPose::Parse`) rejects anything out of range, not finite or not a unit vector.
A pose older than 0.6 s is not used: the arms relax to the animated ones (keyboard, gamepad).

In the game (`FNexoraPlayerArms`): directions drive arms of fixed length from shoulders in front
of the camera; gloves near the edge of the view slide along it instead of disappearing; between two
pictures the glove keeps its motion for up to 60 ms; a punch (from any input) drives the glove
fully out unless the arm is already out. "Swap left and right" mirrors everything.

Code: `MotionTracking/src/nexora_tracking/{live,live_capture,pose_stream}.py`,
`NexoraCore/{Tracking/PlayerPose, Characters/NexoraPlayerArms, UI/NexoraPoseHud}`.
Tests: `MotionTracking/tests/test_live.py`, `Nexora.Pose.*`, `Scripts/run_follow_test.ps1`.
