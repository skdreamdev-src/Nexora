"""Live body following: from MediaPipe landmarks to arm directions, head position and moves.

This is what runs while somebody plays with a webcam. Unlike the calibrated classifier
(classifier.py, kept for the recorded protocol scenarios) it needs **no calibration**: the first
clear view of the player is enough, seated or standing, and every body proportion it needs is
learnt while playing.

Arms. A webcam measures where the joints are *in the picture* to within a few pixels, but how far
they are *towards the camera* only roughly. Bones do not change length, so the depth comes from
foreshortening: a forearm that looks half as long as it can look points half-way at the camera.
The longest each bone has looked so far (in shoulder widths) is learnt and kept; the estimator's
own 3D guess decides the sign (towards / away) and smooths the result.

Directions are unit vectors in player axes: x = the player's right, y = up, z = towards the
camera. The game draws its own arms with them, so a short or tall player always gets a full reach.

Moves (punches, guard, slips) are read from the same signals and sent as Tracking Event Protocol
messages. The detectors look back over a fixed *time*, so they behave the same at 10 and 30 fps.
"""

from __future__ import annotations

import math
from collections import Counter, deque
from dataclasses import dataclass, field
from enum import StrEnum

import numpy as np

from .classifier import Detection
from .config import Config, LiveConfig
from .filters import OneEuroFilter
from .landmarks import LM, FloatArray
from .protocol import EventType

#: Upper arm and forearm as fractions of the whole arm (used for reach; the game uses its own).
UPPER, FORE = 0.52, 0.48
#: Joints of the stick figure the game shows the player (mirrored, like a mirror).
FIGURE = (LM.NOSE, LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER, LM.LEFT_ELBOW, LM.RIGHT_ELBOW, LM.LEFT_WRIST, LM.RIGHT_WRIST, LM.LEFT_HIP, LM.RIGHT_HIP)
_ARM = {"l": (LM.LEFT_SHOULDER, LM.LEFT_ELBOW, LM.LEFT_WRIST), "r": (LM.RIGHT_SHOULDER, LM.RIGHT_ELBOW, LM.RIGHT_WRIST)}


class LiveState(StrEnum):
    STARTING = "starting"    # loading the pose model / opening the camera
    NO_CAMERA = "no_camera"  # no camera can be opened
    NO_PERSON = "no_person"  # the camera works, nobody is in view
    PARTIAL = "partial"      # head and shoulders seen, hands not
    OK = "ok"                # arms are being followed


@dataclass(slots=True)
class ArmPose:
    upper: FloatArray  # unit vector shoulder -> elbow
    fore: FloatArray   # unit vector elbow -> wrist
    conf: float        # 0..1

    @property
    def reach(self) -> FloatArray:
        """Wrist relative to the shoulder, in arm lengths."""
        return UPPER * self.upper + FORE * self.fore


@dataclass(slots=True)
class LivePose:
    t_ms: int = 0
    state: LiveState = LiveState.STARTING
    hint: str = ""
    left: ArmPose | None = None
    right: ArmPose | None = None
    #: Head/torso offset from the player's resting place in shoulder widths: right, up, closer.
    head: tuple[float, float, float] = (0.0, 0.0, 0.0)
    #: FIGURE joints: x, y (0..1, mirrored), visibility.
    figure: list[tuple[float, float, float]] = field(default_factory=list)
    shoulder_frac: float = 0.0  # shoulder span / image width


def _unit(v: FloatArray) -> FloatArray:
    n = float(np.linalg.norm(v))
    return v / n if n > 1e-9 else np.array([0.0, -1.0, 0.0])


def _ema(dt_s: float, tau_s: float) -> float:
    return 1.0 - math.exp(-max(0.0, dt_s) / tau_s)


