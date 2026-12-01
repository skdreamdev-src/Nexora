"""Tracking Event Protocol v1 (see Documentation/Technical/Tracking_Event_Protocol.md).

This module is the single place that knows the wire format. It provides:

* :class:`EventType` / :class:`Source` enums with the exact wire names,
* :class:`TrackingMessage` with :meth:`TrackingMessage.to_json` producing the
  compact wire JSON (key order matches the document examples; integer fields
  are always encoded without fraction/exponent),
* :class:`TrackerState` - the three state fields every HEARTBEAT must carry,
* :func:`validate_datagram` implementing the receiver-side *field* rules so tests
  can prove everything the tracker sends would be accepted,
* :class:`Session` for session-id generation and the monotonic ``seq`` counter.

The stateful receiver rules (retired sessions, sequence tracking, rate limits,
state reconciliation, connection state) live in :mod:`nexora_tracking.listener`.
"""

from __future__ import annotations

import json
import math
import numbers
import re
import secrets
from dataclasses import dataclass, field
from enum import StrEnum
from typing import Any, Final

SCHEMA_VERSION: Final = 1
MAX_DATAGRAM_BYTES: Final = 1024
MAX_SEQ_EXCLUSIVE: Final = 2**53
MAX_TIMESTAMP_EXCLUSIVE: Final = 2**53
MAX_CAPTURE_LATENCY_MS: Final = 5000
SESSION_ID_PATTERN: Final = re.compile(r"[A-Za-z0-9_-]{8,32}")
DEFAULT_HOST: Final = "127.0.0.1"
DEFAULT_PORT: Final = 47777

#: Boolean state fields, required on HEARTBEAT and ignored on other events.
STATE_FIELDS: Final = ("guard_active", "tracking_ok", "calibrated")


class EventType(StrEnum):
    LEFT_PUNCH = "LEFT_PUNCH"
    RIGHT_PUNCH = "RIGHT_PUNCH"
    GUARD_ON = "GUARD_ON"
    GUARD_OFF = "GUARD_OFF"
    DODGE_LEFT = "DODGE_LEFT"
    DODGE_RIGHT = "DODGE_RIGHT"
    CALIBRATED = "CALIBRATED"
    TRACKING_LOST = "TRACKING_LOST"
    TRACKING_RESTORED = "TRACKING_RESTORED"
    HEARTBEAT = "HEARTBEAT"


class Source(StrEnum):
    WEBCAM = "webcam"
    KEYBOARD = "keyboard"
    SYNTHETIC = "synthetic"


#: "Action vs state events" table: action events are filtered by
#: ``min_confidence`` and subject to the receiver's action rate limit.
ACTION_EVENTS: Final = frozenset(
    {
        EventType.LEFT_PUNCH,
        EventType.RIGHT_PUNCH,
        EventType.GUARD_ON,
        EventType.DODGE_LEFT,
        EventType.DODGE_RIGHT,
    }
)
#: State events: always sent, always with confidence 1.0.
STATE_EVENTS: Final = frozenset(set(EventType) - ACTION_EVENTS)

_REQUIRED_FIELDS: Final = (
    "schema_version",
    "event",
    "confidence",
    "timestamp_ms",
    "seq",
    "session_id",
    "source",
)


@dataclass(frozen=True, slots=True)
class TrackerState:
    """Current tracker state carried by every HEARTBEAT (sender rule 1)."""

    guard_active: bool
    tracking_ok: bool
    calibrated: bool


def new_session_id() -> str:
    """Return a random 16-char id from ``[A-Za-z0-9_-]`` (contract: 8-32 chars)."""
    # token_urlsafe(12) -> 16 chars of the URL-safe base64 alphabet, which is
    # exactly [A-Za-z0-9_-]; 96 bits of entropy.
    sid = secrets.token_urlsafe(12)
    assert SESSION_ID_PATTERN.fullmatch(sid), sid
    return sid


class Session:
    """Session id plus the per-session monotonic ``seq`` counter.

    ``seq`` starts at 0 and increments by exactly 1 for every message built.
    If it would ever reach 2^53 (millions of years at 60 msg/s) a new session id
    is generated, which the contract defines as a sequence reset.
    """

    def __init__(self, session_id: str | None = None) -> None:
        sid = session_id if session_id is not None else new_session_id()
        if not SESSION_ID_PATTERN.fullmatch(sid):
            raise ValueError(f"invalid session_id {sid!r}")
        self._session_id = sid
        self._next_seq = 0

    @property
    def session_id(self) -> str:
        return self._session_id

    @property
    def next_seq_preview(self) -> int:
        return self._next_seq

    def take_seq(self) -> tuple[str, int]:
        if self._next_seq >= MAX_SEQ_EXCLUSIVE:
            self._session_id = new_session_id()
            self._next_seq = 0
        seq = self._next_seq
        self._next_seq += 1
        return self._session_id, seq


