"""Debug receiver: a reference model of the Unreal receiver rules.

:class:`ReceiverModel` implements receiver rules 1-7 of the protocol:

1-2. datagram/field validation (:func:`~nexora_tracking.protocol.validate_datagram`),
3.   new ``session_id`` resets sequence tracking; the replaced id is retired
     (last 4 kept) and datagrams from retired ids are dropped,
4.   stale ``seq`` drop,
5.   at most 60 *action* events and 200 datagrams of any kind per rolling
     second; state events are never dropped by the action limit,
6.   guard / tracking / calibration state reconciled from every HEARTBEAT;
     TRACKING_LOST clears guard,
7.   ``Connected`` while a valid message arrived in the last 2000 ms; guard is
     cleared on disconnect.

Tests use it to prove the tracker's stream is accepted in full and that the
heartbeat state agrees with the event stream; ``python -m nexora_tracking
listen`` uses it to print and validate live traffic.
"""

from __future__ import annotations

import socket
import sys
import time
from collections import deque
from dataclasses import dataclass, field
from enum import StrEnum
from typing import Any, TextIO

from .protocol import ACTION_EVENTS, STATE_FIELDS, validate_datagram

CONNECTION_TIMEOUT_MS = 2000
ACTION_RATE_LIMIT_PER_SECOND = 60
FLOOD_LIMIT_PER_SECOND = 200
RETIRED_SESSIONS_KEPT = 4
_RECV_BUFFER = 65535
_ACTION_NAMES = frozenset(e.value for e in ACTION_EVENTS)


class Verdict(StrEnum):
    ACCEPTED = "accepted"
    REJECTED = "rejected"  # rules 1-2: invalid datagram/fields
    RETIRED_SESSION = "retired_session"  # rule 3
    STALE_SEQ = "stale_seq"  # rule 4
    RATE_LIMITED = "rate_limited"  # rule 5: action limit
    FLOODED = "flooded"  # rule 5: any-kind flood guard


class ConnectionState(StrEnum):
    CONNECTED = "Connected"
    DISCONNECTED = "Disconnected"


@dataclass(frozen=True, slots=True)
class ReceiveOutcome:
    verdict: Verdict
    data: dict[str, Any] | None
    errors: tuple[str, ...] = ()
    new_session: bool = False
    #: State fields a HEARTBEAT changed (lost event corrected), e.g. ("guard_active",).
    corrected: tuple[str, ...] = ()

    @property
    def accepted(self) -> bool:
        return self.verdict is Verdict.ACCEPTED


@dataclass(slots=True)
class ReceiverStats:
    received: int = 0
    accepted: int = 0
    rejected: int = 0
    retired_session: int = 0
    stale_seq: int = 0
    rate_limited: int = 0
    flooded: int = 0
    sessions: int = 0
    state_corrections: int = 0
    by_event: dict[str, int] = field(default_factory=dict)


@dataclass(slots=True)
class ReceiverState:
    """Receiver's view of tracker state; ``None`` = not known yet this session."""

    guard_active: bool | None = None
    tracking_ok: bool | None = None
    calibrated: bool | None = None


class ReceiverModel:
    def __init__(
        self,
        action_limit_per_second: int = ACTION_RATE_LIMIT_PER_SECOND,
        flood_limit_per_second: int = FLOOD_LIMIT_PER_SECOND,
        connection_timeout_ms: int = CONNECTION_TIMEOUT_MS,
        retired_sessions_kept: int = RETIRED_SESSIONS_KEPT,
    ) -> None:
        self._action_limit = action_limit_per_second
        self._flood_limit = flood_limit_per_second
        self._timeout = connection_timeout_ms
        self._session: str | None = None
        self._retired: deque[str] = deque(maxlen=retired_sessions_kept)
        self._last_seq: int | None = None
        self._action_times: deque[int] = deque()
        self._all_times: deque[int] = deque()
        self._last_valid_ms: int | None = None
        self.state = ReceiverState()
        self.stats = ReceiverStats()

    @staticmethod
    def _prune(times: deque[int], now_ms: int) -> None:
        while times and now_ms - times[0] >= 1000:
            times.popleft()

    def receive(self, payload: bytes, now_ms: int) -> ReceiveOutcome:
        self.stats.received += 1
        result = validate_datagram(payload)
        if not result.ok or result.data is None:
            self.stats.rejected += 1
            return ReceiveOutcome(Verdict.REJECTED, result.data, result.errors)
        data = result.data
        sid = data["session_id"]
        if sid in self._retired:
            self.stats.retired_session += 1
            return ReceiveOutcome(Verdict.RETIRED_SESSION, data, (f"session {sid} was retired",))
        self._last_valid_ms = now_ms

        self._prune(self._all_times, now_ms)
        if len(self._all_times) >= self._flood_limit:
            self.stats.flooded += 1
            return ReceiveOutcome(Verdict.FLOODED, data, ("flood guard: > 200 datagrams/s",))
        self._all_times.append(now_ms)

        ev = data["event"]
        is_action = ev in _ACTION_NAMES
        if is_action:
            self._prune(self._action_times, now_ms)
            if len(self._action_times) >= self._action_limit:
                self.stats.rate_limited += 1
                return ReceiveOutcome(Verdict.RATE_LIMITED, data, ("action rate limit exceeded",))

        new_session = sid != self._session
        if new_session:
            if self._session is not None:
                self._retired.append(self._session)
            self._session = sid
            self._last_seq = None
            self.state = ReceiverState()
            self.stats.sessions += 1
        elif self._last_seq is not None and data["seq"] <= self._last_seq:
            self.stats.stale_seq += 1
            return ReceiveOutcome(Verdict.STALE_SEQ, data, (f"seq {data['seq']} <= last {self._last_seq}",))

        self._last_seq = int(data["seq"])
        if is_action:
            self._action_times.append(now_ms)
        corrected = self._apply_state(ev, data)
        self.stats.accepted += 1
        self.stats.by_event[ev] = self.stats.by_event.get(ev, 0) + 1
        return ReceiveOutcome(Verdict.ACCEPTED, data, (), new_session, corrected)

    def _apply_state(self, ev: str, data: dict[str, Any]) -> tuple[str, ...]:
        s = self.state
        if ev == "GUARD_ON":
            s.guard_active = True
        elif ev == "GUARD_OFF":
            s.guard_active = False
        elif ev == "TRACKING_LOST":
            s.tracking_ok = False
            s.guard_active = False  # rule 6
        elif ev == "TRACKING_RESTORED":
            s.tracking_ok = True
        elif ev == "CALIBRATED":
            s.calibrated = True
        elif ev == "HEARTBEAT":
            corrected = []
            for name in STATE_FIELDS:
                known = getattr(s, name)
                if known is not None and known != data[name]:
                    corrected.append(name)
                setattr(s, name, data[name])
            self.stats.state_corrections += len(corrected)
            return tuple(corrected)
        return ()

    def connection_state(self, now_ms: int) -> ConnectionState:
        if self._last_valid_ms is not None and now_ms - self._last_valid_ms <= self._timeout:
            return ConnectionState.CONNECTED
        self.state.guard_active = False if self.state.guard_active is not None else None  # rule 7
        return ConnectionState.DISCONNECTED


