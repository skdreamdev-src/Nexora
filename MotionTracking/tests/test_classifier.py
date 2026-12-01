"""Action recognition on synthetic landmark sequences (full pipeline, fake clock)."""

from __future__ import annotations

import dataclasses
from collections import deque

import numpy as np
import pytest

from conftest import run_frames, run_scenario, unmatched, with_section
from nexora_tracking.classifier import TrackingMonitor
from nexora_tracking.config import Config, TrackingConfig
from nexora_tracking.landmarks import LM
from nexora_tracking.protocol import ACTION_EVENTS, EventType, validate_datagram
from nexora_tracking.synthetic import (
    CALIBRATION_LEAD_IN_MS as L0,
)
from nexora_tracking.synthetic import (
    Dodge,
    Drift,
    Glitch,
    Guard,
    NoiseModel,
    Occlusion,
    Punch,
    Scenario,
    expected_events,
    generate_frames,
    scenario_demo,
    scenario_dodge,
    scenario_guard,
    scenario_punches,
    scenario_stress,
)

LP, RP = EventType.LEFT_PUNCH, EventType.RIGHT_PUNCH


def sc(*actions: object, duration: int = L0 + 2500, seed: int = 0, **kw: object) -> Scenario:
    return Scenario("t", duration, tuple(actions), seed=seed, **kw)  # type: ignore[arg-type]


# -- punches ----------------------------------------------------------------- #


@pytest.mark.parametrize(("side", "event", "other"), [("left", LP, RP), ("right", RP, LP)])
@pytest.mark.parametrize("extend_ms", [100, 140, 220])
def test_single_punch_detected_with_correct_side(side: str, event: EventType, other: EventType, extend_ms: int) -> None:
    p = Punch(side, L0, extend_ms=extend_ms)  # type: ignore[arg-type]
    run = run_scenario(sc(p))
    hits = run.events(event)
    assert len(hits) == 1, run.actions
    assert run.events(other) == []
    d = hits[0]
    assert L0 < d.timestamp_ms <= L0 + extend_ms + p.hold_ms + 100
    assert 0.6 <= d.confidence <= 1.0


@pytest.mark.parametrize("seed", range(4))
def test_punch_sequence_all_detected_no_extras(seed: int) -> None:
    scenario = scenario_punches(seed)
    run = run_scenario(scenario)
    missed, extra = unmatched(expected_events(scenario), run.events(*ACTION_EVENTS, EventType.CALIBRATED))
    assert missed == [] and extra == []


@pytest.mark.parametrize("reach", [0.15, 0.3, 0.45])
def test_feints_and_half_punches_do_not_fire(reach: float) -> None:
    run = run_scenario(sc(Punch("left", L0, reach=reach), Punch("right", L0 + 800, reach=reach)))
    assert run.events(LP, RP) == []


def test_punch_cooldown_per_hand() -> None:
    # Two left jabs 150 ms apart (physically possible: 70 ms out, 70 ms back).
    fast = dict(extend_ms=70, hold_ms=0, retract_ms=70)
    run = run_scenario(sc(Punch("left", L0, **fast), Punch("left", L0 + 150, **fast)))  # type: ignore[arg-type]
    assert len(run.events(LP)) == 1
    assert run.pipeline.classifier is not None
    assert run.pipeline.classifier.left_punch.suppressed_by_cooldown == 1


def test_punches_after_cooldown_both_fire() -> None:
    fast = dict(extend_ms=70, hold_ms=0, retract_ms=70)
    run = run_scenario(sc(Punch("left", L0, **fast), Punch("left", L0 + 400, **fast)))  # type: ignore[arg-type]
    hits = run.events(LP)
    assert len(hits) == 2
    assert hits[1].timestamp_ms - hits[0].timestamp_ms >= 250


def test_cooldown_is_independent_per_hand() -> None:
    run = run_scenario(sc(Punch("left", L0), Punch("right", L0 + 100)))
    assert len(run.events(LP)) == 1 and len(run.events(RP)) == 1


