"""Shared test helpers. Nothing here sleeps, opens a camera or imports mediapipe."""

from __future__ import annotations

import dataclasses
import json
from collections.abc import Iterable
from dataclasses import dataclass
from pathlib import Path

import pytest

from nexora_tracking.calibration import Calibration
from nexora_tracking.classifier import Detection
from nexora_tracking.clock import FakeClock
from nexora_tracking.config import Config
from nexora_tracking.landmarks import RawFrame
from nexora_tracking.pipeline import TrackingPipeline
from nexora_tracking.protocol import ACTION_EVENTS, EventType, Source
from nexora_tracking.synthetic import ExpectedEvent, Scenario, generate_frames, scenario_neutral
from nexora_tracking.transport import EventEmitter, MemorySink

PROJECT_ROOT = Path(__file__).resolve().parent.parent
PROTOCOL_DOC = PROJECT_ROOT.parent / "Documentation" / "Technical" / "Tracking_Event_Protocol.md"


@dataclass
class Run:
    detections: list[Detection]
    pipeline: TrackingPipeline
    emitter: EventEmitter
    sink: MemorySink
    clock: FakeClock

    @property
    def actions(self) -> list[Detection]:
        return [d for d in self.detections if d.event in ACTION_EVENTS]

    def events(self, *names: EventType) -> list[Detection]:
        return [d for d in self.detections if d.event in names]

    def messages(self) -> list[dict]:
        return [json.loads(p) for p in self.sink.payloads]


def run_frames(
    frames: Iterable[RawFrame],
    config: Config | None = None,
    calibration: Calibration | None = None,
) -> Run:
    cfg = config or Config()
    clock = FakeClock(0)
    sink = MemorySink()
    emitter = EventEmitter(
        sink,
        clock,
        Source.SYNTHETIC,
        min_confidence=cfg.events.min_confidence,
        heartbeat_interval_ms=cfg.transport.heartbeat_interval_ms,
        max_messages_per_second=cfg.transport.max_messages_per_second,
    )
    pipeline = TrackingPipeline(cfg, emitter, clock, calibration)
    dets: list[Detection] = []
    for f in frames:
        clock.set(max(clock.now_ms(), f.timestamp_ms))
        dets.extend(pipeline.process(f))
        dets.extend(pipeline.tick())
    return Run(dets, pipeline, emitter, sink, clock)


def run_scenario(sc: Scenario, config: Config | None = None) -> Run:
    return run_frames(generate_frames(sc), config)


def unmatched(expected: list[ExpectedEvent], detections: list[Detection]) -> tuple[list[ExpectedEvent], list[Detection]]:
    """Greedy one-to-one matching; returns (missed expectations, unexpected detections)."""
    remaining = list(detections)
    missed: list[ExpectedEvent] = []
    for e in expected:
        hit = next(
            (d for d in remaining if d.event is e.event and e.earliest_ms <= d.timestamp_ms <= e.latest_ms),
            None,
        )
        if hit is None:
            missed.append(e)
        else:
            remaining.remove(hit)
    return missed, remaining


@pytest.fixture(scope="session")
def neutral_calibration() -> Calibration:
    run = run_scenario(scenario_neutral(seed=1, duration_ms=2500))
    assert run.pipeline.calibration is not None, run.pipeline.status().last_calibration_attempt
    return run.pipeline.calibration


def with_section(cfg: Config, section: str, **changes: object) -> Config:
    return dataclasses.replace(cfg, **{section: dataclasses.replace(getattr(cfg, section), **changes)}).validate()
