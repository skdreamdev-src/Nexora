"""Live play: camera -> MediaPipe pose -> LiveTracker -> events and pose stream.

``cv2`` and ``mediapipe`` are imported lazily. The loop takes its frame source and estimator by
injection, so it is tested with fakes and with a video file through the same code the webcam uses.

* Camera: tries every camera number (and both Windows camera systems) and takes the first that shows
  a real picture; a black one (a virtual camera, a closed shutter) is only used if nothing else is
  there. Re-opens after unplugging; with several working cameras it moves on when the current one
  has shown nobody for a while.
* Pose model: "full"; if one picture takes too long on this PC it switches to "lite" by itself.
* The game is told the state 5 times a second even when nothing works, so it can show why.
"""

from __future__ import annotations

import logging
import os
import sys
import threading
import time
from collections import Counter, deque
from collections.abc import Callable
from pathlib import Path
from typing import Any, Protocol

import numpy as np

from .capture import CapturedFrame, CaptureError, _to_probability, image_brightness
from .classifier import Detection
from .clock import Clock, MonotonicClock
from .config import CameraConfig, Config
from .landmarks import NUM_LANDMARKS, FloatArray
from .live import LiveState, LiveTracker
from .pose_stream import PoseSender
from .protocol import TrackerState
from .transport import EventEmitter, RateLimitedLog

log = logging.getLogger(__name__)

MAX_CAMERAS = 6
BLACK_STD = 4.0        # grey-level spread below this is not a picture of anything
NOBODY_SWITCH_S = 12.0  # several cameras work: try the next one after this long without a person


class LiveSource(Protocol):
    """Newest-frame source. ``hint`` explains why there is no picture."""

    camera: int
    hint: str

    def start(self) -> None: ...
    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None: ...
    def note_person(self, present: bool) -> None: ...
    def stop(self) -> None: ...


class LiveEstimator(Protocol):
    def detect(self, image_bgr: Any, timestamp_ms: int) -> tuple[FloatArray, FloatArray] | None:
        """((33,4) image landmarks, (33,3) world landmarks) or None."""
        ...

    def close(self) -> None: ...


# --------------------------------------------------------------------------- camera


def _cv2() -> Any:
    os.environ.setdefault("OPENCV_VIDEOIO_MSMF_ENABLE_HW_TRANSFORMS", "0")  # else opening can take 30 s
    import cv2

    try:
        cv2.setLogLevel(2)  # errors only: probing absent cameras is normal
    except Exception:
        pass
    return cv2