def test_configured_cooldown_is_used() -> None:
    cfg = with_section(Config(), "punch", cooldown_ms=600)
    run = run_scenario(sc(Punch("left", L0), Punch("left", L0 + 450)), cfg)
    assert len(run.events(LP)) == 1


# -- guard ------------------------------------------------------------------- #


def test_guard_on_then_off() -> None:
    g = Guard(L0, raise_ms=150, hold_ms=1000)
    run = run_scenario(sc(g))
    events = [d.event for d in run.actions + run.events(EventType.GUARD_OFF)]
    assert sorted(events) == sorted([EventType.GUARD_ON, EventType.GUARD_OFF])
    on = run.events(EventType.GUARD_ON)[0]
    off = run.events(EventType.GUARD_OFF)[0]
    assert on.timestamp_ms >= L0 + 200  # held for >= hold_ms after entering the zone
    assert L0 + g.raise_ms + g.hold_ms <= off.timestamp_ms <= g.end_ms + 300
    assert run.events(LP, RP) == []


def test_brief_hand_raise_is_not_a_guard() -> None:
    run = run_scenario(sc(Guard(L0, raise_ms=80, hold_ms=40, lower_ms=80)))
    assert run.events(EventType.GUARD_ON, EventType.GUARD_OFF) == []


def test_guard_hold_time_is_configurable() -> None:
    cfg = with_section(Config(), "guard", hold_ms=600)
    run = run_scenario(sc(Guard(L0, raise_ms=150, hold_ms=400)), cfg)
    assert run.events(EventType.GUARD_ON) == []
    run = run_scenario(sc(Guard(L0, raise_ms=150, hold_ms=1000)), cfg)
    assert run.events(EventType.GUARD_ON)[0].timestamp_ms >= L0 + 600


def test_guard_scenario_matches_expectations() -> None:
    scenario = scenario_guard(1)
    run = run_scenario(scenario)
    relevant = run.events(*ACTION_EVENTS, EventType.CALIBRATED, EventType.GUARD_OFF)
    missed, extra = unmatched(expected_events(scenario), relevant)
    assert missed == [] and extra == []


def test_guard_not_entered_when_confidence_below_min_keeps_state_consistent() -> None:
    cfg = with_section(Config(), "events", min_confidence=0.95)
    run = run_scenario(sc(Guard(L0, hold_ms=1200)), cfg)
    # Neither GUARD_ON (low confidence) nor an orphan GUARD_OFF.
    assert run.events(EventType.GUARD_ON, EventType.GUARD_OFF) == []


@pytest.mark.parametrize("seed", range(3))
def test_noisy_guard_hold_no_false_punches_or_flicker(seed: int) -> None:
    noise = NoiseModel(xy_px=3.0, z_px=10.0, visibility_jitter=0.04)
    run = run_scenario(sc(Guard(L0, hold_ms=6000), duration=L0 + 7000, seed=seed, noise=noise))
    assert len(run.events(EventType.GUARD_ON)) == 1
    assert len(run.events(EventType.GUARD_OFF)) == 1
    assert run.events(LP, RP, EventType.DODGE_LEFT, EventType.DODGE_RIGHT) == []


# -- dodge ------------------------------------------------------------------- #


@pytest.mark.parametrize(("direction", "event"), [("left", EventType.DODGE_LEFT), ("right", EventType.DODGE_RIGHT)])
def test_dodge_direction_is_players_side(direction: str, event: EventType) -> None:
    run = run_scenario(sc(Dodge(direction, L0)))  # type: ignore[arg-type]
    assert [d.event for d in run.actions] == [event]


def test_dodge_cooldown_and_scenario() -> None:
    scenario = scenario_dodge(0)
    run = run_scenario(scenario)
    missed, extra = unmatched(expected_events(scenario), run.events(*ACTION_EVENTS, EventType.CALIBRATED))
    assert missed == [] and extra == []
    assert run.pipeline.classifier is not None and run.pipeline.classifier.dodge is not None
    assert run.pipeline.classifier.dodge.suppressed_by_cooldown == 1


def test_small_lean_is_not_a_dodge() -> None:
    run = run_scenario(sc(Dodge("left", L0, shift_m=0.08), Dodge("right", L0 + 1200, shift_m=0.08)))
    assert run.actions == []


