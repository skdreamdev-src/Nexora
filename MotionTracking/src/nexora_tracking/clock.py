"""Monotonic millisecond clocks. Tests inject :class:`FakeClock`; nothing sleeps."""

from __future__ import annotations

import time
from typing import Protocol


class Clock(Protocol):
    def now_ms(self) -> int:
        """Monotonic milliseconds (never wall-clock)."""
        ...


class MonotonicClock:
    """``time.monotonic_ns`` relative to construction, so values start near 0.

    The contract only requires ``timestamp_ms`` to be a non-negative monotonic
    value comparable within one session; a process-relative origin satisfies
    that and keeps numbers small.
    """

    def __init__(self) -> None:
        self._origin_ns = time.monotonic_ns()

    def now_ms(self) -> int:
        return (time.monotonic_ns() - self._origin_ns) // 1_000_000

    def ms_from_monotonic_ns(self, t_ns: int) -> int:
        """Convert a raw ``time.monotonic_ns()`` reading onto this clock."""
        return max(0, (t_ns - self._origin_ns) // 1_000_000)


class FakeClock:
    """Manually advanced clock for deterministic tests."""

    def __init__(self, start_ms: int = 0) -> None:
        self._now = int(start_ms)

    def now_ms(self) -> int:
        return self._now

    def advance(self, ms: int) -> None:
        if ms < 0:
            raise ValueError("FakeClock cannot go backwards")
        self._now += int(ms)

    def set(self, ms: int) -> None:
        if ms < self._now:
            raise ValueError("FakeClock cannot go backwards")
        self._now = int(ms)
