"""Pure, deterministic, camera-free action recognition.

Input is a stream of :class:`~nexora_tracking.landmarks.NormalizedFrame`
(player-centric, shoulder-width units, see ``landmarks.py``); output is a list
of :class:`Detection` per frame. Time comes only from frame timestamps, so the
same input always yields the same output.

Detectors
---------
* :class:`PunchDetector` (one per hand) - forward punch toward a front-facing
  camera. Cues: wrist forward velocity (toward camera), elbow opening relative
  to the calibrated guard angle, and wrist displacement from the calibrated
  guard position, combined into a 0..1 confidence. Per-hand cooldown.
* :class:`GuardDetector` - both wrists inside the calibrated face zone for
  ``hold_ms``; geometric and temporal hysteresis on release.
* :class:`DodgeDetector` (experimental) - lateral shoulder-midpoint shift beyond
  a threshold relative to the calibrated (slowly adapting) neutral position.
* :class:`TrackingMonitor` - TRACKING_LOST / TRACKING_RESTORED from torso
  landmark visibility, with time hysteresis.

Left/right are the player's anatomical sides: MediaPipe's LEFT_* landmarks on
an unmirrored image are the player's left.
"""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass
from enum import StrEnum
from typing import Any

import numpy as np

from .calibration import Calibration, guard_zone_distance
from .config import Config, DodgeConfig, GuardConfig, PunchConfig, TrackingConfig
from .landmarks import LM, TORSO_LANDMARKS, FloatArray, NormalizedFrame, joint_angle_deg
from .protocol import EventType


@dataclass(frozen=True, slots=True)
class Detection:
    event: EventType
    confidence: float
    #: Capture timestamp (ms, monotonic) of the frame that triggered the event.
    timestamp_ms: int


def _clip01(x: float) -> float:
    return 0.0 if x < 0.0 else 1.0 if x > 1.0 else x


def _ramp(x: float, lo: float, hi: float) -> float:
    return _clip01((x - lo) / (hi - lo))


def _visibility_factor(vis: float) -> float:
    """1.0 for clearly visible landmarks (>= 0.8), scaling down linearly below."""
    return min(1.0, vis / 0.8)


# --------------------------------------------------------------------------- #
# Tracking monitor
# --------------------------------------------------------------------------- #


class TrackingMonitor:
    """Tracks whether the player is visible, with time hysteresis.

    Starts in the *tracked* state (no event at startup); TRACKING_LOST is sent
    once visibility stays below ``lost_visibility`` for ``lost_after_ms``, and
    TRACKING_RESTORED once it stays above ``restore_visibility`` for
    ``restore_after_ms``.
    """

    def __init__(self, cfg: TrackingConfig) -> None:
        self._cfg = cfg
        self.tracked = True
        self._low_since: int | None = None
        self._ok_since: int | None = None
        self.last_visibility = 0.0

    @staticmethod
    def torso_visibility(visibility: FloatArray | None) -> float:
        if visibility is None:
            return 0.0
        return float(np.mean(visibility[list(TORSO_LANDMARKS)]))

    def update(self, t_ms: int, visibility: FloatArray | None) -> EventType | None:
        v = self.torso_visibility(visibility)
        self.last_visibility = v
        cfg = self._cfg
        if self.tracked:
            if v < cfg.lost_visibility:
                if self._low_since is None:
                    self._low_since = t_ms
                if t_ms - self._low_since >= cfg.lost_after_ms:
                    self.tracked = False
                    self._ok_since = None
                    return EventType.TRACKING_LOST
            else:
                self._low_since = None
        else:
            if v >= cfg.restore_visibility:
                if self._ok_since is None:
                    self._ok_since = t_ms
                if t_ms - self._ok_since >= cfg.restore_after_ms:
                    self.tracked = True
                    self._low_since = None
                    return EventType.TRACKING_RESTORED
            else:
                self._ok_since = None
        return None