def _yn(v: bool | None, yes: str, no: str) -> str:
    return "?" if v is None else yes if v else no


def format_outcome(outcome: ReceiveOutcome, payload: bytes) -> str:
    d = outcome.data
    if outcome.verdict is Verdict.REJECTED or d is None:
        return f"[REJECTED] {'; '.join(outcome.errors)} | {payload[:120]!r}"
    lat = d.get("capture_latency_ms")
    lat_s = f" latency={lat}ms" if lat is not None else ""
    tag = "ok" if outcome.accepted else outcome.verdict.value.upper()
    sess = f" NEW SESSION {d['session_id']}" if outcome.new_session else ""
    state_s = ""
    if d["event"] == "HEARTBEAT":
        state_s = (
            f" guard={_yn(d['guard_active'], 'ON', 'off')} tracking={_yn(d['tracking_ok'], 'ok', 'LOST')}"
            f" calibrated={_yn(d['calibrated'], 'yes', 'no')}"
        )
        if outcome.corrected:
            state_s += f" (CORRECTED {','.join(outcome.corrected)})"
    return (
        f"[{tag:>15}] seq={int(d['seq']):<6} t={int(d['timestamp_ms']):<8} {d['event']:<17} "
        f"conf={float(d['confidence']):.3f} src={d['source']}{lat_s}{state_s}{sess}"
    )


def run_listener(
    host: str,
    port: int,
    *,
    count: int | None = None,
    duration_s: float | None = None,
    show_heartbeats: bool = True,
    out: TextIO = sys.stdout,
) -> ReceiverStats:
    """Receive, validate and print datagrams until ``count``/``duration_s`` or Ctrl+C."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((host, port))
    sock.settimeout(0.25)  # wake periodically so Ctrl+C and timeouts work on Windows
    model = ReceiverModel()
    start = time.monotonic()
    last_state: ConnectionState | None = None
    print(f"Listening on udp://{host}:{port} (Ctrl+C to stop)", file=out, flush=True)
    try:
        while True:
            now_ms = int((time.monotonic() - start) * 1000)
            state = model.connection_state(now_ms)
            if state is not last_state:
                print(f"--- connection state: {state.value}", file=out, flush=True)
                last_state = state
            if duration_s is not None and time.monotonic() - start >= duration_s:
                break
            if count is not None and model.stats.received >= count:
                break
            try:
                # Read the whole datagram (on Windows a short buffer raises
                # WSAEMSGSIZE instead of truncating); oversize is rejected by
                # validation (> MAX_DATAGRAM_BYTES).
                payload, _addr = sock.recvfrom(_RECV_BUFFER)
            except TimeoutError:
                continue
            except ConnectionResetError:  # Windows ICMP port-unreachable artefact
                continue
            now_ms = int((time.monotonic() - start) * 1000)
            outcome = model.receive(payload, now_ms)
            is_hb = outcome.data is not None and outcome.data.get("event") == "HEARTBEAT"
            if show_heartbeats or not is_hb or not outcome.accepted or outcome.corrected:
                print(format_outcome(outcome, payload), file=out, flush=True)
    except KeyboardInterrupt:
        pass
    finally:
        sock.close()
    s = model.stats
    st = model.state
    print(
        f"--- received={s.received} accepted={s.accepted} rejected={s.rejected} "
        f"retired_session={s.retired_session} stale_seq={s.stale_seq} rate_limited={s.rate_limited} "
        f"flooded={s.flooded} sessions={s.sessions} state_corrections={s.state_corrections} by_event={s.by_event}",
        file=out,
        flush=True,
    )
    print(
        f"--- final state: guard={_yn(st.guard_active, 'ON', 'off')} tracking={_yn(st.tracking_ok, 'ok', 'LOST')} "
        f"calibrated={_yn(st.calibrated, 'yes', 'no')}",
        file=out,
        flush=True,
    )
    return s
