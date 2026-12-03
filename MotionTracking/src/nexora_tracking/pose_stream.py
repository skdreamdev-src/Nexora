"""Pose Stream v1: the player's arms and head, continuously, to the game (loopback UDP).

A second, independent channel next to the Tracking Event Protocol (which carries discrete moves):
port = event port + 1, one compact JSON datagram per processed camera picture, and at least
``STATUS_HZ`` status datagrams per second when there is no picture, so the game can always tell
the player what is wrong. Losing datagrams is harmless: each one is complete.

    v    1                      k    "pose"
    sid  tracker session id     seq  increasing integer
    t    sender ms              lat  ms from the picture's capture to sending
    st   starting | no_camera | no_person | partial | ok
    hint NO_CAMERA | CAMERA_BLACK | TOO_DARK | NO_PERSON | SHOW_HANDS | STEP_BACK | COME_CLOSER | ""
    cam  camera number (-1: none)       fps  pictures processed per second
    al, ar   [ux,uy,uz, fx,fy,fz, conf]  left / right arm: unit vectors shoulder->elbow, elbow->wrist
             in player axes (x = the player's right, y = up, z = towards the camera); absent = unseen
    hd   [x,y,z]   head/shoulders relative to the resting place, shoulder widths (right, up, closer)
    fig  9 x [x,y,visibility]  mirrored stick figure, 0..1: nose, shoulders, elbows, wrists, hips (L,R)
"""

from __future__ import annotations

import json
import logging

from .clock import Clock
from .live import ArmPose, LivePose
from .transport import DatagramSink

log = logging.getLogger(__name__)

STATUS_HZ = 5.0


def _arm(a: ArmPose) -> list[float]:
    return [round(float(v), 3) for v in (*a.upper, *a.fore, a.conf)]


def encode(pose: LivePose, *, session_id: str, seq: int, now_ms: int, camera: int, fps: float) -> bytes:
    d: dict[str, object] = {
        "v": 1,
        "k": "pose",
        "sid": session_id,
        "seq": seq,
        "t": now_ms,
        "lat": max(0, min(5000, now_ms - pose.t_ms)),
        "st": pose.state.value,
        "hint": pose.hint,
        "cam": camera,
        "fps": round(fps, 1),
        "hd": [round(v, 3) for v in pose.head],
    }
    if pose.left is not None:
        d["al"] = _arm(pose.left)
    if pose.right is not None:
        d["ar"] = _arm(pose.right)
    if pose.figure:
        d["fig"] = [round(v, 3) for p in pose.figure for v in p]
    return json.dumps(d, separators=(",", ":"), allow_nan=False).encode("ascii")


class PoseSender:
    def __init__(self, sink: DatagramSink, clock: Clock, session_id: str) -> None:
        self._sink = sink
        self._clock = clock
        self._sid = session_id
        self._seq = 0
        self._last_ms: int | None = None
        self.sent = 0

    def send(self, pose: LivePose, camera: int, fps: float) -> None:
        now = self._clock.now_ms()
        try:
            payload = encode(pose, session_id=self._sid, seq=self._seq, now_ms=now, camera=camera, fps=fps)
        except ValueError as exc:  # NaN: never send it, never stop the loop
            log.debug("pose not sent: %s", exc)
            return
        self._seq += 1
        self._last_ms = now
        if self._sink.send(payload):
            self.sent += 1

    def status_due(self) -> bool:
        return self._last_ms is None or self._clock.now_ms() - self._last_ms >= 1000.0 / STATUS_HZ

    def close(self) -> None:
        self._sink.close()
