"""Synthetic MediaPipe-style landmark sequences (no camera, no mediapipe).

A simple 3D skeleton (metres) is animated by timed actions, arms are solved
with 2-bone IK (so elbow angles are geometrically consistent), and every joint
is projected through a pinhole camera into MediaPipe *image landmark*
convention: x/y normalised to width/height, z relative to the hip midpoint on
x's scale (smaller = closer), visibility per landmark.

The player faces the camera and the image is **unmirrored**, so the player's
left side appears on the image's right, exactly as a real webcam delivers it
to MediaPipe. The generated :class:`~nexora_tracking.landmarks.RawFrame` stream
therefore exercises the full pipeline (calibration, normalisation, smoothing,
classification) exactly like the live camera path.

Body coordinates: origin = neutral shoulder midpoint, +X = player's right,
+Y = up, +Z = toward the camera.

These sequences are idealised. Passing tests on them shows the logic is
consistent; it says nothing about accuracy on real webcam footage.
"""

from __future__ import annotations

import math
from collections.abc import Callable, Iterator
from dataclasses import dataclass, field, replace
from typing import Literal

import numpy as np

from .landmarks import LM, NUM_LANDMARKS, FloatArray, RawFrame
from .protocol import EventType

Side = Literal["left", "right"]
Vec3 = tuple[float, float, float]

#: Time allowed for calibration at the start of every scenario (calibration
#: takes 2 s by default; the first action starts after this).
CALIBRATION_LEAD_IN_MS = 3000


@dataclass(frozen=True, slots=True)
class CameraModel:
    width: int = 640
    height: int = 480
    focal_px: float = 560.0  # ~60 deg horizontal FOV at 640 px
    distance_m: float = 2.0  # camera to neutral shoulder midpoint
    height_offset_m: float = -0.15  # camera height relative to the shoulders


@dataclass(frozen=True, slots=True)
class BodyModel:
    shoulder_half_width: float = 0.19
    upper_arm: float = 0.29
    forearm: float = 0.27
    hip_half_width: float = 0.15
    torso_length: float = 0.50
    #: Right-hand positions relative to the shoulder midpoint (left = mirrored x).
    ready_wrist: Vec3 = (0.10, -0.02, 0.27)
    guard_wrist: Vec3 = (0.08, 0.20, 0.17)
    punch_target: Vec3 = (0.03, 0.10, 0.58)
    rest_wrist: Vec3 = (0.24, -0.56, 0.04)
    punch_yaw_deg: float = 20.0


@dataclass(frozen=True, slots=True)
class NoiseModel:
    xy_px: float = 1.5  # Gaussian jitter, pixels
    z_px: float = 4.0  # Gaussian depth jitter, pixel-equivalent units
    visibility_jitter: float = 0.02
    sway_m: float = 0.008  # idle body sway amplitude
    breathing_m: float = 0.004


# --------------------------------------------------------------------------- #
# Actions
# --------------------------------------------------------------------------- #


@dataclass(frozen=True, slots=True)
class Punch:
    side: Side
    start_ms: int
    extend_ms: int = 140
    hold_ms: int = 60
    retract_ms: int = 180
    reach: float = 1.0  # fraction of a full punch; < 0.5 is a feint
    expect_event: bool | None = None

    @property
    def end_ms(self) -> int:
        return self.start_ms + self.extend_ms + self.hold_ms + self.retract_ms


@dataclass(frozen=True, slots=True)
class Guard:
    start_ms: int
    raise_ms: int = 150
    hold_ms: int = 800
    lower_ms: int = 150
    expect_event: bool | None = None

    @property
    def end_ms(self) -> int:
        return self.start_ms + self.raise_ms + self.hold_ms + self.lower_ms


@dataclass(frozen=True, slots=True)
class Dodge:
    direction: Side
    start_ms: int
    move_ms: int = 200
    hold_ms: int = 300
    return_ms: int = 250
    shift_m: float = 0.20
    expect_event: bool | None = None

    @property
    def end_ms(self) -> int:
        return self.start_ms + self.move_ms + self.hold_ms + self.return_ms