class ArmSolver:
    """Arm directions by foreshortening (see the module docstring)."""

    MAX_BONE = 1.1
    #: Longest whole arm (shoulder to wrist) in metres the estimator's 3D guess may claim.
    MAX_WORLD_ARM = 0.8

    def __init__(self, cfg: LiveConfig) -> None:
        self._cfg = cfg
        self.bones = [cfg.upper_arm_sw, cfg.forearm_sw]
        #: Longest shoulder-to-wrist distance seen in the picture, in shoulder widths.
        self.reach = cfg.upper_arm_sw + cfg.forearm_sw
        #: Longest shoulder-to-wrist distance in the estimator's 3D guess, in metres.
        self.world_arm = 0.55

    def learn_reach(self, side: str, xy: FloatArray, vis: FloatArray, world: FloatArray | None, sw: float, dt_s: float) -> None:
        """Whole-arm length, learnt upward like the bones, from any clear view of the hand."""
        s, _, w = _ARM[side]
        if vis[w] <= 0.6:
            return
        r = float(np.linalg.norm(xy[w] - xy[s])) / sw
        if r > self.reach:
            self.reach = min(2 * self.MAX_BONE, self.reach + _ema(dt_s, 0.32) * (r - self.reach))
        if world is not None:
            self.world_arm = max(self.world_arm, min(self.MAX_WORLD_ARM, float(np.linalg.norm(world[w] - world[s]))))

    def solve_hand(self, side: str, xy: FloatArray, vis: FloatArray, world: FloatArray | None, sw: float) -> ArmPose:
        """The hand is seen, the elbow is not (below the picture, or hidden): follow the hand.

        Sideways and up/down come from where the hand is in the picture. How far it is out towards
        the camera comes from how short the whole arm looks and the estimator's 3D guess, measured
        from the chest: a punch turns the shoulders, and from its own shoulder the other hand would
        seem to go out too. The elbow is then put where an elbow goes: bent down and out.
        """
        s, _, w = _ARM[side]
        d = (xy[w] - xy[s]) / sw
        r = float(np.linalg.norm(d))
        p = min(1.0, r / max(self.reach, self.bones[0] + self.bones[1]))  # part of the arm seen across
        if world is not None:
            chest = 0.5 * (float(world[LM.LEFT_SHOULDER][2]) + float(world[LM.RIGHT_SHOULDER][2]))
            v = np.array([world[w][0] - world[s][0], world[w][1] - world[s][1], world[w][2] - chest])
            wl = float(np.linalg.norm(v))
            ext, wz = wl / self.world_arm, float(v[2]) / max(wl, 1e-6)
        else:
            ext, wz = 0.75, 0.3
        ext = min(1.0, max(p, 0.45, ext))
        sign = max(-1.0, min(1.0, (wz + 0.25) / 0.2))
        flat = d / r * p if r > 1e-6 else np.zeros(2)
        target = np.array([flat[0], flat[1], sign * math.sqrt(max(0.0, ext * ext - p * p))])
        e = min(1.0, max(abs(UPPER - FORE) + 0.02, float(np.linalg.norm(target))))
        toward = _unit(target) if np.linalg.norm(target) > 1e-6 else np.array([0.0, 0.0, 1.0])
        along = (UPPER * UPPER + e * e - FORE * FORE) / (2 * e)
        across = math.sqrt(max(0.0, UPPER * UPPER - along * along))
        pole = np.array([0.45 if side == "r" else -0.45, -1.0, 0.0])
        pole = pole - toward * float(pole @ toward)
        pole = pole / np.linalg.norm(pole) if np.linalg.norm(pole) > 1e-6 else np.array([0.0, -1.0, 0.0])
        elbow = toward * along + pole * across
        return ArmPose(_unit(elbow), _unit(toward * e - elbow), 0.5 * float(vis[w]))

    def solve(self, side: str, xy: FloatArray, vis: FloatArray, world: FloatArray | None, sw: float, dt_s: float, learn: bool) -> ArmPose:
        joints = _ARM[side]
        dirs: list[FloatArray] = []
        for k in range(2):
            a, b = joints[k], joints[k + 1]
            d = (xy[b] - xy[a]) / sw
            r = float(np.linalg.norm(d))
            if learn and r > self.bones[k] and min(vis[a], vis[b]) > 0.6:
                self.bones[k] = min(self.MAX_BONE, self.bones[k] + _ema(dt_s, 0.32) * (r - self.bones[k]))
            z = math.sqrt(max(0.0, 1.0 - min(1.0, r / self.bones[k]) ** 2))
            wz = 0.0 if world is None else float(_unit(world[b] - world[a])[2])
            # Towards or away: from the estimator, as a continuous factor (a hard switch would make a
            # hanging arm flip between front and back on noise).
            sign = max(-1.0, min(1.0, (wz + 0.25) / 0.2))
            z *= sign
            if world is not None:
                z = (1.0 - self._cfg.world_depth_weight) * z + self._cfg.world_depth_weight * wz
            flat = math.sqrt(max(0.0, 1.0 - z * z))
            u = d / r if r > 1e-6 else np.zeros(2)
            dirs.append(_unit(np.array([u[0] * flat, u[1] * flat, z])))
        return ArmPose(dirs[0], dirs[1], float(min(vis[joints[1]], vis[joints[2]])))


