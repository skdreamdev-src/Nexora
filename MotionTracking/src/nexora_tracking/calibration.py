"""Neutral-stance calibration and landmark normalisation.

The player stands facing the camera in a relaxed boxing *ready* stance (fists
up around chest/chin height, elbows bent) and holds still for ~2 s. From those
frames we derive:

* shoulder width  -> the normalisation unit for every distance threshold,
* shoulder midpoint -> neutral torso position (dodge reference),
* face position, wrist guard ("ready") positions and elbow guard angles
  -> punch and guard-zone references,

and run sanity checks (lighting, visibility, distance, stillness, arm pose).
The result is a JSON-serialisable :class:`Calibration` with a success flag and a
machine-readable ``failure_reason`` plus a human-readable ``message``.
"""

from __future__ import annotations

import json
import math
from dataclasses import asdict, dataclass, field
from enum import StrEnum
from pathlib import Path
from typing import Any

import numpy as np

from .config import CalibrationConfig, GuardConfig
from .landmarks import (
    CALIBRATION_LANDMARKS,
    LM,
    FloatArray,
    NormalizedFrame,
    RawFrame,
    image_to_player_axes,
    joint_angle_deg,
    shoulder_midpoint,
    to_aspect_units,
)

Vec3 = tuple[float, float, float]


class CalibrationFailure(StrEnum):
    NOT_ENOUGH_FRAMES = "NOT_ENOUGH_FRAMES"
    TOO_DARK = "TOO_DARK"
    TOO_BRIGHT = "TOO_BRIGHT"
    LOW_VISIBILITY = "LOW_VISIBILITY"
    TOO_FAR = "TOO_FAR"
    TOO_CLOSE = "TOO_CLOSE"
    TOO_MUCH_MOTION = "TOO_MUCH_MOTION"
    HANDS_NOT_IN_GUARD = "HANDS_NOT_IN_GUARD"


@dataclass(frozen=True, slots=True)
class Calibration:
    success: bool
    failure_reason: str | None
    message: str
    warnings: tuple[str, ...] = ()
    timestamp_ms: int = 0
    frames_total: int = 0
    frames_valid: int = 0
    image_size: tuple[int, int] = (0, 0)
    #: Shoulder width in isotropic image-height units (the normalisation unit).
    shoulder_width: float = 0.0
    #: Shoulder width as a fraction of image width (distance-to-camera check).
    shoulder_width_frac: float = 0.0
    #: Neutral shoulder midpoint in image-height units, image axes.
    shoulder_mid: Vec3 = (0.0, 0.0, 0.0)
    #: The following are normalised player-centric coordinates (see landmarks.py).
    face: Vec3 = (0.0, 0.0, 0.0)
    left_wrist_guard: Vec3 = (0.0, 0.0, 0.0)
    right_wrist_guard: Vec3 = (0.0, 0.0, 0.0)
    left_elbow_angle_deg: float = 0.0
    right_elbow_angle_deg: float = 0.0
    mean_visibility: float = 0.0
    mean_brightness: float | None = None
    metrics: dict[str, float] = field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        d = asdict(self)
        d["warnings"] = list(self.warnings)
        d["image_size"] = list(self.image_size)
        for k in ("shoulder_mid", "face", "left_wrist_guard", "right_wrist_guard"):
            d[k] = list(d[k])
        return d

    @classmethod
    def from_dict(cls, d: dict[str, Any]) -> Calibration:
        def v3(key: str) -> Vec3:
            x, y, z = d[key]
            return (float(x), float(y), float(z))

        w, h = d["image_size"]
        return cls(
            success=bool(d["success"]),
            failure_reason=d.get("failure_reason"),
            message=str(d.get("message", "")),
            warnings=tuple(d.get("warnings", ())),
            timestamp_ms=int(d.get("timestamp_ms", 0)),
            frames_total=int(d.get("frames_total", 0)),
            frames_valid=int(d.get("frames_valid", 0)),
            image_size=(int(w), int(h)),
            shoulder_width=float(d["shoulder_width"]),
            shoulder_width_frac=float(d["shoulder_width_frac"]),
            shoulder_mid=v3("shoulder_mid"),
            face=v3("face"),
            left_wrist_guard=v3("left_wrist_guard"),
            right_wrist_guard=v3("right_wrist_guard"),
            left_elbow_angle_deg=float(d["left_elbow_angle_deg"]),
            right_elbow_angle_deg=float(d["right_elbow_angle_deg"]),
            mean_visibility=float(d.get("mean_visibility", 0.0)),
            mean_brightness=None if d.get("mean_brightness") is None else float(d["mean_brightness"]),
            metrics={str(k): float(v) for k, v in d.get("metrics", {}).items()},
        )

    def to_json(self) -> str:
        return json.dumps(self.to_dict(), indent=2, allow_nan=False)

    @classmethod
    def from_json(cls, text: str) -> Calibration:
        return cls.from_dict(json.loads(text))

    def save(self, path: str | Path) -> None:
        Path(path).write_text(self.to_json(), encoding="utf-8")

    @classmethod
    def load(cls, path: str | Path) -> Calibration:
        return cls.from_json(Path(path).read_text(encoding="utf-8"))

    def wrist_guard(self, left: bool) -> FloatArray:
        return np.array(self.left_wrist_guard if left else self.right_wrist_guard)

    def elbow_guard_angle(self, left: bool) -> float:
        return self.left_elbow_angle_deg if left else self.right_elbow_angle_deg


