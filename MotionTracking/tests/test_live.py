"""Live body following on a filmed player with known joint positions.

tests/data/test_player_landmarks.npz holds what MediaPipe (full model) measured on the film rendered
by tools/render_test_player.py, and the true joint positions. No mediapipe or camera is needed here.
"""

from __future__ import annotations

import json
import logging
from collections import Counter
from pathlib import Path

import numpy as np
import pytest

from nexora_tracking.capture import CapturedFrame
from nexora_tracking.clock import FakeClock
from nexora_tracking.config import Config, load_config
from nexora_tracking.live import ArmPose, LiveState, LiveTracker, PunchReader
from nexora_tracking.live_capture import LiveLoop, following_report
from nexora_tracking.pose_stream import PoseSender, encode
from nexora_tracking.protocol import EventType, Source, validate_datagram
from nexora_tracking.transport import EventEmitter, MemorySink

DATA = np.load(Path(__file__).parent / "data" / "test_player_landmarks.npz")
IMAGE, WORLD, TRUTH = DATA["image"].astype(float), DATA["world"].astype(float), DATA["truth"].astype(float)
MARKS = json.loads(str(DATA["marks"]))
SIZE = (640, 480)


def play(step: int = 1, cfg: Config | None = None, mirror: bool = False):
    tr = LiveTracker(cfg or load_config(None))
    events, poses = [], []
    for i in range(0, len(IMAGE), step):
        t = int(i * 1000 / 30)
        lm, wd = IMAGE[i], WORLD[i]
        events += [(t / 1000, d.event) for d in tr.update(t, lm, wd, SIZE, 120.0)]
        poses.append((i, tr.pose))
    return tr, events, poses


def unit(v):
    return v / np.linalg.norm(v)


@pytest.mark.parametrize("step", [1, 2, 3, 4], ids=["30fps", "15fps", "10fps", "8fps"])
def test_every_move_with_the_right_hand_and_nothing_else(step: int) -> None:
    _, events, _ = play(step)
    punches = [(t, "l" if e is EventType.LEFT_PUNCH else "r") for t, e in events if e in (EventType.LEFT_PUNCH, EventType.RIGHT_PUNCH)]
    assert [s for _, s in punches] == [s for _, s in MARKS["punches"]]
    for (t, _), (want, _) in zip(punches, MARKS["punches"], strict=True):
        assert -0.25 <= t - want <= 0.15  # seen while the fist is still travelling
    slips = [(t, "r" if e is EventType.DODGE_RIGHT else "l") for t, e in events if e in (EventType.DODGE_LEFT, EventType.DODGE_RIGHT)]
    assert [s for _, s in slips] == [s for _, s in MARKS["leans"]]
    guards = [t for t, e in events if e is EventType.GUARD_ON]
    assert any(abs(t - MARKS["guards"][0][0]) < 0.4 for t in guards)
    during = [t for t in guards if 9.6 < t < 15.0]
    assert during == []  # punching from the guard does not raise it again and again


@pytest.mark.parametrize("step", [1, 3])
def test_no_calibration_needed(step: int) -> None:
    _, events, poses = play(step)
    first = next(t for t, e in events if e is EventType.CALIBRATED)
    assert first < 0.6
    ok = [p.state is LiveState.OK for i, p in poses if i > 20]
    assert np.mean(ok) > 0.98


def test_arm_directions_match_the_truth() -> None:
    _, _, poses = play()
    angles, wrists = [], []
    for i, p in poses[15:]:
        for k, arm in enumerate((p.left, p.right)):
            assert arm is not None
            s, e, w = TRUTH[i][3 * k : 3 * k + 3]
            for got, want in ((arm.upper, unit(e - s)), (arm.fore, unit(w - e))):
                assert abs(np.linalg.norm(got) - 1) < 1e-6
                angles.append(np.degrees(np.arccos(np.clip(got @ want, -1, 1))))
            l1, l2 = np.linalg.norm(e - s), np.linalg.norm(w - e)
            wrists.append(np.linalg.norm(arm.upper * l1 + arm.fore * l2 - (w - s)))
    assert np.median(angles) < 24
    assert np.median(wrists) < 0.16


def test_left_is_left_and_up_is_up() -> None:
    """The player raises the right arm sideways (1.4 s) and up (2.0 s), then the left (3.8 s, 4.4 s)."""
    _, _, poses = play()
    at = lambda s: poses[int(s * 30)][1]  # noqa: E731
    assert at(1.4).right.reach[0] > 0.7 and abs(at(1.4).left.reach[0]) < 0.5
    assert at(2.05).right.reach[1] > 0.1 > at(2.05).left.reach[1]
    assert at(3.85).left.reach[0] < -0.7
    assert at(4.45).left.reach[1] > 0.1 > at(4.45).right.reach[1]


