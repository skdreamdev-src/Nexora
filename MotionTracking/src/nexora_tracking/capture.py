"""Live webcam capture: OpenCV camera -> MediaPipe PoseLandmarker -> pipeline -> UDP.

Isolation: ``cv2`` and ``mediapipe`` are imported lazily inside the classes that
need them, so importing this module (or running the test suite) never loads
mediapipe or opens a camera. :class:`CaptureLoop` takes its frame source and
pose estimator by injection, so its control flow (camera unavailable,
disconnect, reconnect, heartbeats) is testable with fakes.

Threading: the camera is read on a background thread (camera open/reconnect
can block for seconds on Windows). The main loop polls for the newest frame
with a short timeout and calls ``pipeline.tick()`` every iteration, so
heartbeats and TRACKING_LOST keep flowing even when the camera is gone. UDP
sends are non-blocking (see transport.py).

NOTE: this module has NOT been exercised against a physical webcam; it was
developed on a machine without one. Only the injected-fake control flow is
covered by tests.
"""

from __future__ import annotations

import logging
import math
import sys
import threading
from collections.abc import Callable
from dataclasses import dataclass
from enum import StrEnum
from pathlib import Path
from typing import Any, Protocol

import numpy as np

from .clock import Clock, MonotonicClock
from .config import CameraConfig, Config
from .landmarks import NUM_LANDMARKS, SKELETON_EDGES, FloatArray, RawFrame
from .pipeline import PipelineState, PipelineStatus, TrackingPipeline
from .transport import RateLimitedLog

log = logging.getLogger(__name__)


class CaptureError(RuntimeError):
    """Fatal setup problem (missing model, mediapipe not installed)."""


class CameraStatus(StrEnum):
    STARTING = "starting"
    OK = "ok"
    UNAVAILABLE = "unavailable"
    DISCONNECTED = "disconnected"
    STOPPED = "stopped"


@dataclass(frozen=True, slots=True)
class CapturedFrame:
    image: Any  # numpy BGR uint8 (H, W, 3)
    timestamp_ms: int  # capture time on the shared monotonic clock
    index: int


class FrameSource(Protocol):
    @property
    def status(self) -> CameraStatus: ...

    @property
    def status_detail(self) -> str: ...

    def start(self) -> None: ...

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        """Newest frame with ``index > after_index``, waiting up to ``timeout_s``."""
        ...

    def stop(self) -> None: ...


class PoseEstimator(Protocol):
    def detect(self, image_bgr: Any, timestamp_ms: int) -> FloatArray | None:
        """Return (33, 4) MediaPipe image landmarks (x, y, z, visibility) or None."""
        ...

    def close(self) -> None: ...


# --------------------------------------------------------------------------- #
# OpenCV camera (background thread)
# --------------------------------------------------------------------------- #


class OpenCVCamera:
    """Threaded OpenCV camera reader with automatic reconnect."""

    MAX_CONSECUTIVE_READ_FAILURES = 10

    def __init__(self, cfg: CameraConfig, clock: MonotonicClock, index: int | None = None) -> None:
        self._cfg = cfg
        self._clock = clock
        self._index = cfg.index if index is None else index
        self._lock = threading.Condition()
        self._frame: CapturedFrame | None = None
        self._counter = 0
        self._status = CameraStatus.STARTING
        self._detail = ""
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

    @property
    def status(self) -> CameraStatus:
        return self._status

    @property
    def status_detail(self) -> str:
        return self._detail

    def _set_status(self, status: CameraStatus, detail: str) -> None:
        if status is not self._status or detail != self._detail:
            level = logging.INFO if status is CameraStatus.OK else logging.WARNING
            log.log(level, "Camera %d: %s%s", self._index, status.value, f" - {detail}" if detail else "")
        self._status = status
        self._detail = detail

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="camera-reader", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=3.0)
        self._status = CameraStatus.STOPPED

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        with self._lock:
            if self._frame is None or self._frame.index <= after_index:
                self._lock.wait(timeout=timeout_s)
            f = self._frame
            return f if f is not None and f.index > after_index else None

    def _backends(self) -> list[int]:
        import cv2

        b = self._cfg.backend
        if b == "dshow":
            return [cv2.CAP_DSHOW]
        if b == "msmf":
            return [cv2.CAP_MSMF]
        if b == "any":
            return [cv2.CAP_ANY]
        return [cv2.CAP_DSHOW, cv2.CAP_MSMF] if sys.platform == "win32" else [cv2.CAP_ANY]

    def _open(self) -> Any | None:
        import cv2

        for api in self._backends():
            cap = cv2.VideoCapture(self._index, api)
            if cap is not None and cap.isOpened():
                cap.set(cv2.CAP_PROP_FRAME_WIDTH, self._cfg.width)
                cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self._cfg.height)
                cap.set(cv2.CAP_PROP_FPS, self._cfg.fps)
                cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)  # prefer fresh frames (not all backends honour it)
                ok, _ = cap.read()
                if ok:
                    w = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH))
                    h = int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
                    fps = cap.get(cv2.CAP_PROP_FPS)
                    self._set_status(CameraStatus.OK, f"{w}x{h} @ {fps:.0f} fps (backend {cap.getBackendName()})")
                    return cap
                cap.release()
            elif cap is not None:
                cap.release()
        return None

    def _run(self) -> None:
        import time

        cap = None
        failures = 0
        retry_s = self._cfg.reconnect_interval_ms / 1000.0
        while not self._stop.is_set():
            if cap is None:
                cap = self._open()
                if cap is None:
                    was = self._status
                    status = CameraStatus.DISCONNECTED if was is CameraStatus.DISCONNECTED else CameraStatus.UNAVAILABLE
                    self._set_status(status, f"cannot open camera index {self._index}; retrying every {retry_s:.1f} s")
                    self._stop.wait(retry_s)
                    continue
                failures = 0
            ok = cap.grab()
            t_ns = time.monotonic_ns()
            if ok:
                ok, image = cap.retrieve()
            if not ok:
                failures += 1
                if failures >= self.MAX_CONSECUTIVE_READ_FAILURES:
                    self._set_status(CameraStatus.DISCONNECTED, "frame reads failing; reconnecting")
                    cap.release()
                    cap = None
                    self._stop.wait(retry_s)
                else:
                    self._stop.wait(0.01)
                continue
            failures = 0
            with self._lock:
                self._counter += 1
                self._frame = CapturedFrame(image, self._clock.ms_from_monotonic_ns(t_ns), self._counter)
                self._lock.notify_all()
        if cap is not None:
            cap.release()


