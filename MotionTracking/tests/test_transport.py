from __future__ import annotations

import json
import logging
import socket

import pytest

from nexora_tracking.clock import FakeClock
from nexora_tracking.protocol import EventType, Source, TrackerState, validate_datagram
from nexora_tracking.transport import (
    EventEmitter,
    HeartbeatScheduler,
    MemorySink,
    RollingRateLimiter,
    UdpSender,
)

STATE = TrackerState(guard_active=False, tracking_ok=True, calibrated=False)


def _emitter(clock: FakeClock, sink: MemorySink | None = None, **kw: object) -> tuple[EventEmitter, MemorySink]:
    sink = sink or MemorySink()
    return EventEmitter(sink, clock, Source.SYNTHETIC, **kw), sink  # type: ignore[arg-type]


def _heartbeat_times(sink: MemorySink) -> list[int]:
    return [d["timestamp_ms"] for d in map(json.loads, sink.payloads) if d["event"] == "HEARTBEAT"]


# -- heartbeat timing (fake clock, no sleeping) ------------------------------ #


def test_heartbeat_every_500ms_with_fine_ticks() -> None:
    clock = FakeClock(0)
    em, sink = _emitter(clock)
    for _ in range(1000):  # 10 s at 10 ms per tick
        em.tick(STATE)
        clock.advance(10)
    times = _heartbeat_times(sink)
    assert times == list(range(0, 10_000, 500))


def test_heartbeat_cadence_does_not_drift_with_coarse_ticks() -> None:
    clock = FakeClock(0)
    em, sink = _emitter(clock)
    for _ in range(int(60_000 / 33)):  # 60 s at ~30 fps
        em.tick(STATE)
        clock.advance(33)
    times = _heartbeat_times(sink)
    assert len(times) == 120
    for k, t in enumerate(times):
        assert 500 * k <= t < 500 * k + 33  # anchored to the 500 ms grid


def test_heartbeat_after_stall_resumes_without_burst() -> None:
    sched = HeartbeatScheduler(500)
    sent = []
    for t in [0, 100, 500, 1000, 3200, 3201, 3300, 3700, 4199, 4200]:
        if sched.due(t):
            sched.mark_sent(t)
            sent.append(t)
    assert sent == [0, 500, 1000, 3200, 3700, 4200]


def test_heartbeat_scheduler_rejects_bad_interval() -> None:
    with pytest.raises(ValueError):
        HeartbeatScheduler(0)


# -- emitter rules ----------------------------------------------------------- #


def test_min_confidence_applies_to_action_events_only() -> None:
    clock = FakeClock(100)
    em, sink = _emitter(clock, min_confidence=0.6)
    assert em.emit(EventType.LEFT_PUNCH, 0.59) is None
    assert em.emit(EventType.DODGE_LEFT, 0.2) is None
    assert em.emit(EventType.GUARD_ON, 0.5) is None
    assert em.emit(EventType.RIGHT_PUNCH, 0.6) is not None
    # Status events are never gated and always carry confidence 1.0.
    off = em.emit(EventType.GUARD_OFF, 0.1)
    lost = em.emit(EventType.TRACKING_LOST, 0.0)
    assert off is not None and off.confidence == 1.0
    assert lost is not None and lost.confidence == 1.0
    assert em.stats.dropped_low_confidence == 3
    events = [json.loads(p)["event"] for p in sink.payloads]
    assert events == ["RIGHT_PUNCH", "GUARD_OFF", "TRACKING_LOST"]


def test_seq_contiguous_across_events_and_heartbeats_single_session() -> None:
    clock = FakeClock(0)
    em, sink = _emitter(clock)
    for i in range(40):
        em.tick(STATE)
        if i % 3 == 0:
            em.emit(EventType.LEFT_PUNCH, 0.9)
        clock.advance(100)
    msgs = [json.loads(p) for p in sink.payloads]
    assert [m["seq"] for m in msgs] == list(range(len(msgs)))
    assert {m["session_id"] for m in msgs} == {em.session_id}
    assert all(validate_datagram(p).ok for p in sink.payloads)
    ts = [m["timestamp_ms"] for m in msgs]
    assert ts == sorted(ts)  # monotonic sender clock


def test_capture_latency_is_send_time_minus_capture_time() -> None:
    clock = FakeClock(1000)
    em, _ = _emitter(clock)
    msg = em.emit(EventType.LEFT_PUNCH, 0.9, capture_ts_ms=962)
    assert msg is not None and msg.capture_latency_ms == 38 and msg.timestamp_ms == 1000


def test_total_output_capped_at_60_with_headroom_for_state_events() -> None:
    clock = FakeClock(0)
    em, sink = _emitter(clock)
    for _ in range(100):  # action flood
        em.emit(EventType.LEFT_PUNCH, 0.9)
    assert len(sink.payloads) == 50  # actions stop at 60 - 10 reserved
    assert em.stats.dropped_rate_limit == 50
    # State events still get through despite the action flood...
    assert em.tick(STATE) is not None
    assert em.emit(EventType.GUARD_OFF, 1.0) is not None
    assert em.emit(EventType.TRACKING_LOST, 1.0) is not None
    for _ in range(20):
        em.emit(EventType.GUARD_OFF, 1.0)
    # ...but the total never exceeds 60 per rolling second (sender rule 5).
    assert len(sink.payloads) == 60
    clock.advance(999)
    assert em.emit(EventType.LEFT_PUNCH, 0.9) is None
    clock.advance(1)
    assert em.emit(EventType.LEFT_PUNCH, 0.9) is not None


