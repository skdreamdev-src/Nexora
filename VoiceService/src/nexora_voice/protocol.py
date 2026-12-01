"""Voice Link Protocol v1 (Documentation/Technical/Voice_Link_Protocol.md).

NDJSON over TCP loopback. This module encodes messages and validates both directions,
so the service can reject bad input from the game and tests can check what the service
sends exactly as the game would.
"""

from __future__ import annotations

import json
import math
from typing import Any

VERSION = 1
DEFAULT_PORT = 47781
MAX_LINE_BYTES = 4 * 1024 * 1024
SAMPLE_RATES = (16000, 22050, 24000, 44100, 48000)
MIC_STATES = ("off", "listening", "hearing", "processing", "muted", "unavailable")
MAX_SPEECH_SECONDS = 15.0


class ProtocolError(ValueError):
    pass


def encode(message: dict[str, Any]) -> bytes:
    """One line of UTF-8 JSON with the protocol version, terminated by a newline."""
    body = {"v": VERSION, **message}
    line = json.dumps(body, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    data = line.encode("utf-8") + b"\n"
    if len(data) > MAX_LINE_BYTES:
        raise ProtocolError(f"message too large ({len(data)} bytes)")
    return data


# ---------------------------------------------------------------- field checks

def _str(m: dict, key: str, max_len: int, min_len: int = 0) -> str:
    v = m.get(key)
    if not isinstance(v, str):
        raise ProtocolError(f"'{key}' must be a string")
    if not min_len <= len(v) <= max_len:
        raise ProtocolError(f"'{key}' length {len(v)} outside {min_len}..{max_len}")
    return v


def _bool(m: dict, key: str) -> bool:
    v = m.get(key)
    if not isinstance(v, bool):
        raise ProtocolError(f"'{key}' must be a boolean")
    return v


def _int(m: dict, key: str, lo: int, hi: int = 2**53) -> int:
    v = m.get(key)
    if isinstance(v, bool) or not isinstance(v, int):
        # Integral floats (1.0) are accepted: some JSON writers emit them.
        if isinstance(v, float) and math.isfinite(v) and v.is_integer():
            v = int(v)
        else:
            raise ProtocolError(f"'{key}' must be an integer")
    if not lo <= v <= hi:
        raise ProtocolError(f"'{key}' = {v} outside {lo}..{hi}")
    return v


def _num(m: dict, key: str, lo: float, hi: float) -> float:
    v = m.get(key)
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(float(v)):
        raise ProtocolError(f"'{key}' must be a finite number")
    if not lo <= float(v) <= hi:
        raise ProtocolError(f"'{key}' = {v} outside {lo}..{hi}")
    return float(v)


def _str_list(m: dict, key: str, max_items: int, max_len: int) -> list[str]:
    v = m.get(key)
    if not isinstance(v, list) or len(v) > max_items:
        raise ProtocolError(f"'{key}' must be a list of at most {max_items} strings")
    for item in v:
        if not isinstance(item, str) or len(item) > max_len:
            raise ProtocolError(f"'{key}' items must be strings of at most {max_len} characters")
    return list(v)


def _context(m: dict) -> dict[str, Any]:
    v = m.get("context")
    if not isinstance(v, dict) or len(v) > 32:
        raise ProtocolError("'context' must be an object with at most 32 keys")
    out: dict[str, Any] = {}
    for k, val in v.items():
        if not isinstance(k, str) or len(k) > 32:
            raise ProtocolError("context keys must be short strings")
        if isinstance(val, bool) or isinstance(val, str) and len(val) <= 200:
            out[k] = val
        elif isinstance(val, (int, float)) and math.isfinite(float(val)):
            out[k] = val
        elif isinstance(val, list) and len(val) <= 12 and all(isinstance(i, str) and len(i) <= 120 for i in val):
            out[k] = list(val)
        else:
            raise ProtocolError(f"context value for '{k}' has an unsupported type or size")
    return out


# ---------------------------------------------------------------- game -> service

def parse_line(line: bytes) -> dict[str, Any]:
    if len(line) > MAX_LINE_BYTES:
        raise ProtocolError("line too long")
    try:
        m = json.loads(line.decode("utf-8"), parse_constant=_reject_constant)
    except (UnicodeDecodeError, json.JSONDecodeError) as e:
        raise ProtocolError(f"invalid JSON: {e}") from e
    if not isinstance(m, dict):
        raise ProtocolError("message must be a JSON object")
    if m.get("v") != VERSION or isinstance(m.get("v"), bool):
        raise ProtocolError(f"unsupported protocol version {m.get('v')!r}")
    if not isinstance(m.get("type"), str):
        raise ProtocolError("missing 'type'")
    return m


def _reject_constant(name: str) -> Any:
    raise ProtocolError(f"non-finite number {name}")


def validate_from_game(m: dict[str, Any]) -> dict[str, Any] | None:
    """Returns the validated message, or None for an unknown type (ignored)."""
    t = m["type"]
    if t == "hello":
        return {"type": t, "client": _str(m, "client", 64), "persona": _str(m, "persona", 64, 1)}
    if t == "config":
        return {
            "type": t,
            "mic_enabled": _bool(m, "mic_enabled"),
            "push_to_talk": _bool(m, "push_to_talk"),
            "input_device": _str(m, "input_device", 128),
            "tts_enabled": _bool(m, "tts_enabled"),
            "llm_enabled": _bool(m, "llm_enabled"),
        }
    if t == "ptt":
        return {"type": t, "down": _bool(m, "down")}
    if t == "say":
        return {"type": t, "id": _int(m, "id", 1), "text": _str(m, "text", 300, 1), "style": _str(m, "style", 16)}
    if t == "generate":
        return {
            "type": t,
            "id": _int(m, "id", 1),
            "utterance": _str(m, "utterance", 300, 1),
            "intent": _str(m, "intent", 24),
            "context": _context(m),
            "recent_lines": _str_list(m, "recent_lines", 8, 300),
            "max_words": _int(m, "max_words", 3, 40),
            "actions": _str_list(m, "actions", 8, 24),
        }
    if t == "cancel":
        return {"type": t, "id": _int(m, "id", 0)}
    if t == "ping":
        return {"type": t}
    return None


# ---------------------------------------------------------------- service -> game

def _provider(m: dict, key: str) -> None:
    p = m.get(key)
    if not isinstance(p, dict):
        raise ProtocolError(f"'{key}' must be an object")
    _str(p, "provider", 32)
    _bool(p, "ready")
    _str(p, "detail", 200)


def validate_from_service(m: dict[str, Any]) -> dict[str, Any] | None:
    """What the game accepts (mirrors the C++ validator; used by tests and the debug client)."""
    t = m["type"]
    if t == "hello":
        _str(m, "service", 64)
        for k in ("stt", "tts", "llm"):
            _provider(m, k)
        _str_list(m, "devices", 32, 128)
    elif t == "status":
        if _str(m, "mic", 16) not in MIC_STATES:
            raise ProtocolError("unknown mic state")
        _num(m, "level", 0.0, 1.0)
        _str(m, "detail", 200)
    elif t == "utterance":
        _int(m, "id", 1)
        _str(m, "text", 300, 1)
        _num(m, "confidence", 0.0, 1.0)
        _int(m, "duration_ms", 0)
        _int(m, "stt_ms", 0)
    elif t == "speech":
        _int(m, "id", 1)
        rate = _int(m, "sample_rate", 1)
        if rate not in SAMPLE_RATES:
            raise ProtocolError("unsupported sample rate")
        if m.get("format") != "pcm_s16le":
            raise ProtocolError("unsupported audio format")
        audio = _str(m, "audio", MAX_LINE_BYTES)
        if len(audio) * 3 // 4 > MAX_SPEECH_SECONDS * rate * 2 + 4:
            raise ProtocolError("audio longer than the limit")
        _int(m, "tts_ms", 0)
        if "part" in m:
            _int(m, "part", 0, 32)
        if "final" in m:
            _bool(m, "final")
    elif t in ("speech_error", "reply_error"):
        _int(m, "id", 1)
        _str(m, "reason", 200)
    elif t == "reply":
        _int(m, "id", 1)
        _str(m, "text", 300, 1)
        _str(m, "action", 24)
        _str(m, "provider", 32)
        _int(m, "llm_ms", 0)
    elif t == "error":
        _str(m, "reason", 200)
    elif t == "ping":
        pass
    else:
        return None
    return m


def clip(text: str, max_len: int) -> str:
    """Shortens free text (error reasons, details) to a field's limit."""
    text = " ".join(str(text).split())
    return text if len(text) <= max_len else text[: max_len - 1] + "…"
