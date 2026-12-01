"""Camera-independent tracking pipeline shared by live capture and synthetic mode.

    RawFrame -> tracking monitor -> calibration | (normalise -> smooth -> classify)
             -> Detection -> EventEmitter (min_confidence, rate limit) -> UDP

Call :meth:`TrackingPipeline.process` for every pose-estimator result and
:meth:`TrackingPipeline.tick` on every loop iteration (heartbeats, and
TRACKING_LOST when frames stop arriving, e.g. camera unplugged).
"""

from __future__ import annotations

import logging
from collections import deque
from dataclasses import dataclass
from enum import StrEnum

from .calibration import Calibration, Calibrator, normalize_frame
from .classifier import ActionClassifier, Detection, TrackingMonitor
from .clock import Clock
from .config import Config
from .filters import LandmarkSmoother
from .landmarks import FloatArray, RawFrame
from .protocol import EventType, TrackerState, TrackingMessage
from .transport import EventEmitter

log = logging.getLogger(__name__)


class PipelineState(StrEnum):
    CALIBRATING = "calibrating"
    CALIBRATION_FAILED = "calibration_failed"
    READY = "ready"


@dataclass(frozen=True, slots=True)
class PipelineStatus:
    state: PipelineState
    tracked: bool
    torso_visibility: float
    calibration_progress: float
    calibration: Calibration | None
    last_calibration_attempt: Calibration | None
    last_message: TrackingMessage | None
    last_action: TrackingMessage | None