def test_heartbeat_carries_current_state() -> None:
    clock = FakeClock(0)
    em, sink = _emitter(clock)
    em.tick(TrackerState(guard_active=True, tracking_ok=False, calibrated=True))
    clock.advance(500)
    em.tick(TrackerState(guard_active=False, tracking_ok=True, calibrated=True))
    hbs = [json.loads(p) for p in sink.payloads]
    assert [(h["guard_active"], h["tracking_ok"], h["calibrated"]) for h in hbs] == [
        (True, False, True),
        (False, True, True),
    ]
    assert all(validate_datagram(p).ok for p in sink.payloads)


def test_heartbeat_cannot_be_sent_via_emit() -> None:
    em, _ = _emitter(FakeClock(0))
    with pytest.raises(ValueError):
        em.emit(EventType.HEARTBEAT, 1.0)


def test_rolling_rate_limiter_window() -> None:
    rl = RollingRateLimiter(3, 1000)
    assert [rl.allow(t) for t in (0, 10, 20, 30, 999, 1000, 1010, 1020, 1021)] == [
        True, True, True, False, False, True, True, True, False,
    ]
    rl = RollingRateLimiter(3, 1000)
    assert [rl.allow(0, limit=2), rl.allow(0, limit=2), rl.allow(0, limit=2), rl.allow(0)] == [True, True, False, True]


def test_send_failure_is_counted_not_raised() -> None:
    clock = FakeClock(0)
    sink = MemorySink()
    sink.fail = True
    em, _ = _emitter(clock, sink)
    msg = em.emit(EventType.LEFT_PUNCH, 0.9)
    assert msg is not None  # built, but the send failed
    assert em.stats.send_failed == 1 and em.stats.sent == 0


# -- UDP sender -------------------------------------------------------------- #


def _free_udp_port() -> int:
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def test_udp_sender_socket_is_non_blocking() -> None:
    sender = UdpSender("127.0.0.1", _free_udp_port(), FakeClock())
    try:
        assert sender._sock.gettimeout() == 0.0  # non-blocking mode
    finally:
        sender.close()


def test_udp_send_without_listener_does_not_raise() -> None:
    sender = UdpSender("127.0.0.1", _free_udp_port(), FakeClock())
    try:
        for _ in range(20):
            sender.send(b'{"x":1}')  # may succeed or fail; must never raise
    finally:
        sender.close()


def test_udp_send_errors_are_logged_rate_limited_and_swallowed(monkeypatch: pytest.MonkeyPatch, caplog: pytest.LogCaptureFixture) -> None:
    clock = FakeClock(0)
    sender = UdpSender("127.0.0.1", _free_udp_port(), clock)

    class Boom:
        def sendto(self, *_a: object) -> int:
            raise OSError("network is down")

        def close(self) -> None:
            pass

    monkeypatch.setattr(sender, "_sock", Boom())
    with caplog.at_level(logging.WARNING, logger="nexora_tracking.transport"):
        results = [sender.send(b"{}") for _ in range(50)]
    assert results == [False] * 50
    assert sender.stats.failed == 50
    warnings = [r for r in caplog.records if "failed" in r.getMessage()]
    assert len(warnings) == 1  # rate-limited: one log line, not 50
    clock.advance(6000)
    with caplog.at_level(logging.WARNING, logger="nexora_tracking.transport"):
        sender.send(b"{}")
    assert "suppressed" in caplog.records[-1].getMessage()


def test_udp_send_buffer_full_is_swallowed(monkeypatch: pytest.MonkeyPatch) -> None:
    sender = UdpSender("127.0.0.1", _free_udp_port(), FakeClock())

    class Full:
        def sendto(self, *_a: object) -> int:
            raise BlockingIOError()

        def close(self) -> None:
            pass

    monkeypatch.setattr(sender, "_sock", Full())
    assert sender.send(b"{}") is False
    assert sender.stats.last_error == "send buffer full"


def test_udp_sender_rejects_bad_port() -> None:
    with pytest.raises(ValueError):
        UdpSender("127.0.0.1", 0, FakeClock())


def test_udp_sender_warns_for_non_loopback(caplog: pytest.LogCaptureFixture) -> None:
    with caplog.at_level(logging.WARNING):
        s = UdpSender("192.0.2.10", 7777, FakeClock())  # TEST-NET-1, nothing is sent
    s.close()
    assert any("non-loopback" in r.getMessage() for r in caplog.records)


def test_udp_sender_delivers_to_real_socket() -> None:
    rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx.bind(("127.0.0.1", 0))
    rx.settimeout(5)
    sender = UdpSender("127.0.0.1", rx.getsockname()[1], FakeClock())
    try:
        assert sender.send(b'{"hello":1}')
        data, _ = rx.recvfrom(2048)
        assert data == b'{"hello":1}'
    finally:
        sender.close()
        rx.close()