# --------------------------------------------------------------------------- #
# Punch
# --------------------------------------------------------------------------- #


class PunchPhase(StrEnum):
    IDLE = "idle"
    STROKE = "stroke"


@dataclass(frozen=True, slots=True)
class PunchCues:
    velocity: float  # forward wrist velocity, sw/s
    elbow_angle: float  # degrees
    displacement: float  # |wrist - guard|, sw
    forward: float  # wrist z - guard z, sw
    confidence: float


class PunchDetector:
    """Forward-punch detector for one hand."""

    def __init__(self, left: bool, cfg: PunchConfig, calib: Calibration, min_confidence: float, max_gap_ms: int) -> None:
        self.left = left
        self._cfg = cfg
        self._min_conf = min_confidence
        self._max_gap = max_gap_ms
        self._event = EventType.LEFT_PUNCH if left else EventType.RIGHT_PUNCH
        self._sh = LM.LEFT_SHOULDER if left else LM.RIGHT_SHOULDER
        self._el = LM.LEFT_ELBOW if left else LM.RIGHT_ELBOW
        self._wr = LM.LEFT_WRIST if left else LM.RIGHT_WRIST
        self._guard = calib.wrist_guard(left)
        self._guard_angle = calib.elbow_guard_angle(left)
        self._history: deque[tuple[int, float]] = deque()
        self._last_t: int | None = None
        self.last_emit_ms: int | None = None
        self.suppressed_by_cooldown = 0
        self.last_cues: PunchCues | None = None
        self._reset_stroke()

    def _reset_stroke(self) -> None:
        self.phase = PunchPhase.IDLE
        self._start_t = 0
        self._peak_v = 0.0
        self._peak_conf = 0.0
        self._max_fwd = -1e9
        self._emitted = False

    def reset(self) -> None:
        self._history.clear()
        self._last_t = None
        self._reset_stroke()

    def _velocity(self, t: int, z: float) -> float:
        window = self._cfg.velocity_window_ms
        while self._history and t - self._history[0][0] > window:
            self._history.popleft()
        ref = self._history[0] if self._history else None
        self._history.append((t, z))
        if ref is None or t <= ref[0]:
            return 0.0
        return (z - ref[1]) * 1000.0 / (t - ref[0])

    def _cooldown_ok(self, t: int) -> bool:
        return self.last_emit_ms is None or t - self.last_emit_ms >= self._cfg.cooldown_ms

    def _try_emit(self, t: int, conf: float) -> Detection | None:
        self._emitted = True  # one event per stroke, emitted or suppressed
        if not self._cooldown_ok(t):
            self.suppressed_by_cooldown += 1
            return None
        self.last_emit_ms = t
        return Detection(self._event, round(conf, 3), t)

    def update(self, f: NormalizedFrame) -> Detection | None:
        cfg = self._cfg
        t = f.timestamp_ms
        if self._last_t is not None and t - self._last_t > self._max_gap:
            self._history.clear()
            self._reset_stroke()
        self._last_t = t
        if f.vis(self._sh, self._el, self._wr) < cfg.min_visibility:
            self._history.clear()
            self._reset_stroke()
            self.last_cues = None
            return None

        w = f.p(self._wr)
        angle = joint_angle_deg(f.p(self._sh), f.p(self._el), w)
        v = self._velocity(t, float(w[2]))
        fwd = float(w[2] - self._guard[2])
        disp = float(np.linalg.norm(w - self._guard))
        s_ext = _ramp(angle - self._guard_angle, cfg.elbow_open_min_deg, cfg.elbow_open_full_deg)
        s_disp = _ramp(disp, cfg.displacement_min, cfg.displacement_full)

        if self.phase is PunchPhase.IDLE:
            if v >= cfg.start_velocity:
                self.phase = PunchPhase.STROKE
                self._start_t = t
            else:
                self.last_cues = PunchCues(v, angle, disp, fwd, 0.0)
                return None

        self._peak_v = max(self._peak_v, v)
        s_vel = _ramp(self._peak_v, cfg.min_velocity, cfg.full_velocity)
        conf = cfg.weight_velocity * s_vel + cfg.weight_elbow * s_ext + cfg.weight_displacement * s_disp
        conf *= _visibility_factor(f.vis(self._sh, self._el, self._wr))
        self._peak_conf = max(self._peak_conf, conf)
        self._max_fwd = max(self._max_fwd, fwd)
        self.last_cues = PunchCues(v, angle, disp, fwd, conf)
        duration = t - self._start_t
        early = max(cfg.early_trigger_confidence, self._min_conf)

        result: Detection | None = None
        if (
            not self._emitted
            and duration >= cfg.min_stroke_ms
            and fwd >= cfg.min_forward_displacement
            and conf >= early
        ):
            result = self._try_emit(t, conf)

        if v < cfg.end_velocity or duration > cfg.max_stroke_ms:
            if (
                result is None
                and not self._emitted
                and duration >= cfg.min_stroke_ms
                and self._max_fwd >= cfg.min_forward_displacement
                and self._peak_conf >= self._min_conf
            ):
                result = self._try_emit(t, self._peak_conf)
            self._reset_stroke()
        return result