@dataclass(slots=True)
class _Sample:
    t: int
    z: float    # forward reach, arm lengths
    ext: float  # distance shoulder-wrist, arm lengths
    x: float
    y: float


class PunchReader:
    """Both hands together, so that one punch never counts as two."""

    def __init__(self, cfg: LiveConfig) -> None:
        self._cfg = cfg
        self._hist: dict[str, deque[_Sample]] = {"l": deque(), "r": deque()}
        self._last_fire = {"l": -10_000, "r": -10_000}
        self._armed = {"l": True, "r": True}
        self._peak = {"l": 0.0, "r": 0.0}
        self.fired = 0

    def reset(self) -> None:
        for h in self._hist.values():
            h.clear()
        self._armed = {"l": True, "r": True}

    def update(self, t: int, arms: dict[str, ArmPose | None]) -> list[Detection]:
        cfg = self._cfg
        now: dict[str, _Sample] = {}
        for s, arm in arms.items():
            h = self._hist[s]
            if arm is None:
                h.clear()
                continue
            w = arm.reach
            smp = _Sample(t, float(w[2]), float(np.linalg.norm(w)), float(w[0]), float(w[1]))
            while h and t - h[0].t > cfg.punch_window_ms:
                h.popleft()
            if h and t > h[-1].t and abs(smp.z - h[-1].z) / ((t - h[-1].t) / 1000.0) > cfg.max_arm_speed:
                h.clear()  # faster than any arm: the estimator jumped, not the player
            now[s] = smp
        out: list[Detection] = []
        for s, smp in now.items():
            other = "r" if s == "l" else "l"
            oz = now[other].z if other in now else 0.0
            h = self._hist[s]
            if not self._armed[s]:
                self._peak[s] = max(self._peak[s], smp.z)
                if smp.z < max(0.55, self._peak[s] - cfg.punch_rearm):
                    self._armed[s] = True
            conf = self._straight(h, smp, smp.z - oz) if h else 0.0
            if conf <= 0.0 and h:
                conf = self._hook(s, h, smp)
            lock = t - self._last_fire[other] < cfg.cross_lock_ms and smp.z - oz < 0.1
            if conf > 0.0 and self._armed[s] and not lock and t - self._last_fire[s] >= cfg.punch_cooldown_ms:
                self._last_fire[s], self._armed[s], self._peak[s] = t, False, smp.z
                self.fired += 1
                ev = EventType.LEFT_PUNCH if s == "l" else EventType.RIGHT_PUNCH
                out.append(Detection(ev, round(min(1.0, conf), 3), t))
        for s, smp in now.items():
            self._hist[s].append(smp)
        return out

    def _straight(self, h: deque[_Sample], n: _Sample, lead: float) -> float:
        """The fist drives forward from a bent arm, ahead of the other one."""
        cfg = self._cfg
        low = min(h, key=lambda q: q.z)
        bent = min(q.ext for q in h)
        rising = n.z >= max(q.z for q in h) - 0.01
        rise = n.z - low.z
        if not (rising and n.z >= cfg.punch_reach and rise >= cfg.punch_rise and bent <= cfg.punch_bent and n.ext - bent >= 0.12):
            return 0.0
        if lead < cfg.punch_lead or not -0.42 <= n.y <= 0.75 or low.y < -0.75:
            return 0.0
        if n.y - max(q.y for q in h) < -0.3:
            return 0.0  # the arm is swinging down past the front, not punching
        return 0.65 + 0.5 * (rise - cfg.punch_rise) + 0.4 * (n.z - cfg.punch_reach)

    def _hook(self, s: str, h: deque[_Sample], n: _Sample) -> float:
        """The fist sweeps across in front of the chest or face, arm bent."""
        cfg = self._cfg
        inward = 1.0 if s == "l" else -1.0  # the left hand travels to the player's right
        best = 0.0
        for q in h:
            dt = (n.t - q.t) / 1000.0
            if not 0.04 <= dt <= 0.22:
                continue
            dx, dy = (n.x - q.x) * inward, n.y - q.y
            if dx >= cfg.hook_travel and dx / dt >= cfg.hook_speed and dx > 1.3 * abs(dy) and n.z >= 0.25 and n.y >= -0.35 and n.ext <= 0.9:
                best = max(best, 0.62 + 0.3 * (dx - cfg.hook_travel))
        return best