def test_slow_drift_is_absorbed_by_baseline() -> None:
    run = run_scenario(sc(Drift(L0, 6000, 0.15), duration=L0 + 8000))
    assert run.actions == []


def test_dodge_can_be_disabled() -> None:
    cfg = with_section(Config(), "dodge", enabled=False)
    run = run_scenario(sc(Dodge("left", L0)), cfg)
    assert run.actions == []


# -- idle / noise / glitches ------------------------------------------------- #


@pytest.mark.parametrize("seed", range(5))
@pytest.mark.parametrize("noise", [NoiseModel(), NoiseModel(xy_px=3.0, z_px=10.0, visibility_jitter=0.05)])
def test_idle_produces_no_actions(seed: int, noise: NoiseModel) -> None:
    run = run_scenario(Scenario("idle", 20_000, (), seed=seed, noise=noise))
    assert run.pipeline.calibration is not None
    assert run.actions == []


def test_single_frame_glitches_do_not_fire_punches() -> None:
    glitches = [
        Glitch(L0 + 300 * i + 17, LM.LEFT_WRIST if i % 2 else LM.RIGHT_WRIST, (10.0, -8.0, -60.0))
        for i in range(20)
    ]
    run = run_scenario(sc(*glitches, duration=L0 + 6500))
    assert run.events(LP, RP) == []


# -- tracking lost / restored ------------------------------------------------ #


@pytest.mark.parametrize("kind", ["absent", "torso"])
def test_tracking_lost_and_restored_once(kind: str) -> None:
    occ = Occlusion(L0, 1200, kind)  # type: ignore[arg-type]
    run = run_scenario(sc(occ, Punch("left", L0 + 400), duration=L0 + 3000))
    lost = run.events(EventType.TRACKING_LOST)
    restored = run.events(EventType.TRACKING_RESTORED)
    assert len(lost) == 1 and len(restored) == 1
    assert L0 + 300 <= lost[0].timestamp_ms <= L0 + 450
    assert occ.end_ms + 300 <= restored[0].timestamp_ms <= occ.end_ms + 450
    assert run.events(LP, RP) == []  # punch while invisible is not reported


def test_short_dropout_does_not_report_tracking_lost() -> None:
    run = run_scenario(sc(Occlusion(L0, 200, "absent")))
    assert run.events(EventType.TRACKING_LOST, EventType.TRACKING_RESTORED) == []


def test_arm_occlusion_suppresses_punches_but_keeps_tracking() -> None:
    run = run_scenario(sc(Occlusion(L0, 1500, "arms"), Punch("right", L0 + 500)))
    assert run.events(EventType.TRACKING_LOST) == []
    assert run.events(LP, RP) == []


def test_guard_off_is_sent_before_tracking_lost() -> None:
    run = run_scenario(sc(Guard(L0, hold_ms=2500), Occlusion(L0 + 1200, 800, "absent"), duration=L0 + 3500))
    seq = [d.event for d in run.detections if d.event in (EventType.GUARD_ON, EventType.GUARD_OFF, EventType.TRACKING_LOST)]
    assert seq[:3] == [EventType.GUARD_ON, EventType.GUARD_OFF, EventType.TRACKING_LOST]
    sent = [m["event"] for m in run.messages() if m["event"] != "HEARTBEAT"]
    i = sent.index("TRACKING_LOST")
    assert sent[i - 1] == "GUARD_OFF"


def test_camera_stops_delivering_frames_reports_lost_via_tick() -> None:
    frames = list(generate_frames(Scenario("n", 3000, seed=2)))
    run = run_frames(frames)
    assert run.pipeline.calibration is not None
    for _ in range(100):  # 2 s with no frames at all, only loop ticks
        run.clock.advance(20)
        run.detections.extend(run.pipeline.tick())
    lost = run.events(EventType.TRACKING_LOST)
    assert len(lost) == 1
    assert 3000 + 500 < lost[0].timestamp_ms <= 3000 + 500 + 300 + 40
    hb = [m for m in run.messages() if m["event"] == "HEARTBEAT"]
    assert hb[-1]["timestamp_ms"] >= 4500  # heartbeats continue without frames