def test_hidden_arm_is_held_then_released() -> None:
    cfg = load_config(None)
    tr = LiveTracker(cfg)
    for i in range(30):
        tr.update(i * 33, IMAGE[i], WORLD[i], SIZE, 120.0)
    assert tr.pose.left is not None
    for k in range(40):
        lm = IMAGE[30].copy()
        lm[[13, 15], 3] = 0.05
        t = 30 * 33 + k * 33
        tr.update(t, lm, WORLD[30], SIZE, 120.0)
        if k * 33 < cfg.live.arm_hold_ms - 40:
            assert tr.pose.left is not None
    assert tr.pose.left is None and tr.pose.right is not None
    assert tr.pose.state is LiveState.OK


def test_player_leaves_and_comes_back() -> None:
    tr = LiveTracker(load_config(None))
    events = []
    for i in range(60):
        events += tr.update(i * 33, IMAGE[i], WORLD[i], SIZE, 120.0)
    for i in range(60, 110):
        events += tr.update(i * 33, None, None, SIZE, 120.0)
    assert tr.pose.state is LiveState.NO_PERSON and tr.pose.hint == "NO_PERSON"
    for i in range(110, 140):
        events += tr.update(i * 33, IMAGE[i - 110], WORLD[i - 110], SIZE, 120.0)
    kinds = [e.event for e in events]
    assert kinds.count(EventType.TRACKING_LOST) == 1 and kinds.count(EventType.TRACKING_RESTORED) == 2
    assert tr.pose.state is LiveState.OK


@pytest.mark.parametrize(("brightness", "hint"), [(10.0, "TOO_DARK"), (120.0, "NO_PERSON")])
def test_says_why_nobody_is_seen(brightness: float, hint: str) -> None:
    tr = LiveTracker(load_config(None))
    for i in range(40):
        tr.update(i * 33, None, None, SIZE, brightness)
    assert tr.pose.hint == hint


def test_hands_out_of_view_are_asked_for() -> None:
    tr = LiveTracker(load_config(None))
    lm = IMAGE[5].copy()
    lm[[13, 14, 15, 16], 3] = 0.02
    for i in range(30):
        tr.update(i * 33, lm, WORLD[5], SIZE, 120.0)
    assert tr.pose.state is LiveState.PARTIAL and tr.pose.hint == "SHOW_HANDS"


def test_the_hands_move_the_arms_when_the_elbows_are_cut_off() -> None:
    """A webcam close to the player cuts the elbows off: the arms still follow the hands."""
    tr = LiveTracker(load_config(None))
    got, want, events = {0: [], 1: []}, {0: [], 1: []}, []
    for i in range(len(IMAGE)):
        lm = IMAGE[i].copy()
        lm[[13, 14], 1] = 1.12  # elbows below the picture, as MediaPipe reports them
        lm[[13, 14], 3] = 0.08
        events += [(i / 30, d.event) for d in tr.update(int(i * 1000 / 30), lm, WORLD[i], SIZE, 120.0)]
        if i < 15:
            continue
        for k, arm in enumerate((tr.pose.left, tr.pose.right)):
            assert arm is not None
            assert abs(np.linalg.norm(arm.upper) - 1) < 1e-6 and abs(np.linalg.norm(arm.fore) - 1) < 1e-6
            s, e, w = TRUTH[i][3 * k : 3 * k + 3]
            got[k].append(arm.reach)
            want[k].append((w - s) / (np.linalg.norm(e - s) + np.linalg.norm(w - e)))
    for k in (0, 1):
        a, b = np.array(got[k]), np.array(want[k])
        assert np.corrcoef(a[:, 0], b[:, 0])[0, 1] > 0.9  # sideways
        assert np.corrcoef(a[:, 1], b[:, 1])[0, 1] > 0.9  # up and down
        assert np.median(np.linalg.norm(a - b, axis=1)) < 0.3  # arm lengths
    assert tr.stats["l_hand"] == tr.stats["r_hand"] == tr.stats["person"] == len(IMAGE)
    assert tr.pose.state is LiveState.OK
    # Punches are read only from whole arms; the guard and slips still come.
    kinds = [e for _, e in events]
    assert EventType.LEFT_PUNCH not in kinds and EventType.RIGHT_PUNCH not in kinds
    assert any(abs(t - MARKS["guards"][0][0]) < 0.6 for t, e in events if e is EventType.GUARD_ON)
    assert kinds.count(EventType.DODGE_LEFT) == kinds.count(EventType.DODGE_RIGHT) == 1


def test_the_report_says_why_an_arm_was_not_followed() -> None:
    stats = Counter({"person": 100, "l_elbow": 50, "l_hand": 30, "l_outside": 20, "r_elbow": 100, "hint_SHOW_HANDS": 20})
    line = following_report(stats, 30.0, 29.5, "pose_landmarker_lite, 31 ms per picture")
    assert line.startswith("Report (30 s): 29.5 pictures/s; pose_landmarker_lite, 31 ms per picture; player seen 100%")
    assert "left arm followed 80% (elbow not seen 38%; hand outside the picture 20%, unclear 0%)" in line
    assert "right arm followed 100% (elbow not seen 0%;" in line and line.endswith("messages SHOW_HANDS 20%")
    assert following_report(Counter(), 30.0, 0.0, "") == "Report (30 s): no pictures from the camera"