class AutoCamera:
    """Camera reader on its own thread (opening a camera can block for seconds)."""

    def __init__(self, cfg: CameraConfig, clock: MonotonicClock, index: int | None = None) -> None:
        self._cfg = cfg
        self._clock = clock
        wanted = cfg.index if index is None else index
        self._only = wanted if wanted >= 0 else None
        self._lock = threading.Condition()
        self._frame: CapturedFrame | None = None
        self._counter = 0
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._last_person = time.monotonic()
        self._skip: int | None = None
        self.camera = -1
        self.hint = ""

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="camera-reader", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=3.0)

    def note_person(self, present: bool) -> None:
        if present:
            self._last_person = time.monotonic()

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        with self._lock:
            if self._frame is None or self._frame.index <= after_index:
                self._lock.wait(timeout=timeout_s)
            f = self._frame
            return f if f is not None and f.index > after_index else None

    # -- camera thread ------------------------------------------------------

    def _apis(self) -> list[tuple[str, int]]:
        cv2 = _cv2()
        table = {"dshow": [("DirectShow", cv2.CAP_DSHOW)], "msmf": [("Media Foundation", cv2.CAP_MSMF)], "any": [("any", cv2.CAP_ANY)]}
        if self._cfg.backend in table:
            return table[self._cfg.backend]
        return table["dshow"] + table["msmf"] if sys.platform == "win32" else table["any"]

    def _try(self, index: int, api: int) -> tuple[Any, float] | None:
        """Opens one camera and returns it with its picture's grey-level spread."""
        cv2 = _cv2()
        cap = cv2.VideoCapture(index, api)
        if cap is None or not cap.isOpened():
            if cap is not None:
                cap.release()
            return None
        cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))  # many cameras only reach 30 fps compressed
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, self._cfg.width)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self._cfg.height)
        cap.set(cv2.CAP_PROP_FPS, self._cfg.fps)
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        best = -1.0
        end = time.monotonic() + 2.0  # cameras need a moment for exposure: black at first is normal
        while time.monotonic() < end and not self._stop.is_set():
            ok, image = cap.read()
            if not ok or image is None or image.size == 0:
                time.sleep(0.05)
                continue
            best = max(best, float(np.std(image[::8, ::8])))
            if best > 4 * BLACK_STD:
                break
        if best < 0:
            cap.release()
            return None
        return cap, best

    def _open(self) -> Any | None:
        indexes = [self._only] if self._only is not None else list(range(MAX_CAMERAS))
        if self._skip is not None and len(indexes) > 1:
            k = indexes.index(self._skip) + 1 if self._skip in indexes else 0
            indexes = indexes[k:] + indexes[:k]
        dull: tuple[Any, int] | None = None
        for name, api in self._apis():
            for i in indexes:
                if self._stop.is_set():
                    break
                got = self._try(i, api)
                if got is None:
                    continue
                cap, spread = got
                if spread >= BLACK_STD:
                    if dull is not None:
                        dull[0].release()
                    self.camera, self.hint = i, ""
                    log.info("Camera %d open (%s, picture spread %.0f)", i, name, spread)
                    return cap
                log.info("Camera %d (%s) shows a black picture", i, name)
                if dull is None:
                    dull = (cap, i)
                else:
                    cap.release()
            if dull is not None:
                break
        if dull is not None:
            self.camera, self.hint = dull[1], "CAMERA_BLACK"
            return dull[0]
        self.camera, self.hint = -1, "NO_CAMERA"
        return None

    def _run(self) -> None:
        cap = None
        failures = 0
        opened_at = 0.0
        told = ""
        retry_s = self._cfg.reconnect_interval_ms / 1000.0
        while not self._stop.is_set():
            if cap is None:
                cap = self._open()
                if self.hint != told:
                    told = self.hint
                    if told:
                        log.warning("Camera: %s (checking again every %.0f s)", told, retry_s)
                if cap is None:
                    self._stop.wait(retry_s)
                    continue
                failures, opened_at = 0, time.monotonic()
                self._last_person = opened_at
            ok, image = cap.read()
            t_ns = time.monotonic_ns()
            now = time.monotonic()
            if not ok or image is None or image.size == 0:
                failures += 1
                if failures >= 10:
                    log.warning("Camera %d stopped delivering pictures; opening it again", self.camera)
                    cap.release()
                    cap = None
                    self.camera, self.hint = -1, "NO_CAMERA"
                else:
                    self._stop.wait(0.02)
                continue
            failures = 0
            dull_now = self.hint == "CAMERA_BLACK"
            if dull_now and float(np.std(image[::8, ::8])) >= BLACK_STD:
                self.hint = ""
            with self._lock:
                self._counter += 1
                self._frame = CapturedFrame(image, self._clock.ms_from_monotonic_ns(t_ns), self._counter)
                self._lock.notify_all()
            if self._only is None and now - max(opened_at, self._last_person) > NOBODY_SWITCH_S:
                # Maybe the player stands in front of another camera.
                current = self.camera
                cap.release()
                self._skip = current
                cap = self._open()
                opened_at = now
                self._last_person = now
                if cap is not None and self.camera != current:
                    log.info("Nobody in view of camera %d: trying camera %d", current, self.camera)
        if cap is not None:
            cap.release()