class GuardReader:
    """Both fists up by the face."""

    def __init__(self, cfg: LiveConfig) -> None:
        self._cfg = cfg
        self.active = False
        self._since: int | None = None

    def update(self, t: int, left: FloatArray | None, right: FloatArray | None, reach: float) -> Detection | None:
        """``left``/``right``: wrists relative to the nose in shoulder widths (x right, y up)."""
        cfg = self._cfg
        k = 1.25 if self.active else 1.0
        inside = left is not None and right is not None and reach < 0.72 * (1.1 if self.active else 1.0) and all(
            abs(float(p[0])) <= cfg.guard_x * k and -cfg.guard_down * k <= float(p[1]) <= cfg.guard_up * k for p in (left, right))
        if inside == self.active:
            self._since = None
            return None
        if self._since is None:
            self._since = t
        # Slow to drop: a punch leaves the guard and comes straight back; that is not a new guard.
        if t - self._since < (cfg.guard_release_ms if self.active else cfg.guard_hold_ms):
            return None
        self.active, self._since = inside, None
        return Detection(EventType.GUARD_ON if inside else EventType.GUARD_OFF, 0.9 if inside else 1.0, t)

    def force_off(self, t: int) -> Detection | None:
        self._since = None
        if not self.active:
            return None
        self.active = False
        return Detection(EventType.GUARD_OFF, 1.0, t)


class SlipReader:
    """A quick lean of head and shoulders to one side (and back)."""

    def __init__(self, cfg: LiveConfig) -> None:
        self._cfg = cfg
        self._armed = True
        self._last = -10_000

    def update(self, t: int, x: float) -> Detection | None:
        cfg = self._cfg
        if not self._armed:
            if abs(x) < cfg.slip_rearm:
                self._armed = True
            return None
        if abs(x) < cfg.slip_shift or t - self._last < cfg.slip_cooldown_ms:
            return None
        self._armed, self._last = False, t
        return Detection(EventType.DODGE_RIGHT if x > 0 else EventType.DODGE_LEFT, round(min(1.0, 0.65 + abs(x) - cfg.slip_shift), 3), t)