@dataclass(frozen=True, slots=True)
class Occlusion:
    start_ms: int
    duration_ms: int
    #: "absent": no person detected; "torso": face/shoulders hidden;
    #: "arms": elbows/wrists/hands hidden.
    kind: Literal["absent", "torso", "arms"] = "absent"

    @property
    def end_ms(self) -> int:
        return self.start_ms + self.duration_ms


@dataclass(frozen=True, slots=True)
class Glitch:
    """Single-frame landmark jump (pose estimator glitch), offset in pixels."""

    start_ms: int
    landmark: int
    offset_px: Vec3 = (0.0, 0.0, -60.0)


@dataclass(frozen=True, slots=True)
class Drift:
    """Slow lateral repositioning of the whole body (not a dodge)."""

    start_ms: int
    duration_ms: int
    shift_m: float


@dataclass(frozen=True, slots=True)
class ArmsDown:
    """Hands hanging at the sides (e.g. calibrating without a ready stance)."""

    start_ms: int
    duration_ms: int


Action = Punch | Guard | Dodge | Occlusion | Glitch | Drift | ArmsDown


@dataclass(frozen=True)
class Scenario:
    name: str
    duration_ms: int
    actions: tuple[Action, ...] = ()
    fps: float = 30.0
    seed: int = 0
    noise: NoiseModel = field(default_factory=NoiseModel)
    camera: CameraModel = field(default_factory=CameraModel)
    body: BodyModel = field(default_factory=BodyModel)
    brightness: float = 120.0
    description: str = ""

    def with_seed(self, seed: int) -> Scenario:
        return replace(self, seed=seed)


# --------------------------------------------------------------------------- #
# Motion helpers
# --------------------------------------------------------------------------- #


def min_jerk(s: float) -> float:
    s = 0.0 if s < 0 else 1.0 if s > 1 else s
    return s * s * s * (10.0 - 15.0 * s + 6.0 * s * s)


def envelope(t: int, start: int, rise: int, hold: int, fall: int) -> float:
    """0 -> 1 (min-jerk rise) -> hold -> 0 (min-jerk fall)."""
    if t < start:
        return 0.0
    dt = t - start
    if dt < rise:
        return min_jerk(dt / rise) if rise > 0 else 1.0
    dt -= rise
    if dt < hold:
        return 1.0
    dt -= hold
    if dt < fall:
        return 1.0 - min_jerk(dt / fall) if fall > 0 else 0.0
    return 0.0


def _mirror(v: Vec3, left: bool) -> FloatArray:
    return np.array([-v[0], v[1], v[2]] if left else [v[0], v[1], v[2]], dtype=np.float64)


def solve_elbow(shoulder: FloatArray, wrist: FloatArray, a: float, b: float, pole: FloatArray) -> tuple[FloatArray, FloatArray]:
    """Two-bone IK: returns (elbow, reachable wrist) with the elbow bent toward ``pole``."""
    d = wrist - shoulder
    dist = float(np.linalg.norm(d))
    lo, hi = abs(a - b) + 1e-4, a + b - 1e-4
    u = d / dist if dist > 1e-9 else np.array([0.0, -1.0, 0.0])
    dist_c = min(max(dist, lo), hi)
    wrist = shoulder + u * dist_c
    x = (a * a - b * b + dist_c * dist_c) / (2.0 * dist_c)
    r = math.sqrt(max(a * a - x * x, 0.0))
    p = pole - np.dot(pole, u) * u
    pn = float(np.linalg.norm(p))
    p = p / pn if pn > 1e-9 else np.array([0.0, -1.0, 0.0])
    return shoulder + u * x + p * r, wrist


# --------------------------------------------------------------------------- #
# Generator
# --------------------------------------------------------------------------- #