class VideoSource:
    """A video file (or a folder of numbered pictures) played in real time as if it were the camera."""

    def __init__(self, path: Path, clock: MonotonicClock, fps: float = 0.0, loop: bool = True, start_delay_s: float = 0.0) -> None:
        self._path, self._clock, self._loop, self._delay = path, clock, loop, start_delay_s
        self._fps = fps
        self._lock = threading.Condition()
        self._frame: CapturedFrame | None = None
        self._counter = 0
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self.camera = 0
        self.hint = ""
        self.plays = 0
        self.start_ms: int | None = None

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="video-reader", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=3.0)

    def note_person(self, present: bool) -> None:
        pass

    def latest(self, after_index: int, timeout_s: float) -> CapturedFrame | None:
        with self._lock:
            if self._frame is None or self._frame.index <= after_index:
                self._lock.wait(timeout=timeout_s)
            f = self._frame
            return f if f is not None and f.index > after_index else None

    def _run(self) -> None:
        cv2 = _cv2()
        self._stop.wait(self._delay)
        while not self._stop.is_set():
            pictures = sorted(self._path.glob("*.jpg")) if self._path.is_dir() else None
            cap = None if pictures is not None else cv2.VideoCapture(str(self._path))
            fps = self._fps or (float(cap.get(cv2.CAP_PROP_FPS)) if cap is not None else 0.0) or 30.0
            t0 = time.monotonic()
            if self.start_ms is None:
                self.start_ms = self._clock.now_ms()
                log.info("VIDEO start t=%d", self.start_ms)
            i = 0
            while not self._stop.is_set():
                due = t0 + i / fps
                late = time.monotonic() - due
                if cap is not None:
                    if late > 1.0 / fps:  # keep real time: skip pictures we cannot show
                        if not cap.grab():
                            break
                        i += 1
                        continue
                    ok, image = cap.read()
                    if not ok:
                        break
                else:
                    if late > 1.0 / fps:
                        i += 1
                    if i >= len(pictures):  # type: ignore[arg-type]
                        break
                    image = cv2.imread(str(pictures[i]))  # type: ignore[index]
                wait = t0 + i / fps - time.monotonic()
                if wait > 0:
                    self._stop.wait(wait)
                with self._lock:
                    self._counter += 1
                    self._frame = CapturedFrame(image, self._clock.now_ms(), self._counter)
                    self._lock.notify_all()
                i += 1
            if cap is not None:
                cap.release()
            self.plays += 1
            if not self._loop:
                return


# --------------------------------------------------------------------------- pose


class MediaPipeLiveEstimator:
    """PoseLandmarker (VIDEO mode) with image and world landmarks; full model, lite when too slow."""

    def __init__(self, cfg: CameraConfig, models: list[Path]) -> None:
        try:
            import mediapipe as mp
            from mediapipe.tasks.python import BaseOptions
            from mediapipe.tasks.python.vision import PoseLandmarker, PoseLandmarkerOptions, RunningMode
        except ImportError as exc:  # pragma: no cover - depends on install
            raise CaptureError(f"mediapipe is not importable ({exc})") from exc
        self._models = [m for m in models if m.is_file()]
        if not self._models:
            raise CaptureError(f"no pose model found ({', '.join(str(m) for m in models)}); run python scripts/download_model.py")
        self._mp = mp
        self._cfg = cfg
        self._make = lambda m: PoseLandmarker.create_from_options(
            PoseLandmarkerOptions(
                base_options=BaseOptions(model_asset_path=str(m)),
                running_mode=RunningMode.VIDEO,
                num_poses=1,
                min_pose_detection_confidence=cfg.min_pose_detection_confidence,
                min_pose_presence_confidence=cfg.min_pose_presence_confidence,
                min_tracking_confidence=cfg.min_tracking_confidence,
            )
        )
        self._lm = self._make(self._models[0])
        self._last_ts = -1
        self._times: deque[float] = deque(maxlen=40)
        log.info("Pose model: %s", self._models[0].name)

    def detect(self, image_bgr: Any, timestamp_ms: int) -> tuple[FloatArray, FloatArray] | None:
        cv2 = _cv2()
        t0 = time.perf_counter()
        h, w = image_bgr.shape[:2]
        if w > 960:  # the model works on small pictures anyway
            image_bgr = cv2.resize(image_bgr, (960, int(h * 960 / w)), interpolation=cv2.INTER_AREA)
        rgb = np.ascontiguousarray(cv2.cvtColor(image_bgr, cv2.COLOR_BGR2RGB))
        ts = max(int(timestamp_ms), self._last_ts + 1)
        self._last_ts = ts
        result = self._lm.detect_for_video(self._mp.Image(image_format=self._mp.ImageFormat.SRGB, data=rgb), ts)
        self._times.append((time.perf_counter() - t0) * 1000.0)
        if len(self._times) == self._times.maxlen and len(self._models) > 1 and float(np.median(self._times)) > self._cfg.slow_pose_ms:
            log.warning("Pose model %s is slow here (%.0f ms per picture): switching to %s", self._models[0].name, float(np.median(self._times)), self._models[1].name)
            self._models.pop(0)
            self._lm.close()
            self._lm = self._make(self._models[0])
            self._times.clear()
        if not result.pose_landmarks or len(result.pose_landmarks[0]) != NUM_LANDMARKS:
            return None
        lm = np.array([[p.x or 0.0, p.y or 0.0, p.z or 0.0, _to_probability(p.visibility)] for p in result.pose_landmarks[0]])
        wd = np.array([[p.x or 0.0, p.y or 0.0, p.z or 0.0] for p in result.pose_world_landmarks[0]])
        return lm, wd

    def describe(self) -> str:
        """Model and its recent time per picture, for the log."""
        ms = f", {float(np.median(self._times)):.0f} ms per picture" if self._times else ""
        return f"{self._models[0].stem}{ms}"

    def close(self) -> None:
        self._lm.close()


