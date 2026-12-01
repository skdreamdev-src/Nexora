"""Landmark indices, frame types and coordinate conventions.

Raw input (:class:`RawFrame`) uses the MediaPipe Pose *image* landmark layout:
33 landmarks, ``x``/``y`` normalised to image width/height (x to the right,
y down, origin top-left), ``z`` depth relative to the hip midpoint on roughly
the same scale as ``x`` (smaller = closer to the camera), plus visibility.

MediaPipe names landmarks by the **person's anatomical side** (``LEFT_WRIST`` is
the player's left wrist). For an *unmirrored* webcam image the player's left
side therefore appears on the image's right. We always process unmirrored
frames; only the preview image is mirrored for display.

Normalised frames (:class:`NormalizedFrame`) are player-centric:

* origin = current shoulder midpoint,
* unit   = calibrated shoulder width,
* ``+x`` = player's right, ``+y`` = up, ``+z`` = toward the camera (forward).
"""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
from typing import Final

import numpy as np
from numpy.typing import NDArray

NUM_LANDMARKS: Final = 33

FloatArray = NDArray[np.float64]


class LM(IntEnum):
    """MediaPipe Pose landmark indices (same numbering as ``PoseLandmark``)."""

    NOSE = 0
    LEFT_EYE_INNER = 1
    LEFT_EYE = 2
    LEFT_EYE_OUTER = 3
    RIGHT_EYE_INNER = 4
    RIGHT_EYE = 5
    RIGHT_EYE_OUTER = 6
    LEFT_EAR = 7
    RIGHT_EAR = 8
    MOUTH_LEFT = 9
    MOUTH_RIGHT = 10
    LEFT_SHOULDER = 11
    RIGHT_SHOULDER = 12
    LEFT_ELBOW = 13
    RIGHT_ELBOW = 14
    LEFT_WRIST = 15
    RIGHT_WRIST = 16
    LEFT_PINKY = 17
    RIGHT_PINKY = 18
    LEFT_INDEX = 19
    RIGHT_INDEX = 20
    LEFT_THUMB = 21
    RIGHT_THUMB = 22
    LEFT_HIP = 23
    RIGHT_HIP = 24
    LEFT_KNEE = 25
    RIGHT_KNEE = 26
    LEFT_ANKLE = 27
    RIGHT_ANKLE = 28
    LEFT_HEEL = 29
    RIGHT_HEEL = 30
    LEFT_FOOT_INDEX = 31
    RIGHT_FOOT_INDEX = 32


#: Landmarks that define "the player is visible" (tracking lost/restored).
TORSO_LANDMARKS: Final = (LM.NOSE, LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER)
#: Landmarks that must be visible for calibration.
CALIBRATION_LANDMARKS: Final = (
    LM.NOSE,
    LM.LEFT_SHOULDER,
    LM.RIGHT_SHOULDER,
    LM.LEFT_ELBOW,
    LM.RIGHT_ELBOW,
    LM.LEFT_WRIST,
    LM.RIGHT_WRIST,
)

#: Skeleton edges used by the preview overlay.
SKELETON_EDGES: Final = (
    (LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER),
    (LM.LEFT_SHOULDER, LM.LEFT_ELBOW),
    (LM.LEFT_ELBOW, LM.LEFT_WRIST),
    (LM.RIGHT_SHOULDER, LM.RIGHT_ELBOW),
    (LM.RIGHT_ELBOW, LM.RIGHT_WRIST),
    (LM.LEFT_SHOULDER, LM.LEFT_HIP),
    (LM.RIGHT_SHOULDER, LM.RIGHT_HIP),
    (LM.LEFT_HIP, LM.RIGHT_HIP),
    (LM.NOSE, LM.LEFT_EYE),
    (LM.NOSE, LM.RIGHT_EYE),
)


@dataclass(frozen=True, slots=True)
class RawFrame:
    """One pose-estimator output in MediaPipe image-landmark convention.

    ``landmarks`` is ``(33, 4)``: x, y, z, visibility — or ``None`` when no
    person was detected. ``brightness`` is the mean grey level (0-255) of the
    camera image, used by calibration's lighting check (``None`` if unknown).
    """

    timestamp_ms: int
    landmarks: FloatArray | None
    image_size: tuple[int, int]  # (width, height)
    brightness: float | None = None

    def __post_init__(self) -> None:
        if self.landmarks is not None and self.landmarks.shape != (NUM_LANDMARKS, 4):
            raise ValueError(f"landmarks must be (33, 4), got {self.landmarks.shape}")
        w, h = self.image_size
        if w <= 0 or h <= 0:
            raise ValueError("image_size must be positive")

    @property
    def visibility(self) -> FloatArray:
        if self.landmarks is None:
            return np.zeros(NUM_LANDMARKS)
        return np.clip(self.landmarks[:, 3], 0.0, 1.0)


@dataclass(frozen=True, slots=True)
class NormalizedFrame:
    """Player-centric landmarks (see module docstring for axes and units)."""

    timestamp_ms: int
    points: FloatArray  # (33, 3)
    visibility: FloatArray  # (33,)
    torso_offset: FloatArray  # (3,) shoulder midpoint relative to calibrated neutral

    def p(self, idx: int) -> FloatArray:
        return self.points[idx]

    def vis(self, *idx: int) -> float:
        return float(np.min(self.visibility[list(idx)]))


def to_aspect_units(landmarks: FloatArray, image_size: tuple[int, int]) -> FloatArray:
    """MediaPipe (x, y, z) -> isotropic units of *image height* (x*W/H, y, z*W/H).

    MediaPipe normalises x by width and y by height, so raw coordinates are
    anisotropic. Multiplying x and z (which shares x's scale) by the aspect
    ratio makes distances meaningful in every direction.
    """
    w, h = image_size
    a = w / h
    out = np.asarray(landmarks[:, :3], dtype=np.float64).copy()
    out[:, 0] *= a
    out[:, 2] *= a
    return out


def image_to_player_axes(v: FloatArray) -> FloatArray:
    """Flip image axes (x right, y down, z away) to player axes (x player-right, y up, z forward).

    In an unmirrored image the player's right is image-left (-x), up is -y and
    "toward the camera" is -z, so every axis flips sign.
    """
    return -np.asarray(v, dtype=np.float64)


def shoulder_midpoint(points: FloatArray) -> FloatArray:
    return 0.5 * (points[LM.LEFT_SHOULDER] + points[LM.RIGHT_SHOULDER])


def shoulder_width(points: FloatArray) -> float:
    return float(np.linalg.norm(points[LM.LEFT_SHOULDER] - points[LM.RIGHT_SHOULDER]))


def joint_angle_deg(a: FloatArray, b: FloatArray, c: FloatArray) -> float:
    """Angle ABC in degrees (e.g. shoulder-elbow-wrist = elbow angle)."""
    v1 = a - b
    v2 = c - b
    n1 = float(np.linalg.norm(v1))
    n2 = float(np.linalg.norm(v2))
    if n1 < 1e-9 or n2 < 1e-9:
        return 180.0
    cosang = float(np.dot(v1, v2) / (n1 * n2))
    return float(np.degrees(np.arccos(np.clip(cosang, -1.0, 1.0))))