# --------------------------------------------------------------------------- #
# MediaPipe pose estimator (Tasks API, mediapipe >= 0.10 / 1.x)
# --------------------------------------------------------------------------- #


def _to_probability(v: float | None) -> float:
    """MediaPipe documents visibility as either a probability or a logit,
    depending on the model; map logits through a sigmoid."""
    if v is None:
        return 1.0
    if 0.0 <= v <= 1.0:
        return float(v)
    return 1.0 / (1.0 + math.exp(-max(-50.0, min(50.0, v))))


class MediaPipePoseEstimator:
    """PoseLandmarker in VIDEO running mode (synchronous, one pose)."""

    def __init__(self, model_path: Path, cfg: CameraConfig) -> None:
        try:
            import mediapipe as mp
            from mediapipe.tasks.python import BaseOptions
            from mediapipe.tasks.python.vision import PoseLandmarker, PoseLandmarkerOptions, RunningMode
        except ImportError as exc:  # pragma: no cover - depends on install
            raise CaptureError(
                f"mediapipe is not importable ({exc}). Install runtime deps: pip install -r requirements.txt"
            ) from exc
        if not model_path.is_file():
            raise CaptureError(
                f"Pose model not found at {model_path}. Download it with: python scripts/download_model.py"
            )
        self._mp = mp
        options = PoseLandmarkerOptions(
            base_options=BaseOptions(model_asset_path=str(model_path)),
            running_mode=RunningMode.VIDEO,
            num_poses=1,
            min_pose_detection_confidence=cfg.min_pose_detection_confidence,
            min_pose_presence_confidence=cfg.min_pose_presence_confidence,
            min_tracking_confidence=cfg.min_tracking_confidence,
            output_segmentation_masks=False,
        )
        self._landmarker = PoseLandmarker.create_from_options(options)
        self._last_ts = -1

    def detect(self, image_bgr: Any, timestamp_ms: int) -> FloatArray | None:
        import cv2

        rgb = np.ascontiguousarray(cv2.cvtColor(image_bgr, cv2.COLOR_BGR2RGB))
        ts = max(int(timestamp_ms), self._last_ts + 1)  # VIDEO mode needs strictly increasing ts
        self._last_ts = ts
        image = self._mp.Image(image_format=self._mp.ImageFormat.SRGB, data=rgb)
        result = self._landmarker.detect_for_video(image, ts)
        if not result.pose_landmarks:
            return None
        pose = result.pose_landmarks[0]
        if len(pose) != NUM_LANDMARKS:
            return None
        return np.array(
            [[lm.x or 0.0, lm.y or 0.0, lm.z or 0.0, _to_probability(lm.visibility)] for lm in pose],
            dtype=np.float64,
        )

    def close(self) -> None:
        self._landmarker.close()


# --------------------------------------------------------------------------- #
# Preview window (debug display, doc 09)
# --------------------------------------------------------------------------- #