# --------------------------------------------------------------------------- #
# Normalisation
# --------------------------------------------------------------------------- #


def normalize_points(
    points_ac: FloatArray, shoulder_width: float, neutral_mid: FloatArray
) -> tuple[FloatArray, FloatArray]:
    """Image-height-unit points -> (player-centric normalised points, torso offset)."""
    origin = shoulder_midpoint(points_ac)
    rel = image_to_player_axes(points_ac - origin) / shoulder_width
    torso = image_to_player_axes(origin - neutral_mid) / shoulder_width
    return rel, torso


def normalize_frame(raw: RawFrame, calib: Calibration) -> NormalizedFrame | None:
    """Normalise a raw frame with a successful calibration (``None`` if no pose)."""
    if raw.landmarks is None:
        return None
    if not calib.success or calib.shoulder_width <= 0:
        raise ValueError("cannot normalise without a successful calibration")
    pts = to_aspect_units(raw.landmarks, raw.image_size)
    rel, torso = normalize_points(pts, calib.shoulder_width, np.array(calib.shoulder_mid))
    return NormalizedFrame(raw.timestamp_ms, rel, raw.visibility, torso)


def guard_zone_distance(wrist: FloatArray, calib: Calibration, cfg: GuardConfig) -> float:
    """Normalised elliptical distance of a wrist from the calibrated guard zone centre.

    The zone is an ellipse in the frontal (x, y) plane centred on the calibrated
    face position shifted by ``zone_center_offset_y``. ``<= 1`` means inside.
    """
    cx = calib.face[0]
    cy = calib.face[1] + cfg.zone_center_offset_y
    dx = (float(wrist[0]) - cx) / cfg.zone_radius_x
    dy = (float(wrist[1]) - cy) / cfg.zone_radius_y
    return math.hypot(dx, dy)


# --------------------------------------------------------------------------- #
# Calibrator
# --------------------------------------------------------------------------- #

_MESSAGES = {
    CalibrationFailure.NOT_ENOUGH_FRAMES: "Not enough camera frames ({frames} < {min_frames}); check the camera frame rate.",
    CalibrationFailure.TOO_DARK: "Too dark (mean brightness {brightness:.0f} < {min_b:.0f}); add light in front of you.",
    CalibrationFailure.TOO_BRIGHT: "Image over-exposed (mean brightness {brightness:.0f} > {max_b:.0f}); avoid backlight/direct light into the camera.",
    CalibrationFailure.LOW_VISIBILITY: "Face, shoulders, elbows and wrists must stay visible ({valid_pct:.0f}% of frames usable, need {need_pct:.0f}%).",
    CalibrationFailure.TOO_FAR: "Too far from the camera (shoulders span {frac:.0%} of the image width, need >= {min_frac:.0%}); step closer.",
    CalibrationFailure.TOO_CLOSE: "Too close to the camera (shoulders span {frac:.0%} of the image width, max {max_frac:.0%}); step back.",
    CalibrationFailure.TOO_MUCH_MOTION: "Hold still in your ready stance during calibration (torso motion {torso:.2f} sw, wrist motion {wrist:.2f} sw).",
    CalibrationFailure.HANDS_NOT_IN_GUARD: "Raise your fists to a ready stance (elbows bent, fists at chest/chin height) during calibration.",
}