def _wire_int(name: str, v: Any) -> int:
    """Integer for the wire: never a float, never a bool (contract: no fraction/exponent)."""
    if isinstance(v, bool):
        raise ValueError(f"{name} must be an integer, got bool")
    if isinstance(v, numbers.Integral):
        return int(v)
    if isinstance(v, float) and math.isfinite(v) and v.is_integer():
        return int(v)
    raise ValueError(f"{name} must be an integer, got {v!r}")


@dataclass(frozen=True, slots=True)
class TrackingMessage:
    event: EventType
    confidence: float
    timestamp_ms: int
    seq: int
    session_id: str
    source: Source
    capture_latency_ms: int | None = None
    guard_active: bool | None = None
    tracking_ok: bool | None = None
    calibrated: bool | None = None
    schema_version: int = field(default=SCHEMA_VERSION)

    @property
    def state(self) -> TrackerState | None:
        if self.guard_active is None or self.tracking_ok is None or self.calibrated is None:
            return None
        return TrackerState(self.guard_active, self.tracking_ok, self.calibrated)

    def to_dict(self) -> dict[str, Any]:
        d: dict[str, Any] = {
            "schema_version": _wire_int("schema_version", self.schema_version),
            "event": str(self.event),
            "confidence": float(self.confidence),
            "timestamp_ms": _wire_int("timestamp_ms", self.timestamp_ms),
            "seq": _wire_int("seq", self.seq),
            "session_id": self.session_id,
            "source": str(self.source),
        }
        if self.capture_latency_ms is not None:
            d["capture_latency_ms"] = _wire_int("capture_latency_ms", self.capture_latency_ms)
        if self.event is EventType.HEARTBEAT:
            # Only HEARTBEAT carries state; receivers ignore it elsewhere, so
            # other events stay small. Missing state -> validation rejects it.
            for name in STATE_FIELDS:
                value = getattr(self, name)
                if value is not None:
                    d[name] = bool(value)
        return d

    def to_json(self) -> str:
        """Compact wire JSON. ``allow_nan=False`` guarantees strict JSON."""
        return json.dumps(self.to_dict(), separators=(",", ":"), allow_nan=False, ensure_ascii=True)

    def to_bytes(self) -> bytes:
        """UTF-8 datagram payload; raises ValueError if it violates the contract."""
        payload = self.to_json().encode("utf-8")
        result = validate_datagram(payload)
        if not result.ok:
            raise ValueError(f"refusing to build invalid message: {'; '.join(result.errors)}")
        return payload


def make_message(
    session: Session,
    event: EventType,
    confidence: float,
    timestamp_ms: int,
    source: Source,
    capture_latency_ms: int | None = None,
    state: TrackerState | None = None,
) -> TrackingMessage:
    """Build a message, clamping/rounding values into contract range.

    Confidence is rounded to 3 decimals and clamped to [0, 1] (forced to 1.0
    for state events); latency is clamped to [0, 5000]. ``state`` is required
    for HEARTBEAT and ignored for every other event.
    """
    event = EventType(event)
    if not math.isfinite(confidence):
        raise ValueError("confidence must be finite")
    if event is EventType.HEARTBEAT and state is None:
        raise ValueError("HEARTBEAT requires tracker state (guard_active, tracking_ok, calibrated)")
    conf = 1.0 if event in STATE_EVENTS else round(min(1.0, max(0.0, float(confidence))), 3)
    lat = None
    if capture_latency_ms is not None:
        lat = int(min(MAX_CAPTURE_LATENCY_MS, max(0, int(capture_latency_ms))))
    sid, seq = session.take_seq()
    st = state if event is EventType.HEARTBEAT else None
    return TrackingMessage(
        event=event,
        confidence=conf,
        timestamp_ms=max(0, int(timestamp_ms)),
        seq=seq,
        session_id=sid,
        source=Source(source),
        capture_latency_ms=lat,
        guard_active=None if st is None else bool(st.guard_active),
        tracking_ok=None if st is None else bool(st.tracking_ok),
        calibrated=None if st is None else bool(st.calibrated),
    )