class PreviewWindow:
    """Mirrored preview with landmarks and debug text. Processing stays unmirrored."""

    def __init__(self, title: str = "Nexora Tracking (q/Esc quit, c recalibrate)") -> None:
        import cv2

        self._cv2 = cv2
        self._title = title
        cv2.namedWindow(title, cv2.WINDOW_NORMAL)

    def show(
        self,
        image: Any | None,
        landmarks: FloatArray | None,
        status: PipelineStatus,
        camera: tuple[CameraStatus, str],
        fps: float,
        session_id: str,
        debug: dict[str, Any] | None,
    ) -> int:
        cv2 = self._cv2
        if image is None:
            canvas = np.zeros((480, 640, 3), dtype=np.uint8)
        else:
            canvas = cv2.flip(image, 1)  # mirror for the player's comfort only
        h, w = canvas.shape[:2]
        if landmarks is not None and image is not None:
            pts = [(int((1.0 - x) * w), int(y * h), v) for x, y, _z, v in landmarks]
            for a, b in SKELETON_EDGES:
                if pts[a][2] > 0.5 and pts[b][2] > 0.5:
                    cv2.line(canvas, pts[a][:2], pts[b][:2], (0, 200, 255), 2)
            for x, y, v in pts[:25]:
                if v > 0.5:
                    cv2.circle(canvas, (x, y), 3, (0, 255, 0), -1)
        lines = self._status_lines(status, camera, fps, session_id, debug)
        for i, (text, color) in enumerate(lines):
            y = 22 + 20 * i
            cv2.putText(canvas, text, (10, y), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 0, 0), 3, cv2.LINE_AA)
            cv2.putText(canvas, text, (10, y), cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 1, cv2.LINE_AA)
        cv2.imshow(self._title, canvas)
        return cv2.waitKey(1) & 0xFF

    @staticmethod
    def _status_lines(
        status: PipelineStatus,
        camera: tuple[CameraStatus, str],
        fps: float,
        session_id: str,
        debug: dict[str, Any] | None,
    ) -> list[tuple[str, tuple[int, int, int]]]:
        white, green, red, yellow = (255, 255, 255), (80, 255, 80), (80, 80, 255), (0, 220, 255)
        cam_status, cam_detail = camera
        lines = [(f"Camera: {cam_status.value} {cam_detail}  proc {fps:.1f} fps", green if cam_status is CameraStatus.OK else red)]
        if status.state is PipelineState.READY:
            lines.append(("Calibration: OK", green))
        elif status.state is PipelineState.CALIBRATION_FAILED and status.last_calibration_attempt is not None:
            a = status.last_calibration_attempt
            lines.append((f"Calibration FAILED [{a.failure_reason}] - retrying", red))
            lines.append((a.message[:90], red))
        else:
            lines.append((f"Calibrating... hold ready stance {100 * status.calibration_progress:.0f}%", yellow))
        lines.append(
            (f"Tracking: {'OK' if status.tracked else 'LOST'} (torso vis {status.torso_visibility:.2f})", green if status.tracked else red)
        )
        act = status.last_action
        if act is not None:
            lines.append((f"Last event: {act.event.value} conf {act.confidence:.2f} t={act.timestamp_ms} ms seq={act.seq}", white))
            if act.capture_latency_ms is not None:
                lines.append((f"Latency capture->send: {act.capture_latency_ms} ms", white))
        if debug:
            lines.append(
                (
                    f"punch L {debug['left_punch_conf']:.2f} R {debug['right_punch_conf']:.2f} | "
                    f"guard {'ON' if debug['guard'] else 'off'} | dodge shift {debug['dodge_shift']:+.2f}",
                    white,
                )
            )
        lines.append((f"session {session_id}", white))
        return lines

    def close(self) -> None:
        self._cv2.destroyWindow(self._title)


# --------------------------------------------------------------------------- #
# Main loop
# --------------------------------------------------------------------------- #


def image_brightness(image: Any) -> float:
    """Approximate mean luma (0-255) from a subsampled BGR image."""
    sub = np.asarray(image)[::8, ::8]
    if sub.ndim == 3 and sub.shape[2] >= 3:
        return float(0.114 * sub[..., 0].mean() + 0.587 * sub[..., 1].mean() + 0.299 * sub[..., 2].mean())
    return float(sub.mean())