def test_the_log_reports_how_well_the_player_was_followed(caplog: pytest.LogCaptureFixture) -> None:
    loop, _, _ = make_loop(len(IMAGE))
    with caplog.at_level(logging.INFO, logger="nexora_tracking.live_capture"):
        for _ in range(len(IMAGE)):
            loop.step()
        loop.final_report()
    lines = [r.getMessage() for r in caplog.records if r.getMessage().startswith("Report (")]
    assert len(lines) == 2  # after 10 s, then the rest at the end
    assert lines[0].startswith("Report (10 s)") and "left arm followed 100%" in lines[0] and "right arm followed 100%" in lines[0]


def test_an_estimator_glitch_is_not_a_punch() -> None:
    pr = PunchReader(load_config(None).live)
    bent = ArmPose(unit(np.array([0.1, -0.8, 0.4])), unit(np.array([0.1, 0.9, 0.2])), 1.0)
    out = ArmPose(np.array([0.0, 0.0, 1.0]), np.array([0.0, 0.0, 1.0]), 1.0)
    for i in range(10):
        assert pr.update(i * 33, {"l": bent, "r": bent}) == []
    assert pr.update(10 * 33 + 5, {"l": out, "r": bent}) == []  # 38 ms: 20+ arm lengths a second


class Pictures:
    """A fake source: the film's frame numbers, then nothing."""

    def __init__(self, clock: FakeClock, frames: int, hint: str = "") -> None:
        self.clock, self.n, self.frames = clock, 0, frames
        self.camera, self.hint = 0, ""
        self._later = hint

    def start(self) -> None: ...
    def stop(self) -> None: ...
    def note_person(self, present: bool) -> None: ...

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        self.clock.advance(33)
        if self.n >= self.frames:
            self.hint, self.camera = self._later, -1
            return None
        self.n += 1
        return CapturedFrame(np.full((48, 64, 3), 120, np.uint8), self.clock.now_ms(), self.n)


class Film:
    def __init__(self) -> None:
        self.i = -1

    def detect(self, image, timestamp_ms):
        self.i += 1
        return IMAGE[self.i], WORLD[self.i]

    def close(self) -> None: ...


def make_loop(frames: int, hint: str = ""):
    cfg, clock = load_config(None), FakeClock(0)
    ev, po = MemorySink(), MemorySink()
    emitter = EventEmitter(ev, clock, Source.WEBCAM, min_confidence=cfg.events.min_confidence)
    loop = LiveLoop(cfg, Pictures(clock, frames, hint), Film(), LiveTracker(cfg), emitter, PoseSender(po, clock, emitter.session_id), clock)
    return loop, ev, po


def test_loop_sends_events_and_poses_the_game_accepts() -> None:
    loop, ev, po = make_loop(len(IMAGE))
    for _ in range(len(IMAGE)):
        loop.step()
    assert all(validate_datagram(p).ok for p in ev.payloads)
    names = [json.loads(p)["event"] for p in ev.payloads]
    assert names.count("LEFT_PUNCH") == 3 and names.count("RIGHT_PUNCH") == 3
    assert len(po.payloads) >= len(IMAGE)
    for p in po.payloads:
        d = json.loads(p)
        assert len(p) <= 1024 and d["k"] == "pose" and d["v"] == 1
        for k in ("al", "ar"):
            if k in d:
                assert len(d[k]) == 7 and abs(np.linalg.norm(d[k][:3]) - 1) < 0.02
    seqs = [json.loads(p)["seq"] for p in po.payloads]
    assert seqs == sorted(set(seqs))


def test_unplugged_camera_is_reported_and_the_link_stays_up() -> None:
    loop, ev, po = make_loop(40, hint="NO_CAMERA")
    for _ in range(140):
        loop.step()
    last = json.loads(po.payloads[-1])
    assert last["st"] == "no_camera" and last["hint"] == "NO_CAMERA" and "al" not in last
    assert [json.loads(p)["event"] for p in ev.payloads].count("TRACKING_LOST") == 1
    assert json.loads(ev.payloads[-1])["event"] == "HEARTBEAT"


def test_pose_is_never_sent_with_nan() -> None:
    tr = LiveTracker(load_config(None))
    for i in range(20):
        tr.update(i * 33, IMAGE[i], WORLD[i], SIZE, 120.0)
    tr.pose.head = (float("nan"), 0.0, 0.0)
    with pytest.raises(ValueError):
        encode(tr.pose, session_id="abcdefgh", seq=0, now_ms=0, camera=0, fps=30.0)
    sink, clock = MemorySink(), FakeClock(0)
    PoseSender(sink, clock, "abcdefgh").send(tr.pose, 0, 30.0)
    assert sink.payloads == []