@dataclass(slots=True)
class _CalFrame:
    t: int
    pts: FloatArray | None
    vis: FloatArray
    brightness: float | None


class Calibrator:
    """Collects frames for ``duration_ms`` and produces a :class:`Calibration`."""

    def __init__(self, cfg: CalibrationConfig, guard_cfg: GuardConfig) -> None:
        self._cfg = cfg
        self._guard_cfg = guard_cfg
        self._frames: list[_CalFrame] = []
        self._start_ms: int | None = None
        self._image_size: tuple[int, int] = (0, 0)

    def reset(self) -> None:
        self._frames = []
        self._start_ms = None

    @property
    def collecting(self) -> bool:
        return self._start_ms is not None

    def progress(self, now_ms: int) -> float:
        if self._start_ms is None:
            return 0.0
        return min(1.0, max(0.0, (now_ms - self._start_ms) / self._cfg.duration_ms))

    def add(self, raw: RawFrame) -> Calibration | None:
        """Add one frame; returns the result once the window is complete."""
        if self._start_ms is None:
            self._start_ms = raw.timestamp_ms
        self._image_size = raw.image_size
        pts = None if raw.landmarks is None else to_aspect_units(raw.landmarks, raw.image_size)
        self._frames.append(_CalFrame(raw.timestamp_ms, pts, raw.visibility, raw.brightness))
        if raw.timestamp_ms - self._start_ms < self._cfg.duration_ms:
            return None
        result = self._evaluate(raw.timestamp_ms)
        self.reset()
        return result

    # -- evaluation --------------------------------------------------------- #

    def _fail(self, reason: CalibrationFailure, now: int, total: int, valid: int, **fmt: Any) -> Calibration:
        return Calibration(
            success=False,
            failure_reason=reason.value,
            message=_MESSAGES[reason].format(**fmt),
            timestamp_ms=now,
            frames_total=total,
            frames_valid=valid,
            image_size=self._image_size,
            mean_brightness=fmt.get("brightness"),
        )

    def _evaluate(self, now: int) -> Calibration:
        cfg = self._cfg
        frames = self._frames
        total = len(frames)
        if total < cfg.min_frames:
            return self._fail(CalibrationFailure.NOT_ENOUGH_FRAMES, now, total, 0, frames=total, min_frames=cfg.min_frames)

        bright = [f.brightness for f in frames if f.brightness is not None]
        mean_b = float(np.mean(bright)) if bright else None
        if mean_b is not None and mean_b < cfg.min_brightness:
            return self._fail(CalibrationFailure.TOO_DARK, now, total, 0, brightness=mean_b, min_b=cfg.min_brightness)
        if mean_b is not None and mean_b > cfg.max_brightness:
            return self._fail(CalibrationFailure.TOO_BRIGHT, now, total, 0, brightness=mean_b, max_b=cfg.max_brightness)

        idx = list(CALIBRATION_LANDMARKS)
        valid = [f for f in frames if f.pts is not None and float(np.min(f.vis[idx])) >= cfg.min_visibility]
        n_valid = len(valid)
        if n_valid / total < cfg.min_valid_ratio or n_valid < cfg.min_frames // 2 or n_valid == 0:
            return self._fail(
                CalibrationFailure.LOW_VISIBILITY,
                now,
                total,
                n_valid,
                brightness=mean_b,
                valid_pct=100.0 * n_valid / total,
                need_pct=100.0 * cfg.min_valid_ratio,
            )

        pts = np.stack([f.pts for f in valid])  # type: ignore[misc]  # (n, 33, 3)
        vis = np.stack([f.vis for f in valid])
        sw_each = np.linalg.norm(pts[:, LM.LEFT_SHOULDER] - pts[:, LM.RIGHT_SHOULDER], axis=-1)
        sw = float(np.median(sw_each))
        w, h = self._image_size
        sw_frac = sw * h / w
        if sw_frac < cfg.min_shoulder_width_frac:
            return self._fail(CalibrationFailure.TOO_FAR, now, total, n_valid, brightness=mean_b, frac=sw_frac, min_frac=cfg.min_shoulder_width_frac)
        if sw_frac > cfg.max_shoulder_width_frac:
            return self._fail(CalibrationFailure.TOO_CLOSE, now, total, n_valid, brightness=mean_b, frac=sw_frac, max_frac=cfg.max_shoulder_width_frac)

        mids = 0.5 * (pts[:, LM.LEFT_SHOULDER] + pts[:, LM.RIGHT_SHOULDER])  # (n, 3)
        rel = image_to_player_axes(pts - mids[:, None, :]) / sw  # (n, 33, 3)
        torso_motion = float(np.max(np.std(mids[:, :2], axis=0)) / sw)
        wrist_motion = float(
            max(
                np.max(np.std(rel[:, LM.LEFT_WRIST, :2], axis=0)),
                np.max(np.std(rel[:, LM.RIGHT_WRIST, :2], axis=0)),
            )
        )
        if torso_motion > cfg.max_torso_motion or wrist_motion > cfg.max_wrist_motion:
            return self._fail(CalibrationFailure.TOO_MUCH_MOTION, now, total, n_valid, brightness=mean_b, torso=torso_motion, wrist=wrist_motion)

        mean_rel = rel.mean(axis=0)
        face = mean_rel[LM.NOSE]
        lw = mean_rel[LM.LEFT_WRIST]
        rw = mean_rel[LM.RIGHT_WRIST]
        l_angles = [joint_angle_deg(p[LM.LEFT_SHOULDER], p[LM.LEFT_ELBOW], p[LM.LEFT_WRIST]) for p in rel]
        r_angles = [joint_angle_deg(p[LM.RIGHT_SHOULDER], p[LM.RIGHT_ELBOW], p[LM.RIGHT_WRIST]) for p in rel]
        l_angle = float(np.mean(l_angles))
        r_angle = float(np.mean(r_angles))
        if (
            lw[1] < cfg.min_wrist_height
            or rw[1] < cfg.min_wrist_height
            or l_angle > cfg.max_guard_elbow_angle_deg
            or r_angle > cfg.max_guard_elbow_angle_deg
        ):
            return self._fail(CalibrationFailure.HANDS_NOT_IN_GUARD, now, total, n_valid, brightness=mean_b)

        mean_vis = float(np.mean(vis[:, idx]))
        mid = mids.mean(axis=0)
        calib = Calibration(
            success=True,
            failure_reason=None,
            message="Calibration successful.",
            timestamp_ms=now,
            frames_total=total,
            frames_valid=n_valid,
            image_size=self._image_size,
            shoulder_width=sw,
            shoulder_width_frac=sw_frac,
            shoulder_mid=_v3(mid),
            face=_v3(face),
            left_wrist_guard=_v3(lw),
            right_wrist_guard=_v3(rw),
            left_elbow_angle_deg=l_angle,
            right_elbow_angle_deg=r_angle,
            mean_visibility=mean_vis,
            mean_brightness=mean_b,
            metrics={"torso_motion": torso_motion, "wrist_motion": wrist_motion},
        )
        warnings: list[str] = []
        if mean_vis < 0.8:
            warnings.append(f"Landmark visibility is marginal ({mean_vis:.2f}); improve lighting or framing.")
        if mean_b is None:
            warnings.append("No brightness information; lighting check skipped.")
        if max(guard_zone_distance(lw, calib, self._guard_cfg), guard_zone_distance(rw, calib, self._guard_cfg)) <= 1.0:
            warnings.append("Ready-stance fists are already inside the guard zone; GUARD_ON will be reported at rest.")
        if warnings:
            calib = Calibration(**{**_fields(calib), "warnings": tuple(warnings)})
        return calib


def _v3(a: FloatArray) -> Vec3:
    return (float(a[0]), float(a[1]), float(a[2]))


def _fields(c: Calibration) -> dict[str, Any]:
    return {name: getattr(c, name) for name in Calibration.__dataclass_fields__}