class CaptureLoop:
    def __init__(
        self,
        source: FrameSource,
        estimator: PoseEstimator,
        pipeline: TrackingPipeline,
        clock: Clock,
        *,
        session_id: str = "",
        preview: PreviewWindow | None = None,
        poll_timeout_s: float = 0.02,
        mirrored_input: bool = False,
    ) -> None:
        self._mirrored_input = mirrored_input
        self._source = source
        self._estimator = estimator
        self._pipeline = pipeline
        self._clock = clock
        self._session_id = session_id
        self._preview = preview
        self._poll = poll_timeout_s
        self._last_index = 0
        self._last_image: Any | None = None
        self._last_landmarks: FloatArray | None = None
        self._fps = 0.0
        self._last_proc_ms: int | None = None
        self._rl = RateLimitedLog(log, clock)
        self.frames_processed = 0

    def step(self) -> bool:
        """One iteration. Returns False when the user asked to quit."""
        frame = self._source.latest(self._last_index, self._poll)
        if frame is not None:
            self._last_index = frame.index
            self._process(frame)
        self._pipeline.tick()
        if self._preview is not None:
            show_img = self._last_image if self._source.status is CameraStatus.OK else None
            classifier = self._pipeline.classifier
            key = self._preview.show(
                show_img,
                self._last_landmarks,
                self._pipeline.status(),
                (self._source.status, self._source.status_detail),
                self._fps,
                self._session_id,
                None if classifier is None else classifier.debug_state(),
            )
            if key in (ord("q"), 27):
                return False
            if key == ord("c"):
                self._pipeline.recalibrate()
        return True

    def _process(self, frame: CapturedFrame) -> None:
        image = frame.image
        if self._mirrored_input:
            # Undo a driver-side selfie mirror so MediaPipe's LEFT/RIGHT are the
            # player's anatomical sides. (The preview re-mirrors for display.)
            image = np.ascontiguousarray(image[:, ::-1])
        h, w = image.shape[:2]
        try:
            landmarks = self._estimator.detect(image, frame.timestamp_ms)
        except Exception as exc:  # never let the estimator kill the loop
            self._rl.warning("pose", "Pose estimation failed: %r", exc)
            landmarks = None
        self._last_image = image
        self._last_landmarks = landmarks
        raw = RawFrame(frame.timestamp_ms, landmarks, (w, h), image_brightness(image))
        self._pipeline.process(raw)
        self.frames_processed += 1
        now = self._clock.now_ms()
        if self._last_proc_ms is not None and now > self._last_proc_ms:
            inst = 1000.0 / (now - self._last_proc_ms)
            self._fps = inst if self._fps == 0 else 0.9 * self._fps + 0.1 * inst
        self._last_proc_ms = now

    def run(self, should_stop: Callable[[], bool] = lambda: False) -> None:
        self._source.start()
        try:
            while not should_stop() and self.step():
                pass
        finally:
            self._source.stop()
            self._estimator.close()
            if self._preview is not None:
                self._preview.close()


def run_live(
    config: Config,
    *,
    camera_index: int | None,
    preview: bool,
    model_path: Path,
    save_calibration: Path | None = None,
    duration_s: float | None = None,
) -> int:
    """Entry point for ``python -m nexora_tracking run``. Returns a process exit code."""
    from .protocol import Source
    from .transport import EventEmitter, UdpSender

    clock = MonotonicClock()
    try:
        estimator = MediaPipePoseEstimator(model_path, config.camera)
    except CaptureError as exc:
        log.error("%s", exc)
        return 2
    sender = UdpSender(config.transport.host, config.transport.port, clock)
    emitter = EventEmitter(
        sender,
        clock,
        Source.WEBCAM,
        min_confidence=config.events.min_confidence,
        heartbeat_interval_ms=config.transport.heartbeat_interval_ms,
        max_messages_per_second=config.transport.max_messages_per_second,
    )
    pipeline = TrackingPipeline(config, emitter, clock)
    if save_calibration is not None:
        def _save(msg: Any) -> None:
            if msg.event.value == "CALIBRATED" and pipeline.calibration is not None:
                pipeline.calibration.save(save_calibration)
                log.info("Calibration saved to %s", save_calibration)

        emitter.add_listener(_save)
    source = OpenCVCamera(config.camera, clock, camera_index)
    window = None
    if preview:
        try:
            window = PreviewWindow()
        except Exception as exc:  # e.g. headless OpenCV build or no display
            log.error("Cannot open preview window (%s); continuing without preview", exc)
    log.info(
        "Sending events to udp://%s:%d (session %s). Stand facing the camera in a ready stance to calibrate.",
        *sender.address,
        emitter.session_id,
    )
    loop = CaptureLoop(
        source,
        estimator,
        pipeline,
        clock,
        session_id=emitter.session_id,
        preview=window,
        mirrored_input=config.camera.mirrored_input,
    )
    deadline_ms = None if duration_s is None else int(duration_s * 1000)
    try:
        loop.run(should_stop=lambda: deadline_ms is not None and clock.now_ms() >= deadline_ms)
    except KeyboardInterrupt:
        log.info("Stopping (Ctrl+C)")
    finally:
        log.info("Emitter stats: %s; UDP: %s", emitter.stats, sender.stats)
        emitter.close()
    return 0