_UPPER = [LM.NOSE, *range(1, 11), LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER]
_ARMS = [LM.LEFT_ELBOW, LM.RIGHT_ELBOW, LM.LEFT_WRIST, LM.RIGHT_WRIST, *range(17, 23)]


def _pose_at(sc: Scenario, t: int, rng_sway_phase: float) -> FloatArray:
    """Return (33, 3) body-space joint positions (metres) at time ``t``."""
    body = sc.body
    nz = sc.noise
    shift_x = nz.sway_m * math.sin(2 * math.pi * 0.31 * t / 1000.0 + rng_sway_phase)
    lift_y = nz.breathing_m * math.sin(2 * math.pi * 0.25 * t / 1000.0)
    yaw = 0.0
    guard_amt = 0.0
    rest_amt = 0.0
    punch_amt = {"left": 0.0, "right": 0.0}
    for a in sc.actions:
        if isinstance(a, Dodge):
            e = envelope(t, a.start_ms, a.move_ms, a.hold_ms, a.return_ms)
            shift_x += (1.0 if a.direction == "right" else -1.0) * a.shift_m * e
        elif isinstance(a, Drift):
            shift_x += a.shift_m * min_jerk((t - a.start_ms) / a.duration_ms) if t >= a.start_ms else 0.0
        elif isinstance(a, Guard):
            guard_amt = max(guard_amt, envelope(t, a.start_ms, a.raise_ms, a.hold_ms, a.lower_ms))
        elif isinstance(a, ArmsDown):
            rest_amt = max(rest_amt, envelope(t, a.start_ms, 150, max(0, a.duration_ms - 300), 150))
        elif isinstance(a, Punch):
            e = envelope(t, a.start_ms, a.extend_ms, a.hold_ms, a.retract_ms) * a.reach
            punch_amt[a.side] = max(punch_amt[a.side], e)
    yaw = math.radians(body.punch_yaw_deg) * (punch_amt["right"] - punch_amt["left"])

    pts = np.zeros((NUM_LANDMARKS, 3))
    mid = np.array([shift_x, lift_y, 0.0])
    hw = body.shoulder_half_width
    r_sh = mid + np.array([hw * math.cos(yaw), 0.0, hw * math.sin(yaw)])
    l_sh = mid - np.array([hw * math.cos(yaw), 0.0, hw * math.sin(yaw)])
    pts[LM.RIGHT_SHOULDER] = r_sh
    pts[LM.LEFT_SHOULDER] = l_sh

    for side, sh, el, wr, sign in (
        ("right", r_sh, LM.RIGHT_ELBOW, LM.RIGHT_WRIST, 1.0),
        ("left", l_sh, LM.LEFT_ELBOW, LM.LEFT_WRIST, -1.0),
    ):
        left = side == "left"
        w = _mirror(body.ready_wrist, left)
        w = w + (_mirror(body.rest_wrist, left) - w) * rest_amt
        w = w + (_mirror(body.guard_wrist, left) - w) * guard_amt
        w = w + (_mirror(body.punch_target, left) - w) * punch_amt[side]
        w = w + mid
        pole = np.array([0.45 * sign, -1.0, -0.35])
        elbow, w = solve_elbow(sh, w, body.upper_arm, body.forearm, pole)
        pts[el] = elbow
        pts[wr] = w
        fore = w - elbow
        fore /= max(float(np.linalg.norm(fore)), 1e-9)
        out = np.array([sign, 0.0, 0.0])
        base = LM.RIGHT_PINKY if not left else LM.LEFT_PINKY
        pts[base] = w + 0.07 * fore + 0.025 * out  # pinky
        pts[base + 2] = w + 0.085 * fore - 0.005 * out  # index
        pts[base + 4] = w + 0.045 * fore - 0.03 * out + np.array([0.0, 0.015, 0.0])  # thumb

    head = mid + np.array([0.0, 0.0, 0.0])
    nose = head + np.array([0.0, 0.25, 0.09])
    pts[LM.NOSE] = nose
    for idx, (dx, dy, dz) in {
        LM.RIGHT_EYE_INNER: (0.015, 0.035, -0.01),
        LM.RIGHT_EYE: (0.032, 0.036, -0.015),
        LM.RIGHT_EYE_OUTER: (0.048, 0.035, -0.025),
        LM.RIGHT_EAR: (0.075, 0.01, -0.09),
        LM.MOUTH_RIGHT: (0.025, -0.045, -0.01),
    }.items():
        pts[idx] = nose + np.array([dx, dy, dz])
        pts[idx - (3 if idx <= LM.RIGHT_EYE_OUTER else 1)] = nose + np.array([-dx, dy, dz])

    hip_mid = np.array([0.3 * shift_x, -body.torso_length, 0.0])
    for side_sign, hip, knee, ankle, heel, foot in (
        (1.0, LM.RIGHT_HIP, LM.RIGHT_KNEE, LM.RIGHT_ANKLE, LM.RIGHT_HEEL, LM.RIGHT_FOOT_INDEX),
        (-1.0, LM.LEFT_HIP, LM.LEFT_KNEE, LM.LEFT_ANKLE, LM.LEFT_HEEL, LM.LEFT_FOOT_INDEX),
    ):
        x = side_sign * body.hip_half_width
        pts[hip] = hip_mid + np.array([x, 0.0, 0.0])
        pts[knee] = hip_mid + np.array([x * 0.95, -0.45, 0.03])
        pts[ankle] = hip_mid + np.array([x * 1.05, -0.88, 0.0])
        pts[heel] = pts[ankle] + np.array([0.0, -0.04, -0.05])
        pts[foot] = pts[ankle] + np.array([0.0, -0.06, 0.13])
    return pts