class LiveTracker:
    """Landmarks in, :class:`LivePose` and moves out. Pure logic (no camera, no clock)."""

    def __init__(self, config: Config) -> None:
        self._cfg = config.live
        self._solver = ArmSolver(self._cfg)
        self._filter = OneEuroFilter(self._cfg.smooth_cutoff_hz, self._cfg.smooth_beta, 4.0, speed_axis=-1)
        self._head_filter = OneEuroFilter(2.0, 1.5, 4.0)
        self._punch = PunchReader(self._cfg)
        self._guard = GuardReader(self._cfg)
        self._slip = SlipReader(self._cfg)
        self._sw: float | None = None
        self._rest: FloatArray | None = None  # resting head position (image-height units) and shoulder width
        self._arms: dict[str, ArmPose | None] = {"l": None, "r": None}
        self._last_seen = {"l": -10_000, "r": -10_000}
        self._last_t: int | None = None
        self._person_since: int | None = None
        self._lost_since: int | None = None
        self.present = False
        self.pose = LivePose()
        #: Counts for the tracker log's report: pictures with a person, and per arm ("l_", "r_")
        #: followed from the "elbow" and hand, from the "hand" alone, or not because the hand was
        #: "outside" the picture or "unclear"; "nobody" and "hint_<HINT>" per picture.
        self.stats: Counter[str] = Counter()

    def take_stats(self) -> Counter[str]:
        """The counts since the last call (and start counting again)."""
        out, self.stats = self.stats, Counter()
        return out

    @property
    def guard_active(self) -> bool:
        return self._guard.active

    @property
    def ready(self) -> bool:
        """The player has been seen: moves are being read."""
        return self._sw is not None and self.present

    def lose(self, t: int, state: LiveState, hint: str = "") -> list[Detection]:
        """No picture / no camera: forget the moment, keep the learnt proportions."""
        out: list[Detection] = []
        if self.present:
            off = self._guard.force_off(t)
            if off is not None:
                out.append(off)
            out.append(Detection(EventType.TRACKING_LOST, 1.0, t))
            self.present = False
        self._punch.reset()
        self._filter.reset()
        self._arms = {"l": None, "r": None}
        self._person_since = self._lost_since = None
        self._last_t = None
        self.pose = LivePose(t_ms=t, state=state, hint=hint)
        return out

    def update(self, t: int, lm: FloatArray | None, world: FloatArray | None, size: tuple[int, int], brightness: float | None = None) -> list[Detection]:
        cfg = self._cfg
        w, h = size
        dt = 0.033 if self._last_t is None else min(0.5, max(0.001, (t - self._last_t) / 1000.0))
        torso = 0.0 if lm is None else float(np.mean(np.clip(lm[[LM.NOSE, LM.LEFT_SHOULDER, LM.RIGHT_SHOULDER], 3], 0, 1)))
        out: list[Detection] = []
        if lm is None or torso < cfg.person_visibility:
            self.stats["nobody"] += 1
            self._person_since = None
            if self._lost_since is None:
                self._lost_since = t
            if not self.present or t - self._lost_since >= cfg.lost_after_ms:
                hint = "TOO_DARK" if brightness is not None and brightness < cfg.dark_level else "NO_PERSON"
                out = self.lose(t, LiveState.NO_PERSON, hint)
                self._lost_since = t
            return out
        self._last_t = t
        self._lost_since = None
        if self._person_since is None:
            self._person_since = t

        # Picture coordinates -> units of image height, player axes (x right, y up).
        aspect = w / h
        xy = np.column_stack((-(lm[:, 0] - 0.5) * aspect, -(lm[:, 1] - 0.5)))
        vis = np.clip(lm[:, 3], 0.0, 1.0)
        wd = None if world is None else np.column_stack((-world[:, 0], -world[:, 1], -world[:, 2]))
        sw_now = float(np.linalg.norm(xy[LM.LEFT_SHOULDER] - xy[LM.RIGHT_SHOULDER]))
        if sw_now < 1e-3:
            return out
        # Turning sideways narrows the shoulders, so the unit follows the widest recent view.
        self._sw = sw_now if self._sw is None else max(self._sw * math.exp(-dt / 12.0), self._sw + _ema(dt, 0.6) * (sw_now - self._sw))
        sw = self._sw
        if not self.present and t - self._person_since >= cfg.found_after_ms:
            self.present = True
            out.append(Detection(EventType.TRACKING_RESTORED, 1.0, t))
            out.append(Detection(EventType.CALIBRATED, 1.0, t))

        # Arms: from elbow and hand when both are seen, from the hand alone when the elbow is not (a
        # webcam close to the player often cuts the elbows off); hold through short drop-outs, then
        # let the game relax them.
        raw: dict[str, ArmPose | None] = {}
        whole: dict[str, ArmPose | None] = {}  # elbow and hand seen: the only ones punches are read from
        inside = lambda j: -0.02 <= lm[j, 0] <= 1.02 and -0.02 <= lm[j, 1] <= 1.02  # noqa: E731
        self.stats["person"] += 1
        for s in ("l", "r"):
            _, elbow, wrist = _ARM[s]
            if self.present and inside(wrist):
                self._solver.learn_reach(s, xy, vis, wd, sw, dt)
            if min(vis[elbow], vis[wrist]) >= cfg.arm_visibility and inside(elbow):
                raw[s] = self._solver.solve(s, xy, vis, wd, sw, dt, learn=self.present and inside(wrist))
                how = "elbow"
            elif vis[wrist] >= cfg.arm_visibility and inside(wrist):
                raw[s] = self._solver.solve_hand(s, xy, vis, wd, sw)
                how = "hand"
            else:
                raw[s] = None
                how = "unclear" if inside(wrist) else "outside"
            self.stats[f"{s}_{how}"] += 1
            whole[s] = raw[s] if how == "elbow" else None
            if raw[s] is not None:
                self._last_seen[s] = t
        stack = np.array([v for s in ("l", "r") for v in self._stack(raw[s] or self._arms[s])])
        smooth = self._filter(stack, t)
        for i, s in enumerate(("l", "r")):
            if raw[s] is not None:
                self._arms[s] = ArmPose(_unit(smooth[2 * i]), _unit(smooth[2 * i + 1]), raw[s].conf)  # type: ignore[union-attr]
            elif t - self._last_seen[s] > cfg.arm_hold_ms:
                self._arms[s] = None

        # Head and shoulders relative to where the player usually is.
        mid = 0.5 * (xy[LM.LEFT_SHOULDER] + xy[LM.RIGHT_SHOULDER])
        body = np.array([*(0.5 * (xy[LM.NOSE] + mid)), sw_now])
        if self._rest is None:
            self._rest = body.copy()
        off = (body - self._rest)
        tau = 2.5 if abs(off[0]) / sw < cfg.slip_rearm else 9.0
        self._rest += _ema(dt, tau) * off
        head = np.array([off[0] / sw, off[1] / sw, off[2] / sw])
        head = self._head_filter(head, t)

        if self.present:
            # A hand alone cannot tell a punch from a raised arm reliably (tested on film cropped like
            # a close desk webcam): it moves the gloves, but punches need the elbow.
            out += self._punch.update(t, whole)
            nose = xy[LM.NOSE]
            wr = {s: (xy[_ARM[s][2]] - nose) / sw if raw[s] is not None else None for s in ("l", "r")}
            reach = max((float(a.reach[2]) for a in raw.values() if a is not None), default=0.0)
            g = self._guard.update(t, wr["l"], wr["r"], reach)
            if g is not None:
                out.append(g)
            sl = self._slip.update(t, float(head[0]))
            if sl is not None:
                out.append(sl)

        frac = sw_now * h / w
        hands = any(a is not None for a in self._arms.values())
        hint = ""
        if brightness is not None and brightness < cfg.dark_level:
            hint = "TOO_DARK"
        elif frac > cfg.too_close:
            hint = "STEP_BACK"
        elif not hands:
            hint = "SHOW_HANDS"
        elif frac < cfg.too_far:
            hint = "COME_CLOSER"
        if hint:
            self.stats[f"hint_{hint}"] += 1
        self.pose = LivePose(
            t_ms=t,
            state=LiveState.OK if hands else LiveState.PARTIAL,
            hint=hint,
            left=self._arms["l"],
            right=self._arms["r"],
            head=(float(head[0]), float(head[1]), float(head[2])),
            figure=[(1.0 - float(lm[j, 0]), float(lm[j, 1]), float(vis[j])) for j in FIGURE],
            shoulder_frac=frac,
        )
        return out

    @staticmethod
    def _stack(arm: ArmPose | None) -> tuple[FloatArray, FloatArray]:
        return (np.array([0.0, -1.0, 0.0]), np.array([0.0, -1.0, 0.0])) if arm is None else (arm.upper, arm.fore)
