"""End-to-end: synthetic landmarks -> real classifier -> real UDP socket -> receiver model.

Uses an ephemeral port on 127.0.0.1 and a fake clock (no sleeping).
"""

from __future__ import annotations

import json
import os
import re
import socket
import subprocess
import sys
from collections import deque

import pytest

from conftest import PROJECT_ROOT
from nexora_tracking.clock import FakeClock
from nexora_tracking.config import Config
from nexora_tracking.listener import ConnectionState, ReceiverModel, Verdict
from nexora_tracking.protocol import MAX_DATAGRAM_BYTES, EventType
from nexora_tracking.runner import run_synthetic
from nexora_tracking.synthetic import SCENARIOS, scenario_demo
from nexora_tracking.transport import UdpSender


@pytest.fixture()
def rx_socket():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 * 1024 * 1024)
    s.bind(("127.0.0.1", 0))
    s.settimeout(0.5)
    yield s
    s.close()


def drain(s: socket.socket, expected: int | None = None, timeout_s: float = 10.0) -> list[bytes]:
    out: list[bytes] = []
    s.settimeout(0.5)
    idle = 0
    while idle < int(timeout_s / 0.5):
        try:
            data, _ = s.recvfrom(65535)
        except TimeoutError:
            idle += 1
            if expected is not None and len(out) >= expected:
                break
            continue
        idle = 0
        out.append(data)
        if expected is not None and len(out) >= expected:
            break
    return out


def check_stream(payloads: list[bytes]) -> list[dict]:
    """Every datagram must be accepted by the receiver model with no drops, and
    every HEARTBEAT's state must agree with the state derived from the events."""
    model = ReceiverModel()
    msgs: list[dict] = []
    for p in payloads:
        assert len(p) <= MAX_DATAGRAM_BYTES
        d = json.loads(p)
        now = d["timestamp_ms"]  # sender time is a good stand-in for arrival time on loopback
        outcome = model.receive(p, now)
        assert outcome.verdict is Verdict.ACCEPTED, (outcome.errors, p)
        assert outcome.corrected == (), (d, "heartbeat state disagrees with the event stream")
        assert model.connection_state(now) is ConnectionState.CONNECTED
        msgs.append(d)
    s = model.stats
    assert s.rejected == s.stale_seq == s.rate_limited == s.flooded == s.retired_session == 0
    assert s.state_corrections == 0
    assert s.sessions == 1
    return msgs


def test_demo_scenario_over_real_udp_socket(rx_socket: socket.socket) -> None:
    clock = FakeClock(0)
    port = rx_socket.getsockname()[1]
    sender = UdpSender("127.0.0.1", port, clock)
    try:
        result = run_synthetic(scenario_demo, Config(), sender, realtime=False, clock=clock)
    finally:
        sender.close()
    assert result.stats is not None and result.stats.send_failed == 0
    payloads = drain(rx_socket, expected=result.stats.sent)
    assert len(payloads) == result.stats.sent

    msgs = check_stream(payloads)
    assert [m["seq"] for m in msgs] == list(range(len(msgs)))
    assert {m["source"] for m in msgs} == {"synthetic"}
    events = {m["event"] for m in msgs}
    assert {e.value for e in EventType} <= events  # every event type flows end to end
    hb = [m["timestamp_ms"] for m in msgs if m["event"] == "HEARTBEAT"]
    assert all(480 <= b - a <= 520 for a, b in zip(hb, hb[1:]))
    hb_msgs = [m for m in msgs if m["event"] == "HEARTBEAT"]
    for name in ("guard_active", "tracking_ok", "calibrated"):  # each state toggles during the demo
        assert {m[name] for m in hb_msgs} == {False, True}, name
    assert hb_msgs[0]["calibrated"] is False and hb_msgs[-1]["calibrated"] is True
    gaps = [b["timestamp_ms"] - a["timestamp_ms"] for a, b in zip(msgs, msgs[1:])]
    assert max(gaps) <= 520  # receiver never sees a 2 s silence -> stays Connected
    window: deque[int] = deque()
    for m in msgs:
        window.append(m["timestamp_ms"])
        while m["timestamp_ms"] - window[0] >= 1000:
            window.popleft()
        assert len(window) <= 60
    for m in msgs:
        if m["event"] in ("LEFT_PUNCH", "RIGHT_PUNCH", "GUARD_ON", "GUARD_OFF", "DODGE_LEFT", "DODGE_RIGHT"):
            assert "capture_latency_ms" in m


def test_lost_guard_off_is_healed_by_next_heartbeat(rx_socket: socket.socket) -> None:
    clock = FakeClock(0)
    sender = UdpSender("127.0.0.1", rx_socket.getsockname()[1], clock)
    try:
        result = run_synthetic(scenario_demo, Config(), sender, realtime=False, clock=clock)
    finally:
        sender.close()
    assert result.stats is not None
    payloads = drain(rx_socket, expected=result.stats.sent)
    msgs = [json.loads(p) for p in payloads]
    i_off = next(i for i, m in enumerate(msgs) if m["event"] == "GUARD_OFF")
    t_off = msgs[i_off]["timestamp_ms"]
    model = ReceiverModel()
    healed_at = None
    for i, (p, m) in enumerate(zip(payloads, msgs)):
        if i == i_off:
            continue  # simulate UDP loss of GUARD_OFF
        out = model.receive(p, m["timestamp_ms"])
        assert out.accepted
        if out.corrected:
            assert out.corrected == ("guard_active",) and model.state.guard_active is False
            healed_at = m["timestamp_ms"]
    assert healed_at is not None and 0 < healed_at - t_off <= 500
    assert model.stats.state_corrections == 1


@pytest.mark.parametrize("name", sorted(SCENARIOS))
def test_every_cli_scenario_is_receiver_valid(name: str, rx_socket: socket.socket) -> None:
    clock = FakeClock(0)
    sender = UdpSender("127.0.0.1", rx_socket.getsockname()[1], clock)
    try:
        result = run_synthetic(SCENARIOS[name], Config(), sender, realtime=False, clock=clock, loop=True, max_iterations=2)
    finally:
        sender.close()
    assert result.iterations == 2 and result.stats is not None
    payloads = drain(rx_socket, expected=result.stats.sent)
    assert len(payloads) == result.stats.sent
    msgs = check_stream(payloads)
    assert sum(m["event"] == "CALIBRATED" for m in msgs) == 1  # stays calibrated across loops


def test_cli_synthetic_subprocess_to_udp(rx_socket: socket.socket) -> None:
    port = rx_socket.getsockname()[1]
    proc = subprocess.run(
        [sys.executable, "-m", "nexora_tracking", "synthetic", "--scenario", "punches", "--fast", "--port", str(port), "--quiet"],
        cwd=PROJECT_ROOT,
        capture_output=True,
        text=True,
        timeout=120,
        env={**os.environ, "PYTHONPATH": str(PROJECT_ROOT / "src")},
    )
    assert proc.returncode == 0, proc.stderr
    m = re.search(r"done: session=\S+ sent=(\d+)", proc.stdout)
    assert m is not None, proc.stdout
    sent = int(m.group(1))
    payloads = drain(rx_socket, expected=sent)
    assert len(payloads) == sent
    msgs = check_stream(payloads)
    counts = {e: sum(m["event"] == e for m in msgs) for e in ("LEFT_PUNCH", "RIGHT_PUNCH", "CALIBRATED")}
    assert counts == {"LEFT_PUNCH": 6, "RIGHT_PUNCH": 6, "CALIBRATED": 1}