def _project(sc: Scenario, body_pts: FloatArray) -> FloatArray:
    """Body-space metres -> MediaPipe image landmarks (33, 3)."""
    cam = sc.camera
    X = -body_pts[:, 0]
    Y = -(body_pts[:, 1] - cam.height_offset_m)
    Z = cam.distance_m - body_pts[:, 2]
    u = cam.width / 2 + cam.focal_px * X / Z
    v = cam.height / 2 + cam.focal_px * Y / Z
    hip_z = 0.5 * (Z[LM.LEFT_HIP] + Z[LM.RIGHT_HIP])
    zz = (Z - hip_z) * cam.focal_px / hip_z / cam.width
    return np.stack([u / cam.width, v / cam.height, zz], axis=1)


def generate_frames(sc: Scenario) -> Iterator[RawFrame]:
    """Yield :class:`RawFrame` at ``sc.fps`` for ``sc.duration_ms`` (deterministic per seed)."""
    rng = np.random.default_rng(sc.seed)
    sway_phase = float(rng.uniform(0, 2 * math.pi))
    cam = sc.camera
    period = 1000.0 / sc.fps
    n = int(sc.duration_ms / period) + 1
    glitches = [a for a in sc.actions if isinstance(a, Glitch)]
    occlusions = [a for a in sc.actions if isinstance(a, Occlusion)]
    for i in range(n):
        t = int(round(i * period))
        noise = rng.normal(size=(NUM_LANDMARKS, 3))
        vis_noise = rng.normal(size=NUM_LANDMARKS)
        if any(o.kind == "absent" and o.start_ms <= t < o.end_ms for o in occlusions):
            yield RawFrame(t, None, (cam.width, cam.height), sc.brightness)
            continue
        lm = _project(sc, _pose_at(sc, t, sway_phase))
        lm[:, 0] += noise[:, 0] * sc.noise.xy_px / cam.width
        lm[:, 1] += noise[:, 1] * sc.noise.xy_px / cam.height
        lm[:, 2] += noise[:, 2] * sc.noise.z_px / cam.width
        for g in glitches:
            if abs(t - g.start_ms) < period / 2:
                lm[g.landmark, 0] += g.offset_px[0] / cam.width
                lm[g.landmark, 1] += g.offset_px[1] / cam.height
                lm[g.landmark, 2] += g.offset_px[2] / cam.width
        vis = np.full(NUM_LANDMARKS, 0.985)
        vis[[LM.LEFT_HIP, LM.RIGHT_HIP]] = 0.93
        out_of_frame = (lm[:, 0] < 0) | (lm[:, 0] > 1) | (lm[:, 1] < 0) | (lm[:, 1] > 1)
        vis[out_of_frame] = 0.12
        for o in occlusions:
            if o.start_ms <= t < o.end_ms:
                if o.kind == "torso":
                    vis[_UPPER] = 0.15
                elif o.kind == "arms":
                    vis[_ARMS] = 0.1
        vis = np.clip(vis + vis_noise * sc.noise.visibility_jitter, 0.0, 1.0)
        yield RawFrame(t, np.column_stack([lm, vis]), (cam.width, cam.height), sc.brightness)