# --------------------------------------------------------------------------- #
# Guard
# --------------------------------------------------------------------------- #


class GuardDetector:
    def __init__(self, cfg: GuardConfig, calib: Calibration, min_confidence: float, max_gap_ms: int) -> None:
        self._cfg = cfg
        self._calib = calib
        self._min_conf = min_confidence
        self._max_gap = max_gap_ms
        self._guard_l = calib.wrist_guard(True)
        self._guard_r = calib.wrist_guard(False)
        self.active = False
        self._in_since: int | None = None
        self._out_since: int | None = None
        self._last_t: int | None = None
        self.last_zone_distance = float("inf")

    def reset(self) -> None:
        self._in_since = None
        self._out_since = None
        self._last_t = None

    def force_off(self, t_ms: int) -> Detection | None:
        """Release guard (e.g. on tracking loss) so sender and receiver stay in sync."""
        self.reset()
        if not self.active:
            return None
        self.active = False
        return Detection(EventType.GUARD_OFF, 1.0, t_ms)

    def update(self, f: NormalizedFrame) -> Detection | None:
        cfg = self._cfg
        t = f.timestamp_ms
        if self._last_t is not None and t - self._last_t > self._max_gap:
            self._in_since = None
        self._last_t = t
        lw, rw = f.p(LM.LEFT_WRIST), f.p(LM.RIGHT_WRIST)
        vis = f.vis(LM.LEFT_WRIST, LM.RIGHT_WRIST)
        dist = max(guard_zone_distance(lw, self._calib, cfg), guard_zone_distance(rw, self._calib, cfg))
        fwd = max(float(lw[2] - self._guard_l[2]), float(rw[2] - self._guard_r[2]))
        self.last_zone_distance = dist
        vis_ok = vis >= cfg.min_visibility

        if not self.active:
            inside = vis_ok and dist <= 1.0 and fwd <= cfg.max_forward
            if not inside:
                self._in_since = None
                return None
            if self._in_since is None:
                self._in_since = t
            if t - self._in_since < cfg.hold_ms:
                return None
            conf = _clip01(1.0 - 0.4 * dist) * _visibility_factor(vis)
            if conf < self._min_conf:
                return None
            self.active = True
            self._out_since = None
            return Detection(EventType.GUARD_ON, round(conf, 3), t)

        outside = (not vis_ok) or dist > cfg.exit_scale or fwd > cfg.max_forward
        if not outside:
            self._out_since = None
            return None
        if self._out_since is None:
            self._out_since = t
        if t - self._out_since < cfg.release_ms:
            return None
        self.active = False
        self._in_since = None
        return Detection(EventType.GUARD_OFF, 1.0, t)


