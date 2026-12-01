"""Non-blocking UDP event transport and heartbeat scheduling (sender rules 1-4).

Nothing in this module may block or raise into the capture loop: socket errors
are caught, counted and logged (rate-limited so a missing receiver does not
flood the log).
"""

from __future__ import annotations

import ipaddress
import logging
import socket
from collections import deque
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Protocol

from .clock import Clock
from .protocol import (
    ACTION_EVENTS,
    EventType,
    Session,
    Source,
    TrackerState,
    TrackingMessage,
    make_message,
)

log = logging.getLogger(__name__)


class RateLimitedLog:
    """Emit a given log key at most once per ``interval_ms``; counts suppressed calls."""

    def __init__(self, logger: logging.Logger, clock: Clock, interval_ms: int = 5000) -> None:
        self._logger = logger
        self._clock = clock
        self._interval_ms = interval_ms
        self._last: dict[str, int] = {}
        self._suppressed: dict[str, int] = {}

    def warning(self, key: str, msg: str, *args: object) -> None:
        now = self._clock.now_ms()
        last = self._last.get(key)
        if last is not None and now - last < self._interval_ms:
            self._suppressed[key] = self._suppressed.get(key, 0) + 1
            return
        suppressed = self._suppressed.pop(key, 0)
        self._last[key] = now
        if suppressed:
            self._logger.warning(msg + " (%d similar messages suppressed)", *args, suppressed)
        else:
            self._logger.warning(msg, *args)


class DatagramSink(Protocol):
    def send(self, payload: bytes) -> bool:
        """Send one datagram. Must never block or raise; return success."""
        ...

    def close(self) -> None: ...


@dataclass(slots=True)
class SinkStats:
    sent: int = 0
    failed: int = 0
    last_error: str | None = None


class UdpSender:
    """Non-blocking UDP datagram sender bound to one destination."""

    def __init__(self, host: str, port: int, clock: Clock, logger: logging.Logger | None = None) -> None:
        if not (0 < port < 65536):
            raise ValueError(f"invalid UDP port {port}")
        # Resolve once at startup so the hot path never does DNS. Errors here are
        # configuration errors and are allowed to raise (before the loop starts).
        infos = socket.getaddrinfo(host, port, socket.AF_INET, socket.SOCK_DGRAM)
        if not infos:
            raise ValueError(f"cannot resolve {host!r}")
        self._addr: tuple[str, int] = infos[0][4][:2]  # type: ignore[assignment]
        self._logger = logger or log
        try:
            if not ipaddress.ip_address(self._addr[0]).is_loopback:
                self._logger.warning(
                    "Sending tracking events to non-loopback address %s. The protocol "
                    "requires authentication before exposing beyond localhost.",
                    self._addr[0],
                )
        except ValueError:
            pass
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._sock.setblocking(False)
        self._rl = RateLimitedLog(self._logger, clock)
        self.stats = SinkStats()

    @property
    def address(self) -> tuple[str, int]:
        return self._addr

    def send(self, payload: bytes) -> bool:
        try:
            self._sock.sendto(payload, self._addr)
        except BlockingIOError:
            self.stats.failed += 1
            self.stats.last_error = "send buffer full"
            self._rl.warning("udp-full", "UDP send buffer full; dropping datagram")
            return False
        except OSError as exc:  # includes ConnectionResetError on Windows
            self.stats.failed += 1
            self.stats.last_error = str(exc)
            self._rl.warning("udp-error", "UDP send to %s:%d failed: %s", self._addr[0], self._addr[1], exc)
            return False
        except Exception as exc:  # pragma: no cover - defensive: never raise into loop
            self.stats.failed += 1
            self.stats.last_error = repr(exc)
            self._rl.warning("udp-unexpected", "Unexpected UDP send error: %r", exc)
            return False
        self.stats.sent += 1
        return True

    def close(self) -> None:
        try:
            self._sock.close()
        except OSError:
            pass


class MemorySink:
    """In-memory sink for tests and dry runs."""

    def __init__(self) -> None:
        self.payloads: list[bytes] = []
        self.fail = False

    def send(self, payload: bytes) -> bool:
        if self.fail:
            return False
        self.payloads.append(payload)
        return True

    def close(self) -> None:
        pass


class HeartbeatScheduler:
    """Decides when a HEARTBEAT is due (sender rule 1: every 500 ms).

    The first heartbeat is due immediately. The cadence is anchored (no drift
    from tick jitter); after a stall longer than one interval it resumes one
    interval after the late heartbeat instead of sending a burst.
    """

    def __init__(self, interval_ms: int = 500) -> None:
        if interval_ms <= 0:
            raise ValueError("heartbeat interval must be > 0")
        self._interval = interval_ms
        self._next_due: int | None = None

    @property
    def interval_ms(self) -> int:
        return self._interval

    def due(self, now_ms: int) -> bool:
        return self._next_due is None or now_ms >= self._next_due

    def mark_sent(self, now_ms: int) -> None:
        if self._next_due is None:
            self._next_due = now_ms + self._interval
            return
        self._next_due += self._interval
        if now_ms >= self._next_due:
            self._next_due = now_ms + self._interval