# --------------------------------------------------------------------------- #
# Expected events (for tests and the CLI summary)
# --------------------------------------------------------------------------- #


@dataclass(frozen=True, slots=True)
class ExpectedEvent:
    event: EventType
    earliest_ms: int
    latest_ms: int


def expected_events(sc: Scenario, lost_after_ms: int = 300, restore_after_ms: int = 300) -> list[ExpectedEvent]:
    """Events a correct tracker should emit for ``sc`` (scenario-relative times)."""
    out: list[ExpectedEvent] = [ExpectedEvent(EventType.CALIBRATED, 1900, CALIBRATION_LEAD_IN_MS)]
    for a in sc.actions:
        if isinstance(a, Punch):
            exp = a.expect_event if a.expect_event is not None else a.reach >= 0.8
            if exp:
                ev = EventType.LEFT_PUNCH if a.side == "left" else EventType.RIGHT_PUNCH
                out.append(ExpectedEvent(ev, a.start_ms, a.start_ms + a.extend_ms + a.hold_ms + 120))
        elif isinstance(a, Guard):
            exp = a.expect_event if a.expect_event is not None else a.hold_ms >= 400
            if exp:
                on_by = a.start_ms + a.raise_ms + a.hold_ms
                out.append(ExpectedEvent(EventType.GUARD_ON, a.start_ms, on_by))
                out.append(ExpectedEvent(EventType.GUARD_OFF, on_by, a.end_ms + 300))
        elif isinstance(a, Dodge):
            exp = a.expect_event if a.expect_event is not None else a.shift_m >= 0.17
            if exp:
                ev = EventType.DODGE_LEFT if a.direction == "left" else EventType.DODGE_RIGHT
                out.append(ExpectedEvent(ev, a.start_ms, a.start_ms + a.move_ms + a.hold_ms))
        elif isinstance(a, Occlusion) and a.kind in ("absent", "torso"):
            if a.duration_ms > lost_after_ms + 100:
                out.append(ExpectedEvent(EventType.TRACKING_LOST, a.start_ms, a.start_ms + lost_after_ms + 150))
                out.append(ExpectedEvent(EventType.TRACKING_RESTORED, a.end_ms, a.end_ms + restore_after_ms + 150))
    return sorted(out, key=lambda e: e.earliest_ms)


# --------------------------------------------------------------------------- #
# Scenario library
# --------------------------------------------------------------------------- #

L0 = CALIBRATION_LEAD_IN_MS


def scenario_neutral(seed: int = 0, duration_ms: int = 10_000) -> Scenario:
    return Scenario("neutral", duration_ms, (), seed=seed, description="Calibration then idle ready stance.")