# --------------------------------------------------------------------------- loop

#: Seconds until the first following report in the log, then between reports.
REPORT_FIRST_S, REPORT_EVERY_S = 10.0, 30.0


def following_report(stats: Counter[str], seconds: float, fps: float, model: str) -> str:
    """One log line: how well the player was followed, and why an arm was not."""
    pictures = stats["person"] + stats["nobody"]
    if pictures == 0:
        return f"Report ({seconds:.0f} s): no pictures from the camera"
    pct = lambda n, of: f"{100.0 * n / of:.0f}%" if of else "-"  # noqa: E731
    parts = [f"Report ({seconds:.0f} s): {fps:.1f} pictures/s", model or "no pose model yet", f"player seen {pct(stats['person'], pictures)}"]
    for s, name in (("l", "left"), ("r", "right")):
        followed = stats[f"{s}_elbow"] + stats[f"{s}_hand"]
        parts.append(
            f"{name} arm followed {pct(followed, stats['person'])} (elbow not seen {pct(stats[f'{s}_hand'], followed)}; "
            f"hand outside the picture {pct(stats[f'{s}_outside'], stats['person'])}, unclear {pct(stats[f'{s}_unclear'], stats['person'])})")
    hints = sorted(((n, k[5:]) for k, n in stats.items() if k.startswith("hint_")), reverse=True)
    if hints:
        parts.append("messages " + ", ".join(f"{h} {pct(n, pictures)}" for n, h in hints))
    return "; ".join(parts)


class LiveLoop:
    def __init__(
        self,
        config: Config,
        source: LiveSource,
        estimator: LiveEstimator | None,
        tracker: LiveTracker,
        emitter: EventEmitter,
        sender: PoseSender,
        clock: Clock,
        *,
        poll_s: float = 0.05,
        make_estimator: Callable[[], LiveEstimator] | None = None,
        on_frame: Callable[[CapturedFrame, LiveTracker, float], None] | None = None,
    ) -> None:
        self._cfg = config
        self._source = source
        self._estimator = estimator
        self._make = make_estimator
        self._tracker = tracker
        self._emitter = emitter
        self._sender = sender
        self._clock = clock
        self._poll = poll_s
        self._on_frame = on_frame
        self._index = 0
        self._last_frame_ms: int | None = None
        self._report_from: int | None = None
        self._report_after_s = REPORT_FIRST_S
        self._rl = RateLimitedLog(log, clock)
        self.fps = 0.0
        self.frames = 0
        self.detections: dict[str, int] = {}

    def _emit(self, dets: list[Detection]) -> None:
        for d in dets:
            self.detections[d.event.value] = self.detections.get(d.event.value, 0) + 1
            self._emitter.emit(d.event, d.confidence, capture_ts_ms=d.timestamp_ms)

    def step(self) -> None:
        frame = self._source.latest(self._index, self._poll)
        now = self._clock.now_ms()
        if frame is not None:
            if self._estimator is None and self._make is not None:
                self._estimator = self._make()  # loaded with the first picture: no camera, no cost
            self._index = frame.index
            self._process(frame)
        elif self._last_frame_ms is None or now - self._last_frame_ms > self._cfg.camera.frame_timeout_ms:
            hint = self._source.hint
            state = LiveState.NO_CAMERA if hint else LiveState.STARTING
            if self._tracker.present or self._tracker.pose.state is not state or self._tracker.pose.hint != hint:
                self._emit(self._tracker.lose(now, state, hint))
            self.fps = 0.0
        if self._sender.status_due():
            self._sender.send(self._tracker.pose, self._source.camera, self.fps)
        self._emitter.tick(TrackerState(self._tracker.guard_active, self._tracker.present, self._tracker.ready))

    def _process(self, frame: CapturedFrame) -> None:
        image = frame.image
        if self._cfg.camera.mirrored_input:
            image = np.ascontiguousarray(image[:, ::-1])
        h, w = image.shape[:2]
        result = None
        try:
            if self._estimator is not None:
                result = self._estimator.detect(image, frame.timestamp_ms)
        except Exception as exc:  # never let the estimator stop the loop
            self._rl.warning("pose", "Pose estimation failed: %r", exc)
        lm, wd = (None, None) if result is None else result
        was = self._tracker.pose.state
        self._emit(self._tracker.update(frame.timestamp_ms, lm, wd, (w, h), image_brightness(image)))
        if self._source.hint and self._tracker.pose.state is LiveState.NO_PERSON:
            self._tracker.pose.hint = self._source.hint
        self._source.note_person(lm is not None)
        if self._tracker.pose.state is not was:
            log.info("Player: %s %s", self._tracker.pose.state.value, self._tracker.pose.hint)
        if self._last_frame_ms is not None and frame.timestamp_ms > self._last_frame_ms:
            inst = 1000.0 / (frame.timestamp_ms - self._last_frame_ms)
            self.fps = inst if self.fps == 0 else 0.9 * self.fps + 0.1 * inst
        self._last_frame_ms = frame.timestamp_ms
        self.frames += 1
        self._sender.send(self._tracker.pose, self._source.camera, self.fps)
        if self._on_frame is not None:
            self._on_frame(frame, self._tracker, self.fps)
        self.report(frame.timestamp_ms)

    def final_report(self) -> None:
        if self._last_frame_ms is not None:
            self.report(self._last_frame_ms, force=True)

    def report(self, now_ms: int, force: bool = False) -> None:
        """Every half minute, how well the player was followed (tracker.log on a player's PC)."""
        if self._report_from is None:
            self._report_from = now_ms
            return
        seconds = (now_ms - self._report_from) / 1000.0
        if seconds < self._report_after_s and not (force and seconds > 1.0):
            return
        describe = getattr(self._estimator, "describe", None)
        log.info("%s", following_report(self._tracker.take_stats(), seconds, self.fps, describe() if describe else ""))
        self._report_from, self._report_after_s = now_ms, REPORT_EVERY_S

    def run(self, should_stop: Callable[[], bool]) -> None:
        self._source.start()
        try:
            while not should_stop():
                self.step()
        finally:
            self._source.stop()
            if self._estimator is not None:
                self._estimator.close()


