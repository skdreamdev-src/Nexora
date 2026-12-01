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
| `confidence` | number | yes | `0.0 <= confidence <= 1.0`. Always `1.0` for state events (see "Action vs state events"). |
| `timestamp_ms` | integer | yes | Sender **monotonic** clock in ms at **send** time (not wall clock, not frame time). `0 <= timestamp_ms < 2^53`. Only meaningful relative to other messages from the same `session_id`. |
| `seq` | integer | yes | Starts at 0 per `session_id`, increments by 1 per message sent. `0 <= seq < 2^53`. |
| `session_id` | string | yes | Random per tracker process start. 8–32 chars, `[A-Za-z0-9_-]`. |
| `source` | string | yes | `"webcam"`, `"keyboard"` or `"synthetic"`. |
| `capture_latency_ms` | integer | no | Time from camera frame capture to send, `0..5000`. Shown in the debug overlay. |
| `guard_active` | boolean | HEARTBEAT only | Tracker's current guard state. |
| `tracking_ok` | boolean | HEARTBEAT only | `false` between `TRACKING_LOST` and `TRACKING_RESTORED`. |
| `calibrated` | boolean | HEARTBEAT only | Whether a successful calibration is in effect. |

The three state fields are **required on HEARTBEAT** and ignored on every other
event. They make state self-healing over lossy UDP: the receiver reconciles its
guard/tracking/calibration state from every heartbeat, so a lost `GUARD_OFF`
or `TRACKING_RESTORED` is corrected within one heartbeat interval (500 ms).

Unknown extra fields are ignored (forward compatibility). Wrong types,
out-of-range values or missing required fields cause the whole message to be
rejected and counted in the receiver's `RejectedCount` statistic.

**Integers on the wire:** senders MUST encode integer fields without a fraction
or exponent (`42`, never `42.0`). Receivers MUST accept any JSON number whose
value is integral (UE's JSON parser stores all numbers as `double` and cannot
tell `42` from `42.0`), and reject non-integral values for integer fields.

## Action vs state events

| Kind | Events | Confidence filter | Receiver rate limit |
|---|---|---|---|
| Action | `LEFT_PUNCH`, `RIGHT_PUNCH`, `DODGE_LEFT`, `DODGE_RIGHT`, `GUARD_ON` | Sent only if `confidence >= min_confidence` | Subject to the action limit |
| State | `GUARD_OFF`, `CALIBRATED`, `TRACKING_LOST`, `TRACKING_RESTORED`, `HEARTBEAT` | Always sent, `confidence = 1.0` | Never dropped by the action limit |

`GUARD_OFF` is never filtered: dropping it would leave the player guarding.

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
{"schema_version":1,"event":"HEARTBEAT","confidence":1.0,"timestamp_ms":123500,"seq":43,"session_id":"k3J9xQ2b","source":"webcam","guard_active":true,"tracking_ok":true,"calibrated":true}
```

## Receiver rules (Unreal side)

1. Drop datagrams > 1024 bytes or that are not valid UTF-8 JSON objects.
2. Validate every field per the tables above; reject on any violation.
3. A new `session_id` resets sequence tracking (tracker restarted). The
   replaced id is added to a list of at least 4 **retired** session ids;
   datagrams from a retired id are dropped, so a late packet from the old
   process cannot hijack sequence tracking after a restart.
4. Within a session, drop messages with `seq <=` last accepted `seq`
   (duplicates / reordering).
5. Rate limits: at most 60 **action** events per rolling second (excess
   dropped and counted); at most 200 datagrams of any kind per rolling second
   (flood guard). State events are never dropped by the action limit.
6. On every `HEARTBEAT`, set guard / tracking / calibration state from its state
   fields. `TRACKING_LOST` also clears guard.
7. Connection state: `Connected` while any valid message arrived in the last
   2000 ms, otherwise `Disconnected`. On disconnect, clear guard. Disconnect
   must never freeze gameplay; keyboard/gamepad fallback stays active at all
   times.
8. Gameplay cooldowns and combat rules are applied by `UBoxingCombatSubsystem` (NexoraBoxing), not by
   the transport layer. The tracker also applies its own cooldowns to avoid
   flooding.

## Sender rules (tracker side)

1. Send `HEARTBEAT` every 500 ms, with the current `guard_active`,
   `tracking_ok` and `calibrated` state.
2. Apply per-action cooldowns before sending (defaults: punch 250 ms per hand,
   dodge 600 ms shared between left and right).
3. Only send **action** events with `confidence >= min_confidence` (default
   0.6, configurable). State events are always sent.
4. Send `GUARD_OFF` before `TRACKING_LOST` if guard was active.
5. Cap total output at 60 datagrams per second.
6. Never block the capture loop on network I/O (UDP send is non-blocking;
   failures are logged and ignored).