def scenario_demo(seed: int = 0) -> Scenario:
    return Scenario(
        "demo",
        15_000,
        (
            Punch("left", L0),
            Punch("right", L0 + 1000),
            Guard(L0 + 2000, hold_ms=900),
            Dodge("left", L0 + 3800),
            Dodge("right", L0 + 5000),
            Punch("left", L0 + 6200, extend_ms=100, hold_ms=40, retract_ms=140),
            Punch("right", L0 + 6800, extend_ms=220, hold_ms=80, retract_ms=220),
            Occlusion(L0 + 7600, 1500, "absent"),
            Punch("right", L0 + 9800),
            Punch("left", L0 + 10_500),
        ),
        seed=seed,
        description="Calibration, both punches, guard, both dodges, fast/slow punches, player leaves and returns.",
    )


def scenario_punches(seed: int = 0) -> Scenario:
    acts: list[Action] = []
    t = L0
    speeds = [(140, 60, 180), (110, 50, 150), (190, 70, 200), (160, 40, 170)]
    for i in range(12):
        ext, hold, ret = speeds[i % len(speeds)]
        acts.append(Punch("left" if i % 2 == 0 else "right", t, ext, hold, ret, reach=0.9 + 0.1 * ((i * 7) % 3) / 2))
        t += 650
    acts.append(Punch("left", t, 140, 40, 160, reach=0.25))  # feint: must not fire
    return Scenario("punches", t + 1500, tuple(acts), seed=seed, description="Alternating punches at varied speeds plus one feint.")


def scenario_guard(seed: int = 0) -> Scenario:
    return Scenario(
        "guard",
        10_000,
        (
            Guard(L0, hold_ms=1000),
            Guard(L0 + 1800, raise_ms=80, hold_ms=40, lower_ms=80, expect_event=False),  # too brief
            Guard(L0 + 3000, hold_ms=1500),
            Guard(L0 + 5500, hold_ms=600),
        ),
        seed=seed,
        description="Guard holds (incl. one too brief to count).",
    )


def scenario_dodge(seed: int = 0) -> Scenario:
    return Scenario(
        "dodge",
        16_000,
        (
            Dodge("left", L0),
            Dodge("right", L0 + 1500),
            Dodge("left", L0 + 3000, move_ms=150, hold_ms=0, return_ms=150),
            Dodge("right", L0 + 3300, move_ms=150, hold_ms=100, return_ms=200, expect_event=False),  # in cooldown
            Dodge("right", L0 + 4800),
            Drift(L0 + 6500, 6000, 0.15),  # slow repositioning: no dodge
        ),
        seed=seed,
        description="Dodges both ways, one inside the 600 ms cooldown, then slow drift.",
    )


def scenario_stress(seed: int = 0) -> Scenario:
    acts: list[Action] = []
    t = L0
    for i in range(30):
        side: Side = "left" if (i // 2) % 2 == 0 else "right"
        acts.append(Punch(side, t, 90, 20, 90, expect_event=None))
        t += 120 + (i % 3) * 30
    t += 300
    for i in range(6):
        acts.append(Dodge("left" if i % 2 == 0 else "right", t, 120, 50, 120))
        t += 300
    for i in range(8):
        acts.append(Glitch(L0 + 400 * i + 15, LM.LEFT_WRIST if i % 2 else LM.RIGHT_WRIST, (8.0, -6.0, -50.0)))
    acts.append(Occlusion(t, 700, "absent"))
    acts.append(Occlusion(t + 1200, 600, "arms"))
    acts.append(Guard(t + 2200, raise_ms=100, hold_ms=300, lower_ms=100))
    acts.append(Guard(t + 2900, raise_ms=100, hold_ms=300, lower_ms=100))
    return Scenario(
        "stress",
        t + 4000,
        tuple(acts),
        seed=seed,
        noise=NoiseModel(xy_px=2.5, z_px=7.0, visibility_jitter=0.05),
        description="Punches faster than the cooldown, rapid dodges, glitches, occlusions, high noise.",
    )


SCENARIOS: dict[str, Callable[[int], Scenario]] = {
    "demo": scenario_demo,
    "punches": scenario_punches,
    "guard": scenario_guard,
    "dodge": scenario_dodge,
    "stress": scenario_stress,
}