def run_live_follow(
    config: Config,
    *,
    camera_index: int | None,
    models: list[Path],
    video: Path | None = None,
    video_fps: float = 0.0,
    video_once: bool = False,
    preview: bool = False,
    duration_s: float | None = None,
    parent_pid: int | None = None,
) -> int:
    from .protocol import Source
    from .transport import UdpSender

    clock = MonotonicClock()
    events = UdpSender(config.transport.host, config.transport.port, clock)
    emitter = EventEmitter(
        events,
        clock,
        Source.WEBCAM,
        min_confidence=config.events.min_confidence,
        heartbeat_interval_ms=config.transport.heartbeat_interval_ms,
        max_messages_per_second=config.transport.max_messages_per_second,
    )
    sender = PoseSender(UdpSender(config.transport.host, config.transport.port + 1, clock), clock, emitter.session_id)
    source: Any = VideoSource(video, clock, video_fps, loop=not video_once) if video is not None else AutoCamera(config.camera, clock, camera_index)
    tracker = LiveTracker(config)
    show = None
    if preview:
        from .preview import LivePreview

        show = LivePreview()
    loop = LiveLoop(
        config, source, None, tracker, emitter, sender, clock,
        make_estimator=lambda: MediaPipeLiveEstimator(config.camera, models),
        on_frame=None if show is None else show.show,
    )
    log.info("Following the player: events to udp://%s:%d, arms to port %d (session %s)", *events.address, config.transport.port + 1, emitter.session_id)
    deadline = None if duration_s is None else clock.now_ms() + int(duration_s * 1000)

    def stop() -> bool:
        if deadline is not None and clock.now_ms() >= deadline:
            return True
        if video is not None and video_once and source.plays > 0:
            return True
        return show is not None and show.quit

    try:
        loop.run(stop)
    except KeyboardInterrupt:
        log.info("Stopping (Ctrl+C)")
    except CaptureError as exc:
        log.error("%s", exc)
        return 2
    finally:
        loop.final_report()
        log.info("LIVE summary frames=%d fps=%.1f events=%s pose_sent=%d", loop.frames, loop.fps, loop.detections, sender.sent)
        emitter.close()
        sender.close()
    return 0
