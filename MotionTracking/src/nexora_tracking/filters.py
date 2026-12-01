"""Landmark smoothing: vectorised One Euro filter plus a simple outlier gate.

One Euro filter: Casiez, Roussel & Vogel, "1€ Filter: A Simple Speed-based
Low-pass Filter for Noisy Input in Interactive Systems", CHI 2012.
Low speed -> low cutoff (removes jitter); high speed -> higher cutoff (low lag),
which suits punches: quiet guard stance, then a very fast extension.

Filtering is applied to *normalised* frames, so parameters are in shoulder
widths (sw) and sw/s and do not depend on camera resolution or distance.
"""

from __future__ import annotations

import math

import numpy as np

from .config import SmoothingConfig
from .landmarks import FloatArray, NormalizedFrame


def _alpha(cutoff_hz: FloatArray | float, dt_s: float) -> FloatArray | float:
    tau = 1.0 / (2.0 * math.pi * np.asarray(cutoff_hz))
    return 1.0 / (1.0 + tau / dt_s)


class OneEuroFilter:
    """One Euro filter over an array of any shape.

    If ``speed_axis`` is given (e.g. ``-1`` for ``(N, 3)`` points) the adaptive
    cutoff uses the vector speed along that axis, so x/y/z of one landmark share
    one cutoff; otherwise each element adapts independently.
    """

    def __init__(
        self,
        min_cutoff_hz: float = 1.5,
        beta: float = 0.6,
        d_cutoff_hz: float = 4.0,
        speed_axis: int | None = None,
    ) -> None:
        if min_cutoff_hz <= 0 or d_cutoff_hz <= 0 or beta < 0:
            raise ValueError("invalid One Euro parameters")
        self.min_cutoff = min_cutoff_hz
        self.beta = beta
        self.d_cutoff = d_cutoff_hz
        self.speed_axis = speed_axis
        self._x: FloatArray | None = None
        self._dx: FloatArray | None = None
        self._t_ms: int | None = None

    @property
    def value(self) -> FloatArray | None:
        return None if self._x is None else self._x.copy()

    @property
    def last_timestamp_ms(self) -> int | None:
        return self._t_ms

    def reset(self) -> None:
        self._x = None
        self._dx = None
        self._t_ms = None

    def __call__(self, x: FloatArray, t_ms: int) -> FloatArray:
        x = np.asarray(x, dtype=np.float64)
        if self._x is None or self._t_ms is None or self._dx is None:
            self._x = x.copy()
            self._dx = np.zeros_like(x)
            self._t_ms = t_ms
            return x.copy()
        dt = (t_ms - self._t_ms) / 1000.0
        if dt <= 0:
            # Duplicate or out-of-order timestamp: keep the previous estimate.
            return self._x.copy()
        dx = (x - self._x) / dt
        a_d = _alpha(self.d_cutoff, dt)
        dx_hat = a_d * dx + (1.0 - a_d) * self._dx
        if self.speed_axis is None:
            speed = np.abs(dx_hat)
        else:
            speed = np.linalg.norm(dx_hat, axis=self.speed_axis, keepdims=True)
        cutoff = self.min_cutoff + self.beta * speed
        a = _alpha(cutoff, dt)
        x_hat = a * x + (1.0 - a) * self._x
        self._x = x_hat
        self._dx = dx_hat
        self._t_ms = t_ms
        return x_hat.copy()


class OutlierGate:
    """Reject physically implausible single-frame jumps of individual landmarks.

    A landmark whose implied speed exceeds ``max_speed`` (sw/s) is replaced by
    its previous accepted value, for at most ``max_frames`` consecutive frames;
    after that the new position is accepted (it was a real relocation, e.g.
    the pose estimator re-acquiring the player).
    """

    def __init__(self, max_speed: float, max_frames: int = 2) -> None:
        self.max_speed = max_speed
        self.max_frames = max_frames
        self._prev: FloatArray | None = None
        self._t_ms: int | None = None
        self._held: np.ndarray | None = None

    def reset(self) -> None:
        self._prev = None
        self._t_ms = None
        self._held = None

    def __call__(self, points: FloatArray, t_ms: int) -> FloatArray:
        pts = np.asarray(points, dtype=np.float64)
        if self._prev is None or self._t_ms is None or self._held is None or self.max_speed <= 0:
            self._prev = pts.copy()
            self._t_ms = t_ms
            self._held = np.zeros(pts.shape[0], dtype=np.int64)
            return pts.copy()
        dt = (t_ms - self._t_ms) / 1000.0
        if dt <= 0:
            return self._prev.copy()
        speed = np.linalg.norm(pts - self._prev, axis=-1) / dt
        jump = (speed > self.max_speed) & (self._held < self.max_frames)
        out = pts.copy()
        out[jump] = self._prev[jump]
        self._held = np.where(jump, self._held + 1, 0)
        self._prev = out.copy()
        self._t_ms = t_ms
        return out


class LandmarkSmoother:
    """Outlier gate + One Euro filter for :class:`NormalizedFrame` streams."""

    def __init__(self, cfg: SmoothingConfig) -> None:
        self._gate = OutlierGate(cfg.max_speed, cfg.max_outlier_frames)
        self._points = OneEuroFilter(cfg.min_cutoff_hz, cfg.beta, cfg.d_cutoff_hz, speed_axis=-1)
        self._torso = OneEuroFilter(cfg.min_cutoff_hz, cfg.beta, cfg.d_cutoff_hz, speed_axis=-1)

    def reset(self) -> None:
        self._gate.reset()
        self._points.reset()
        self._torso.reset()

    def __call__(self, frame: NormalizedFrame) -> NormalizedFrame:
        t = frame.timestamp_ms
        gated = self._gate(frame.points, t)
        pts = self._points(gated, t)
        torso = self._torso(frame.torso_offset.reshape(1, 3), t).reshape(3)
        return NormalizedFrame(t, pts, frame.visibility.copy(), torso)
