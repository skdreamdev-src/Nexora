"""Capture-loop control flow with a fake camera and fake pose estimator.

No camera is opened and mediapipe is never imported: the loop only sees the
FrameSource / PoseEstimator protocols.
"""

from __future__ import annotations

import json
import logging
import os
import subprocess
import sys
from collections.abc import Iterator

import numpy as np
import pytest

from conftest import PROJECT_ROOT
from nexora_tracking.capture import CameraStatus, CapturedFrame, CaptureLoop, image_brightness
from nexora_tracking.clock import FakeClock
from nexora_tracking.config import Config
from nexora_tracking.pipeline import TrackingPipeline
from nexora_tracking.protocol import Source
from nexora_tracking.synthetic import Scenario, generate_frames
from nexora_tracking.transport import EventEmitter, MemorySink

FRAME_MS = 33


class FakeCamera:
    """Scripted camera: a list of (status, deliver_frame) phases with durations."""

    def __init__(self, clock: FakeClock, phases: list[tuple[CameraStatus, int]]) -> None:
        self._clock = clock
        self._phases = phases
        self._start = clock.now_ms()
        self._index = 0
        self.started = self.stopped = False
        self._image = np.full((48, 64, 3), 120, dtype=np.uint8)
        self._image[:, :32] = 30  # asymmetric: lets us detect flipping

    def _phase(self) -> CameraStatus:
        t = self._clock.now_ms() - self._start
        for status, dur in self._phases:
            if t < dur:
                return status
            t -= dur
        return CameraStatus.STOPPED

    @property
    def status(self) -> CameraStatus:
        return self._phase()

    @property
    def status_detail(self) -> str:
        return ""

    def start(self) -> None:
        self.started = True

    def stop(self) -> None:
        self.stopped = True

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        self._clock.advance(FRAME_MS)  # "waiting" for the next frame
        if self._phase() is not CameraStatus.OK:
            return None
        self._index += 1
        return CapturedFrame(self._image, self._clock.now_ms(), self._index)


class SyntheticEstimator:
    """Returns synthetic landmarks (ready stance) regardless of image content."""

    def __init__(self, fail_every: int = 0) -> None:
        self._frames: Iterator = iter(())
        self.calls = 0
        self.fail_every = fail_every
        self.last_image: np.ndarray | None = None
        self.closed = False

    def detect(self, image_bgr: np.ndarray, timestamp_ms: int):
        self.calls += 1
        self.last_image = image_bgr
        if self.fail_every and self.calls % self.fail_every == 0:
            raise RuntimeError("estimator hiccup")
        try:
            f = next(self._frames)
        except StopIteration:
            self._frames = iter(generate_frames(Scenario("n", 60_000, seed=self.calls)))
            f = next(self._frames)
        return f.landmarks

    def close(self) -> None:
        self.closed = True


def build(phases: list[tuple[CameraStatus, int]], estimator: SyntheticEstimator | None = None, **loop_kw: object):
    clock = FakeClock(0)
    sink = MemorySink()
    emitter = EventEmitter(sink, clock, Source.WEBCAM)
    pipeline = TrackingPipeline(Config(), emitter, clock)
    cam = FakeCamera(clock, phases)
    est = estimator or SyntheticEstimator()
    loop = CaptureLoop(cam, est, pipeline, clock, **loop_kw)  # type: ignore[arg-type]
    return clock, sink, cam, est, loop


def events(sink: MemorySink) -> list[dict]:
    return [json.loads(p) for p in sink.payloads]


def test_camera_unavailable_then_connects_then_disconnects() -> None:
    clock, sink, cam, est, loop = build(
        [
            (CameraStatus.UNAVAILABLE, 3000),
            (CameraStatus.OK, 4000),
            (CameraStatus.DISCONNECTED, 2000),
        ]
    )
    total_ms = 9000
    loop.run(should_stop=lambda: clock.now_ms() >= total_ms)
    assert cam.started and cam.stopped and est.closed
    msgs = events(sink)
    names = [m["event"] for m in msgs if m["event"] != "HEARTBEAT"]
    assert names == ["TRACKING_LOST", "TRACKING_RESTORED", "CALIBRATED", "TRACKING_LOST"]
    lost1 = next(m for m in msgs if m["event"] == "TRACKING_LOST")
    assert 500 < lost1["timestamp_ms"] <= 500 + 300 + 2 * FRAME_MS  # frame timeout + lost_after
    hb = [m["timestamp_ms"] for m in msgs if m["event"] == "HEARTBEAT"]
    assert len(hb) == total_ms // 500  # heartbeats never stop, camera or not
    assert all(b - a <= 500 + FRAME_MS for a, b in zip(hb, hb[1:]))
    webcam_events = [m for m in msgs if m["event"] in ("CALIBRATED",)]
    assert all("capture_latency_ms" in m for m in webcam_events)
    assert {m["source"] for m in msgs} == {"webcam"}


def test_estimator_exceptions_do_not_stop_the_loop(caplog: pytest.LogCaptureFixture) -> None:
    clock, sink, cam, est, loop = build([(CameraStatus.OK, 6000)], SyntheticEstimator(fail_every=7))
    with caplog.at_level(logging.WARNING, logger="nexora_tracking.capture"):
        loop.run(should_stop=lambda: clock.now_ms() >= 6000)
    assert loop.frames_processed > 150
    assert any("Pose estimation failed" in r.getMessage() for r in caplog.records)
    assert "CALIBRATED" in [m["event"] for m in events(sink)]


def test_mirrored_input_flag_unflips_frames_before_estimation() -> None:
    clock, _, _, est, loop = build([(CameraStatus.OK, 1000)], mirrored_input=True)
    loop.step()
    assert est.last_image is not None
    assert est.last_image[0, 0, 0] == 120 and est.last_image[0, -1, 0] == 30
    clock, _, _, est, loop = build([(CameraStatus.OK, 1000)])
    loop.step()
    assert est.last_image is not None
    assert est.last_image[0, 0, 0] == 30


def test_image_brightness() -> None:
    assert image_brightness(np.full((40, 40, 3), 200, np.uint8)) == pytest.approx(200, abs=0.5)
    assert image_brightness(np.zeros((40, 40), np.uint8)) == 0.0


def test_importing_package_and_cli_does_not_load_mediapipe_or_cv2() -> None:
    code = (
        "import sys, nexora_tracking.cli, nexora_tracking.capture, nexora_tracking.runner;"
        "print(int('mediapipe' in sys.modules), int('cv2' in sys.modules))"
    )
    out = subprocess.run(
        [sys.executable, "-c", code],
        capture_output=True,
        text=True,
        timeout=60,
        cwd=PROJECT_ROOT,
        env={**os.environ, "PYTHONPATH": str(PROJECT_ROOT / "src")},
    )
    assert out.returncode == 0, out.stderr
    assert out.stdout.split() == ["0", "0"]


def test_test_session_never_imported_mediapipe() -> None:
    assert "mediapipe" not in sys.modules