# --------------------------------------------------------------------------- #
# Dodge (experimental)
# --------------------------------------------------------------------------- #


class DodgeDetector:
    def __init__(self, cfg: DodgeConfig, min_confidence: float) -> None:
        self._cfg = cfg
        self._min_conf = min_confidence
        self.baseline_x = 0.0
        self.armed = True
        self.last_emit_ms: int | None = None
        self.suppressed_by_cooldown = 0
        self._last_t: int | None = None
        self.last_shift = 0.0

    def reset(self) -> None:
        self._last_t = None

    def update(self, f: NormalizedFrame) -> Detection | None:
        cfg = self._cfg
        t = f.timestamp_ms
        dt = 0 if self._last_t is None else max(0, t - self._last_t)
        self._last_t = t
        vis = f.vis(LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER)
        if vis < cfg.min_visibility:
            return None
        x = float(f.torso_offset[0])
        dx = x - self.baseline_x
        self.last_shift = dx

        if not self.armed:
            if abs(dx) <= cfg.rearm_threshold:
                self.armed = True
            return None

        if abs(dx) >= cfg.threshold:
            self.armed = False  # consume this excursion whether or not it is sent
            if self.last_emit_ms is not None and t - self.last_emit_ms < cfg.cooldown_ms:
                self.suppressed_by_cooldown += 1
                return None
            conf = _clip01(abs(dx) / cfg.full_shift) * _visibility_factor(vis)
            if conf < self._min_conf:
                self.armed = True  # not sent: allow a clearer excursion to fire
                return None
            self.last_emit_ms = t
            ev = EventType.DODGE_RIGHT if dx > 0 else EventType.DODGE_LEFT
            return Detection(ev, round(conf, 3), t)

        if abs(dx) < cfg.rearm_threshold and cfg.baseline_tau_ms > 0 and dt > 0:
            # Slowly follow the player's resting position so drift does not
            # accumulate into false dodges.
            self.baseline_x += (x - self.baseline_x) * min(1.0, dt / cfg.baseline_tau_ms)
        return None


# --------------------------------------------------------------------------- #
# Composite
# --------------------------------------------------------------------------- #


class ActionClassifier:
    """All action detectors for one calibrated player."""

    def __init__(self, config: Config, calib: Calibration) -> None:
        if not calib.success:
            raise ValueError("ActionClassifier requires a successful calibration")
        mc = config.events.min_confidence
        gap = config.tracking.max_gap_ms
        self.left_punch = PunchDetector(True, config.punch, calib, mc, gap)
        self.right_punch = PunchDetector(False, config.punch, calib, mc, gap)
        self.guard = GuardDetector(config.guard, calib, mc, gap)
        self.dodge = DodgeDetector(config.dodge, mc) if config.dodge.enabled else None

    def update(self, frame: NormalizedFrame) -> list[Detection]:
        out: list[Detection] = []
        for det in (self.left_punch, self.right_punch, self.guard):
            d = det.update(frame)
            if d is not None:
                out.append(d)
        if self.dodge is not None:
            d = self.dodge.update(frame)
            if d is not None:
                out.append(d)
        return out

    def reset(self, t_ms: int) -> list[Detection]:
        """Clear transient state (tracking lost); returns GUARD_OFF if guard was on."""
        self.left_punch.reset()
        self.right_punch.reset()
        if self.dodge is not None:
            self.dodge.reset()
        d = self.guard.force_off(t_ms)
        return [] if d is None else [d]

    def debug_state(self) -> dict[str, Any]:
        lc, rc = self.left_punch.last_cues, self.right_punch.last_cues
        return {
            "left_punch_conf": 0.0 if lc is None else lc.confidence,
            "right_punch_conf": 0.0 if rc is None else rc.confidence,
            "guard": self.guard.active,
            "guard_zone": self.guard.last_zone_distance,
            "dodge_shift": 0.0 if self.dodge is None else self.dodge.last_shift,
        }
