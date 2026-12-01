"""Stream synthetic scenarios through the real pipeline (no camera, no mediapipe).

Events are produced by the real classifier from synthetic landmarks; nothing
here writes events by hand. ``realtime=False`` uses a :class:`FakeClock` so a
full scenario runs in milliseconds (used by tests and ``--fast``).
"""

from __future__ import annotations

import dataclasses
import time
from collections.abc import Callable
from dataclasses import dataclass, field

from .classifier import Detection
from .clock import Clock, FakeClock, MonotonicClock
from .config import Config
from .pipeline import TrackingPipeline
from .protocol import Source, TrackingMessage
from .synthetic import Scenario, generate_frames
from .transport import DatagramSink, EmitterStats, EventEmitter


@dataclass(slots=True)
class SyntheticRunResult:
    detections: list[Detection] = field(default_factory=list)
    messages: list[TrackingMessage] = field(default_factory=list)
    stats: EmitterStats | None = None
    iterations: int = 0
    session_id: str = ""


def run_synthetic(
    scenario_factory: Callable[[int], Scenario],
    config: Config,
    sink: DatagramSink,
    *,
    realtime: bool,
    loop: bool = False,
    max_iterations: int | None = None,
    seed: int = 0,
    on_message: Callable[[TrackingMessage], None] | None = None,
    should_stop: Callable[[], bool] = lambda: False,
    clock: Clock | None = None,
) -> SyntheticRunResult:
    """Run one scenario (or loop it) and send every resulting message to ``sink``.

    Each loop iteration regenerates the scenario with ``seed + iteration`` so
    noise differs; the pipeline stays calibrated across iterations.
    """
    if clock is None:
        clock = MonotonicClock() if realtime else FakeClock(0)
    wait_until = _real_waiter(clock) if realtime else _fake_waiter(clock)
    emitter = EventEmitter(
        sink,
        clock,
        Source.SYNTHETIC,
        min_confidence=config.events.min_confidence,
        heartbeat_interval_ms=config.transport.heartbeat_interval_ms,
        max_messages_per_second=config.transport.max_messages_per_second,
    )
    result = SyntheticRunResult(session_id=emitter.session_id)
    emitter.add_listener(result.messages.append)
    if on_message is not None:
        emitter.add_listener(on_message)
    pipeline = TrackingPipeline(config, emitter, clock)
    iteration = 0
    try:
        while True:
            sc = scenario_factory(seed + iteration)
            t0 = clock.now_ms()
            for frame in generate_frames(sc):
                if should_stop():
                    return result
                t_abs = t0 + frame.timestamp_ms
                wait_until(t_abs)
                result.detections.extend(pipeline.process(dataclasses.replace(frame, timestamp_ms=t_abs)))
                pipeline.tick()
            iteration += 1
            result.iterations = iteration
            if not loop or (max_iterations is not None and iteration >= max_iterations):
                break
    finally:
        result.stats = emitter.stats
    return result


def _real_waiter(clock: Clock) -> Callable[[int], None]:
    def wait(t_ms: int) -> None:
        delay = t_ms - clock.now_ms()
        if delay > 0:
            time.sleep(delay / 1000.0)

    return wait


def _fake_waiter(clock: Clock) -> Callable[[int], None]:
    if not isinstance(clock, FakeClock):
        raise TypeError("non-realtime runs require a FakeClock")

    def wait(t_ms: int) -> None:
        if t_ms > clock.now_ms():
            clock.set(t_ms)

    return wait