def test_tracking_monitor_hysteresis_unit() -> None:
    m = TrackingMonitor(TrackingConfig(lost_visibility=0.5, restore_visibility=0.65, lost_after_ms=300, restore_after_ms=300))
    vis = lambda v: np.full(33, v)  # noqa: E731
    assert m.update(0, vis(0.9)) is None
    assert m.update(100, vis(0.3)) is None
    assert m.update(350, vis(0.3)) is None
    assert m.update(400, vis(0.3)) is EventType.TRACKING_LOST
    assert m.update(500, vis(0.6)) is None  # between thresholds: still lost
    assert m.update(900, vis(0.6)) is None
    assert m.update(1000, vis(0.9)) is None
    assert m.update(1299, vis(0.9)) is None
    assert m.update(1300, vis(0.9)) is EventType.TRACKING_RESTORED
    assert m.update(1400, None) is None


# -- whole scenarios, invariants, determinism -------------------------------- #


def test_demo_scenario_matches_expectations() -> None:
    scenario = scenario_demo(0)
    run = run_scenario(scenario)
    relevant = run.events(
        *ACTION_EVENTS, EventType.CALIBRATED, EventType.GUARD_OFF, EventType.TRACKING_LOST, EventType.TRACKING_RESTORED
    )
    missed, extra = unmatched(expected_events(scenario), relevant)
    assert missed == [] and extra == []


def test_classification_is_deterministic() -> None:
    a = run_scenario(scenario_demo(3)).detections
    b = run_scenario(scenario_demo(3)).detections
    assert a == b


@pytest.mark.parametrize("seed", range(3))
def test_stress_invariants(seed: int) -> None:
    run = run_scenario(scenario_stress(seed))
    msgs = run.messages()
    assert all(validate_datagram(p).ok for p in run.sink.payloads)
    assert [m["seq"] for m in msgs] == list(range(len(msgs)))
    for ev in ("LEFT_PUNCH", "RIGHT_PUNCH"):
        ts = [m["timestamp_ms"] for m in msgs if m["event"] == ev]
        assert len(ts) >= 5
        assert all(b - a >= 250 for a, b in zip(ts, ts[1:])), ev
    dodges = [m["timestamp_ms"] for m in msgs if m["event"].startswith("DODGE")]
    assert all(b - a >= 600 for a, b in zip(dodges, dodges[1:]))
    window: deque[int] = deque()
    for m in msgs:
        window.append(m["timestamp_ms"])
        while m["timestamp_ms"] - window[0] >= 1000:
            window.popleft()
        assert len(window) <= 60
    for m in msgs:
        if m["event"] in {e.value for e in ACTION_EVENTS}:
            assert m["confidence"] >= 0.6


def test_guard_events_alternate_in_every_scenario() -> None:
    for factory in (scenario_demo, scenario_guard, scenario_stress):
        run = run_scenario(factory(0))
        states = [d.event for d in run.detections if d.event in (EventType.GUARD_ON, EventType.GUARD_OFF)]
        assert states == [EventType.GUARD_ON, EventType.GUARD_OFF] * (len(states) // 2)


def test_mirrored_input_flips_dodges_documenting_why_frames_must_be_unmirrored() -> None:
    # If frames were mirrored but landmark labels kept, lateral directions flip.
    # (With real MediaPipe a mirrored image also swaps LEFT/RIGHT labels, so
    # punches would flip too; see camera.mirrored_input in the config.)
    frames = list(generate_frames(sc(Dodge("left", L0))))
    mirrored = []
    for f in frames:
        if f.landmarks is not None:
            lm = f.landmarks.copy()
            lm[:, 0] = 1.0 - lm[:, 0]
            f = dataclasses.replace(f, landmarks=lm)
        mirrored.append(f)
    assert [d.event for d in run_frames(frames).actions] == [EventType.DODGE_LEFT]
    assert [d.event for d in run_frames(mirrored).actions] == [EventType.DODGE_RIGHT]
