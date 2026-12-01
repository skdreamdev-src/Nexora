# Tracking Event Protocol — v1

Contract between the Python motion-tracking service (`MotionTracking/`) and the
Unreal Engine receiver (`UPlayerTrackingSubsystem` in the `NexoraCore` module).
Both sides MUST be changed together if this document changes; bump
`schema_version` for any incompatible change.

## Transport

| Item | Value |
|---|---|
| Protocol | UDP, one JSON object per datagram |
| Encoding | UTF-8, no BOM |
| Max datagram size | 1024 bytes (receiver drops larger datagrams) |
| Default endpoint | `127.0.0.1:7777` (configurable on both sides) |
| Binding | Receiver binds to loopback only by default. Exposing beyond localhost requires adding authentication first (see 04_Technical_Architecture.md). |

UDP was chosen over WebSocket for v1: events are small, latency-sensitive and
idempotent; a lost punch event is preferable to a delayed one. Heartbeats give
the receiver connection state without a session handshake.

## Message fields

| Field | Type | Required | Rules |
|---|---|---|---|
| `schema_version` | integer | yes | Must equal `1`. |
| `event` | string | yes | One of the event names below. Unknown names are rejected. |
| `confidence` | number | yes | `0.0 <= confidence <= 1.0`. Use `1.0` for HEARTBEAT and keyboard events. |
| `timestamp_ms` | integer | yes | Sender **monotonic** clock in ms (not wall clock). `>= 0`. Only meaningful relative to other messages from the same `session_id`. |
| `seq` | integer | yes | Starts at 0 per `session_id`, increments by 1 per message sent. `0 <= seq < 2^53`. |
| `session_id` | string | yes | Random per tracker process start. 8–32 chars, `[A-Za-z0-9_-]`. |
| `source` | string | yes | `"webcam"`, `"keyboard"` or `"synthetic"`. |
| `capture_latency_ms` | integer | no | Time from camera frame capture to send, `0..5000`. Shown in the debug overlay. |

Unknown extra fields are ignored (forward compatibility). Wrong types,
out-of-range values or missing required fields cause the whole message to be
rejected and counted in the receiver's `RejectedCount` statistic.

## Event names

| Event | Meaning |
|---|---|
| `LEFT_PUNCH` | Player's left hand performed a forward punch. |
| `RIGHT_PUNCH` | Player's right hand performed a forward punch. |
| `GUARD_ON` | Both hands entered the calibrated guard zone and stayed there for the hold time. |
| `GUARD_OFF` | Guard released. |
| `DODGE_LEFT` | Torso shifted left past the calibrated threshold (experimental). |
| `DODGE_RIGHT` | Torso shifted right past the calibrated threshold (experimental). |
| `CALIBRATED` | Neutral stance calibration completed successfully. |
| `TRACKING_LOST` | Player not visible / landmarks below visibility threshold. |
| `TRACKING_RESTORED` | Player visible again after `TRACKING_LOST`. |
| `HEARTBEAT` | Liveness signal, sent every 500 ms even when idle. |

"Left"/"right" always mean the **player's** anatomical left/right, never
image-space left/right. The tracker is responsible for un-mirroring.

## Example

```json
{"schema_version":1,"event":"LEFT_PUNCH","confidence":0.87,"timestamp_ms":123456,"seq":42,"session_id":"k3J9xQ2b","source":"webcam","capture_latency_ms":38}
```

## Receiver rules (Unreal side)

1. Drop datagrams > 1024 bytes or that are not valid UTF-8 JSON objects.
2. Validate every field per the table above; reject on any violation.
3. A new `session_id` resets sequence tracking (tracker restarted).
4. Within a session, drop messages with `seq <=` last accepted `seq`
   (duplicates / reordering).
5. Rate limit: accept at most 60 messages per rolling second; excess is dropped
   and counted.
6. Connection state: `Connected` while any valid message arrived in the last
   2000 ms, otherwise `Disconnected`. Disconnect must never freeze gameplay;
   keyboard/gamepad fallback stays active at all times.
7. Gameplay cooldowns and combat rules are applied by `UCombatSubsystem`, not by
   the transport layer. The tracker also applies its own cooldowns to avoid
   flooding.

## Sender rules (tracker side)

1. Send `HEARTBEAT` every 500 ms.
2. Apply per-action cooldowns before sending (defaults: punch 250 ms per hand,
   dodge 600 ms).
3. Only send action events with `confidence >= min_confidence` (default 0.6,
   configurable).
4. Never block the capture loop on network I/O (UDP send is non-blocking;
   failures are logged and ignored).