class TrackingPipeline:
    def __init__(
        self,
        config: Config,
        emitter: EventEmitter,
        clock: Clock,
        calibration: Calibration | None = None,
    ) -> None:
        self._cfg = config
        self._emitter = emitter
        self._clock = clock
        self._monitor = TrackingMonitor(config.tracking)
        self._smoother = LandmarkSmoother(config.smoothing)
        self._calibrator = Calibrator(config.calibration, config.guard)
        self._calibration: Calibration | None = None
        self._classifier: ActionClassifier | None = None
        self._last_attempt: Calibration | None = None
        self._retry_at_ms: int | None = None
        self._start_ms = clock.now_ms()
        self._last_frame_ms: int | None = None
        self._last_message: TrackingMessage | None = None
        self._last_action: TrackingMessage | None = None
        self.recent_messages: deque[TrackingMessage] = deque(maxlen=8)
        emitter.add_listener(self._on_message)
        if calibration is not None:
            self._apply_calibration(calibration, announce=False)

    # -- public ------------------------------------------------------------- #

    @property
    def calibration(self) -> Calibration | None:
        return self._calibration

    @property
    def classifier(self) -> ActionClassifier | None:
        return self._classifier

    def status(self) -> PipelineStatus:
        if self._calibration is not None:
            state = PipelineState.READY
        elif self._last_attempt is not None and not self._last_attempt.success:
            state = PipelineState.CALIBRATION_FAILED
        else:
            state = PipelineState.CALIBRATING
        return PipelineStatus(
            state=state,
            tracked=self._monitor.tracked,
            torso_visibility=self._monitor.last_visibility,
            calibration_progress=self._calibrator.progress(self._clock.now_ms()),
            calibration=self._calibration,
            last_calibration_attempt=self._last_attempt,
            last_message=self._last_message,
            last_action=self._last_action,
        )

    def recalibrate(self) -> list[Detection]:
        """Drop the current calibration and start a new one (preview key 'c')."""
        out: list[Detection] = []
        now = self._clock.now_ms()
        if self._classifier is not None:
            out = self._classifier.reset(now)
        self._calibration = None
        self._classifier = None
        self._last_attempt = None
        self._retry_at_ms = None
        self._calibrator.reset()
        self._smoother.reset()
        self._emit_all(out)
        log.info("Recalibration requested: hold your ready stance for %.1f s", self._cfg.calibration.duration_ms / 1000)
        return out

    def process(self, raw: RawFrame) -> list[Detection]:
        """Feed one pose-estimator result; emits and returns the detections."""
        t = raw.timestamp_ms
        self._last_frame_ms = t
        out = self._update_tracking(t, None if raw.landmarks is None else raw.visibility)
        if self._monitor.tracked and raw.landmarks is not None:
            if self._calibration is None:
                out.extend(self._calibrate(raw))
            else:
                nf = normalize_frame(raw, self._calibration)
                if nf is not None and self._classifier is not None:
                    out.extend(self._classifier.update(self._smoother(nf)))
        self._emit_all(out)
        return out

    def tick(self) -> list[Detection]:
        """Heartbeat + frame-timeout handling. Call every loop iteration."""
        now = self._clock.now_ms()
        out: list[Detection] = []
        ref = self._last_frame_ms if self._last_frame_ms is not None else self._start_ms
        if now - ref > self._cfg.camera.frame_timeout_ms:
            out = self._update_tracking(now, None)
            self._emit_all(out)
        # State is read after all events of this iteration were emitted, so the
        # heartbeat always agrees with the event stream already sent.
        self._emitter.tick(self.tracker_state())
        return out

    def tracker_state(self) -> TrackerState:
        """Current state for HEARTBEAT (guard_active, tracking_ok, calibrated)."""
        guard = self._classifier is not None and self._classifier.guard.active
        return TrackerState(
            guard_active=bool(guard),
            tracking_ok=self._monitor.tracked,
            calibrated=self._calibration is not None,
        )

    # -- internals ---------------------------------------------------------- #

    def _update_tracking(self, t: int, visibility: FloatArray | None) -> list[Detection]:
        out: list[Detection] = []
        transition = self._monitor.update(t, visibility)
        if transition is EventType.TRACKING_LOST:
            if self._classifier is not None:
                out.extend(self._classifier.reset(t))
            self._smoother.reset()
            if self._calibrator.collecting:
                self._calibrator.reset()
            out.append(Detection(EventType.TRACKING_LOST, 1.0, t))
            log.warning("Tracking lost (torso visibility %.2f)", self._monitor.last_visibility)
        elif transition is EventType.TRACKING_RESTORED:
            out.append(Detection(EventType.TRACKING_RESTORED, 1.0, t))
            log.info("Tracking restored")
        return out

    def _calibrate(self, raw: RawFrame) -> list[Detection]:
        t = raw.timestamp_ms
        if self._retry_at_ms is not None and t < self._retry_at_ms:
            return []
        if not self._calibrator.collecting:
            log.info("Calibrating: hold a relaxed ready stance facing the camera...")
        result = self._calibrator.add(raw)
        if result is None:
            return []
        self._last_attempt = result
        if not result.success:
            self._retry_at_ms = t + self._cfg.calibration.retry_delay_ms
            log.warning("Calibration failed [%s]: %s Retrying.", result.failure_reason, result.message)
            return []
        for w in result.warnings:
            log.warning("Calibration warning: %s", w)
        self._apply_calibration(result, announce=True)
        return [Detection(EventType.CALIBRATED, 1.0, t)]

    def _apply_calibration(self, calib: Calibration, announce: bool) -> None:
        self._calibration = calib
        self._last_attempt = calib
        self._classifier = ActionClassifier(self._cfg, calib)
        self._smoother.reset()
        self._retry_at_ms = None
        if announce:
            log.info(
                "Calibration successful: shoulder width %.0f%% of frame, %d/%d frames usable",
                100 * calib.shoulder_width_frac,
                calib.frames_valid,
                calib.frames_total,
            )

    def _emit_all(self, dets: list[Detection]) -> None:
        for d in dets:
            self._emitter.emit(d.event, d.confidence, capture_ts_ms=d.timestamp_ms)

    def _on_message(self, msg: TrackingMessage) -> None:
        self._last_message = msg
        self.recent_messages.append(msg)
        if msg.event is not EventType.HEARTBEAT:
            self._last_action = msg