# --------------------------------------------------------------------------- #
# Receiver-side field validation (rules 1 and 2 of the contract)
# --------------------------------------------------------------------------- #


@dataclass(frozen=True, slots=True)
class ValidationResult:
    ok: bool
    errors: tuple[str, ...] = ()
    data: dict[str, Any] | None = None

    @property
    def event(self) -> str | None:
        return None if self.data is None else self.data.get("event")


def _reject_constant(name: str) -> Any:
    raise ValueError(f"non-standard JSON constant {name}")


def _is_integral(v: Any) -> bool:
    """Receiver rule: any JSON number with an integral value (42 or 42.0), never bool."""
    if isinstance(v, bool):
        return False
    if isinstance(v, int):
        return True
    return isinstance(v, float) and math.isfinite(v) and v.is_integer()


def _is_number(v: Any) -> bool:
    """A finite JSON number, never bool. Python ints are exact (no float
    conversion), so a huge integer such as 400 digits is a number that simply
    fails the range check instead of raising OverflowError."""
    if isinstance(v, bool):
        return False
    if isinstance(v, int):
        return True
    return isinstance(v, float) and math.isfinite(v)


def validate_fields(data: Any) -> list[str]:
    """Validate a decoded JSON value against the message field table."""
    if not isinstance(data, dict):
        return ["datagram is not a JSON object"]
    errors: list[str] = []
    for name in _REQUIRED_FIELDS:
        if name not in data:
            errors.append(f"missing required field '{name}'")
    if data.get("event") == EventType.HEARTBEAT.value:
        for name in STATE_FIELDS:
            if name not in data:
                errors.append(f"missing required field '{name}' (required on HEARTBEAT)")
    if errors:
        return errors

    sv = data["schema_version"]
    if not _is_integral(sv) or sv != SCHEMA_VERSION:
        errors.append(f"schema_version must be integer {SCHEMA_VERSION}, got {sv!r}")

    ev = data["event"]
    if not isinstance(ev, str) or ev not in EventType.__members__:
        errors.append(f"unknown event {ev!r}")

    conf = data["confidence"]
    if not _is_number(conf) or not (0.0 <= conf <= 1.0):
        errors.append(f"confidence must be a number in [0,1], got {conf!r}")

    ts = data["timestamp_ms"]
    if not _is_integral(ts) or not (0 <= ts < MAX_TIMESTAMP_EXCLUSIVE):
        errors.append(f"timestamp_ms must be an integer in [0, 2^53), got {ts!r}")

    seq = data["seq"]
    if not _is_integral(seq) or not (0 <= seq < MAX_SEQ_EXCLUSIVE):
        errors.append(f"seq must be an integer in [0, 2^53), got {seq!r}")

    sid = data["session_id"]
    if not isinstance(sid, str) or not SESSION_ID_PATTERN.fullmatch(sid):
        errors.append(f"session_id must match [A-Za-z0-9_-]{{8,32}}, got {sid!r}")

    src = data["source"]
    if not isinstance(src, str) or src not in {s.value for s in Source}:
        errors.append(f"source must be webcam|keyboard|synthetic, got {src!r}")

    if "capture_latency_ms" in data:
        lat = data["capture_latency_ms"]
        if not _is_integral(lat) or not (0 <= lat <= MAX_CAPTURE_LATENCY_MS):
            errors.append(f"capture_latency_ms must be an integer in [0,5000], got {lat!r}")

    if ev == EventType.HEARTBEAT.value:
        for name in STATE_FIELDS:
            if not isinstance(data[name], bool):  # JSON true/false only, not 0/1
                errors.append(f"{name} must be a boolean, got {data[name]!r}")
    return errors


def validate_datagram(payload: bytes) -> ValidationResult:
    """Apply receiver rules 1-2 to a raw datagram payload."""
    if len(payload) > MAX_DATAGRAM_BYTES:
        return ValidationResult(False, (f"datagram is {len(payload)} bytes (> {MAX_DATAGRAM_BYTES})",))
    try:
        text = payload.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        return ValidationResult(False, (f"not valid UTF-8: {exc}",))
    if text.startswith("﻿"):
        return ValidationResult(False, ("UTF-8 BOM is not allowed",))
    try:
        data = json.loads(text, parse_constant=_reject_constant)
    except (ValueError, RecursionError) as exc:
        return ValidationResult(False, (f"invalid JSON: {exc}",))
    errors = validate_fields(data)
    if errors:
        return ValidationResult(False, tuple(errors), data if isinstance(data, dict) else None)
    return ValidationResult(True, (), data)
