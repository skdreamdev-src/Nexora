from __future__ import annotations

import os
import socket
import subprocess
import sys

from conftest import PROJECT_ROOT
from nexora_tracking.listener import ConnectionState, ReceiverModel, Verdict
from nexora_tracking.protocol import EventType, Session, Source, TrackerState, make_message

ST = TrackerState(guard_active=False, tracking_ok=True, calibrated=True)


def _payload(session: Session, event: EventType = EventType.HEARTBEAT, ts: int = 0, state: TrackerState = ST) -> bytes:
    return make_message(session, event, 1.0, ts, Source.SYNTHETIC, state=state).to_bytes()


def test_receiver_accepts_in_order_and_drops_stale_seq() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    p0, p1, p2 = (_payload(s, ts=i) for i in range(3))
    assert m.receive(p0, 0).verdict is Verdict.ACCEPTED
    assert m.receive(p2, 1).verdict is Verdict.ACCEPTED
    assert m.receive(p1, 2).verdict is Verdict.STALE_SEQ  # reordered
    assert m.receive(p2, 3).verdict is Verdict.STALE_SEQ  # duplicate


def test_new_session_resets_sequence_and_retires_old_id() -> None:
    m = ReceiverModel()
    a, b = Session("sessAAAA"), Session("sessBBBB")
    for i in range(5):
        m.receive(_payload(a, ts=i), i)
    out = m.receive(_payload(b), 10)  # restarted tracker: seq 0 again
    assert out.accepted and out.new_session
    late = _payload(a, ts=99)  # late packet from the old process
    assert m.receive(late, 11).verdict is Verdict.RETIRED_SESSION
    assert m.receive(_payload(b, ts=12), 12).accepted  # tracking stays on the new session
    assert m.stats.sessions == 2 and m.stats.retired_session == 1


def test_only_last_four_retired_ids_are_kept() -> None:
    m = ReceiverModel()
    sessions = [Session(f"sess{c}XXXX") for c in "ABCDEF"]
    for i, s in enumerate(sessions):
        m.receive(_payload(s), i)
    # Retired (newest 4): B, C, D, E. A fell off the list; F is current.
    assert m.receive(_payload(sessions[1]), 10).verdict is Verdict.RETIRED_SESSION
    assert m.receive(_payload(sessions[4]), 11).verdict is Verdict.RETIRED_SESSION
    assert m.receive(_payload(sessions[0]), 12).accepted


def test_action_limit_does_not_drop_state_events() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    verdicts = [m.receive(_payload(s, EventType.LEFT_PUNCH), 100).verdict for _ in range(61)]
    assert verdicts.count(Verdict.ACCEPTED) == 60 and verdicts[-1] is Verdict.RATE_LIMITED
    assert m.receive(_payload(s, EventType.GUARD_OFF), 100).accepted  # state event: not action-limited
    assert m.receive(_payload(s), 100).accepted
    assert m.receive(_payload(s, EventType.LEFT_PUNCH), 1100).accepted


def test_flood_guard_200_any_kind() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    verdicts = [m.receive(_payload(s, EventType.GUARD_OFF), 5).verdict for _ in range(201)]
    assert verdicts.count(Verdict.ACCEPTED) == 200 and verdicts[-1] is Verdict.FLOODED


def test_connection_state_and_disconnect_clears_guard() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    m.receive(_payload(s, EventType.GUARD_ON), 0)
    assert m.state.guard_active is True
    assert m.connection_state(2000) is ConnectionState.CONNECTED
    assert m.connection_state(2001) is ConnectionState.DISCONNECTED
    assert m.state.guard_active is False  # rule 7


def test_heartbeat_reconciles_state_after_lost_event() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    m.receive(_payload(s, state=TrackerState(False, True, True)), 0)
    m.receive(_payload(s, EventType.GUARD_ON), 100)
    _lost_guard_off = _payload(s, EventType.GUARD_OFF)  # never delivered
    assert m.state.guard_active is True
    out = m.receive(_payload(s, ts=500, state=TrackerState(False, True, True)), 500)
    assert out.corrected == ("guard_active",)
    assert m.state.guard_active is False and m.stats.state_corrections == 1


def test_tracking_lost_clears_guard() -> None:
    m = ReceiverModel()
    s = Session("sessAAAA")
    m.receive(_payload(s, EventType.GUARD_ON), 0)
    m.receive(_payload(s, EventType.TRACKING_LOST), 1)
    assert m.state.guard_active is False and m.state.tracking_ok is False


def test_receiver_rejects_invalid() -> None:
    m = ReceiverModel()
    assert m.receive(b"not json", 0).verdict is Verdict.REJECTED
    assert m.connection_state(0) is ConnectionState.DISCONNECTED  # invalid data does not count


def test_listen_cli_prints_and_validates() -> None:
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
    probe.close()
    proc = subprocess.Popen(
        [sys.executable, "-m", "nexora_tracking", "listen", "--port", str(port), "--count", "4", "--duration", "30"],
        cwd=PROJECT_ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        env={**os.environ, "PYTHONPATH": str(PROJECT_ROOT / "src")},
    )
    try:
        assert proc.stdout is not None
        first = proc.stdout.readline()  # blocks until the socket is bound
        assert "Listening" in first
        tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s = Session("cliTEST1")
        for ev in (EventType.HEARTBEAT, EventType.LEFT_PUNCH, EventType.RIGHT_PUNCH):
            tx.sendto(make_message(s, ev, 0.9, 5, Source.SYNTHETIC, 12, state=ST).to_bytes(), ("127.0.0.1", port))
        tx.sendto(b'{"schema_version":2}', ("127.0.0.1", port))
        tx.close()
        out, _err = proc.communicate(timeout=30)
    finally:
        if proc.poll() is None:
            proc.kill()
    text = first + out
    assert "LEFT_PUNCH" in text and "RIGHT_PUNCH" in text and "latency=12ms" in text
    assert "guard=off tracking=ok calibrated=yes" in text  # heartbeat state printed
    assert "[REJECTED]" in text
    assert "accepted=3 rejected=1" in text
    assert proc.returncode == 1  # non-zero because a datagram was rejected