class RollingRateLimiter:
    """At most ``max_count`` messages per rolling ``window_ms``.

    ``allow(now, limit)`` lets a caller use a lower per-call ceiling: the
    emitter caps action events below the total so state events always have
    headroom, while the total never exceeds ``max_count`` (sender rule 5).
    """

    def __init__(self, max_count: int = 60, window_ms: int = 1000) -> None:
        self._max = max_count
        self._window = window_ms
        self._times: deque[int] = deque()

    @property
    def max_count(self) -> int:
        return self._max

    def allow(self, now_ms: int, limit: int | None = None) -> bool:
        while self._times and now_ms - self._times[0] >= self._window:
            self._times.popleft()
        ceiling = self._max if limit is None else min(limit, self._max)
        if len(self._times) >= ceiling:
            return False
        self._times.append(now_ms)
        return True


def state_reserve(max_messages_per_second: int) -> int:
    """Slots per second kept free for state events (heartbeats, GUARD_OFF, ...)."""
    return min(10, max_messages_per_second // 2)


@dataclass(slots=True)
class EmitterStats:
    sent: int = 0
    send_failed: int = 0
    dropped_low_confidence: int = 0
    dropped_rate_limit: int = 0
    dropped_invalid: int = 0
    heartbeats: int = 0
    by_event: dict[str, int] = field(default_factory=dict)


class EventEmitter:
    """Turns detections into protocol messages and sends them.

    * assigns ``session_id`` / ``seq`` (via :class:`Session`),
    * stamps ``timestamp_ms`` from the injected monotonic clock at send time and
      ``capture_latency_ms`` = send time - frame capture time,
    * enforces ``min_confidence`` on action events (sender rule 3); state
      events are always sent with confidence 1.0,
    * caps total output at ``max_messages_per_second`` (sender rule 5), with
      action events limited to ``max - state_reserve`` so state events
      (HEARTBEAT, GUARD_OFF, TRACKING_*) always have headroom,
    * sends HEARTBEAT with the current :class:`TrackerState` from :meth:`tick`
      (sender rule 1).

    Per-action cooldowns (sender rule 2) and GUARD_OFF-before-TRACKING_LOST
    (sender rule 4) are applied upstream by the classifier/pipeline, which own
    that state.
    """

    def __init__(
        self,
        sink: DatagramSink,
        clock: Clock,
        source: Source,
        *,
        min_confidence: float = 0.6,
        heartbeat_interval_ms: int = 500,
        max_messages_per_second: int = 60,
        session: Session | None = None,
    ) -> None:
        if not (0.0 <= min_confidence <= 1.0):
            raise ValueError("min_confidence must be in [0,1]")
        self._sink = sink
        self._clock = clock
        self._source = Source(source)
        self._min_conf = min_confidence
        self._session = session or Session()
        self._heartbeat = HeartbeatScheduler(heartbeat_interval_ms)
        self._limiter = RollingRateLimiter(max_messages_per_second, 1000)
        self._action_limit = max(1, max_messages_per_second - state_reserve(max_messages_per_second))
        self._listeners: list[Callable[[TrackingMessage], None]] = []
        self._rl = RateLimitedLog(log, clock)
        self.stats = EmitterStats()

    @property
    def session_id(self) -> str:
        return self._session.session_id

    @property
    def min_confidence(self) -> float:
        return self._min_conf

    def add_listener(self, fn: Callable[[TrackingMessage], None]) -> None:
        """Called after each successful build+send attempt (for preview/CLI output)."""
        self._listeners.append(fn)

    def emit(
        self,
        event: EventType,
        confidence: float,
        capture_ts_ms: int | None = None,
    ) -> TrackingMessage | None:
        event = EventType(event)
        if event in ACTION_EVENTS and confidence < self._min_conf:
            self.stats.dropped_low_confidence += 1
            log.debug("dropping %s: confidence %.3f < %.3f", event, confidence, self._min_conf)
            return None
        if event is EventType.HEARTBEAT:
            raise ValueError("HEARTBEAT is sent by tick(state), not emit()")
        if event not in ACTION_EVENTS:
            confidence = 1.0
        return self._send(event, confidence, capture_ts_ms)

    def tick(self, state: TrackerState) -> TrackingMessage | None:
        """Send a HEARTBEAT carrying ``state`` if one is due. Call every loop iteration."""
        now = self._clock.now_ms()
        if not self._heartbeat.due(now):
            return None
        self._heartbeat.mark_sent(now)
        msg = self._send(EventType.HEARTBEAT, 1.0, None, state)
        if msg is not None:
            self.stats.heartbeats += 1
        return msg

    def _send(
        self,
        event: EventType,
        confidence: float,
        capture_ts_ms: int | None,
        state: TrackerState | None = None,
    ) -> TrackingMessage | None:
        now = self._clock.now_ms()
        limit = self._action_limit if event in ACTION_EVENTS else None
        if not self._limiter.allow(now, limit):
            self.stats.dropped_rate_limit += 1
            self._rl.warning("rate", "Outgoing rate limit reached; dropping %s", event)
            return None
        latency = None if capture_ts_ms is None else now - capture_ts_ms
        try:
            msg = make_message(self._session, event, confidence, now, self._source, latency, state)
            payload = msg.to_bytes()
        except ValueError as exc:
            self.stats.dropped_invalid += 1
            self._rl.warning("invalid", "Not sending invalid %s message: %s", event, exc)
            return None
        if self._sink.send(payload):
            self.stats.sent += 1
            self.stats.by_event[event.value] = self.stats.by_event.get(event.value, 0) + 1
        else:
            self.stats.send_failed += 1
        for fn in self._listeners:
            try:
                fn(msg)
            except Exception:  # pragma: no cover - listeners must not break sending
                log.exception("emitter listener failed")
        return msg

    def close(self) -> None:
        self._sink.close()
