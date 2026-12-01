from __future__ import annotations

import json
import re

import pytest

from conftest import PROTOCOL_DOC
from nexora_tracking.protocol import (
    ACTION_EVENTS,
    MAX_DATAGRAM_BYTES,
    SESSION_ID_PATTERN,
    STATE_EVENTS,
    EventType,
    Session,
    Source,
    TrackerState,
    TrackingMessage,
    make_message,
    new_session_id,
    validate_datagram,
)

DOC_EXAMPLE = (
    '{"schema_version":1,"event":"LEFT_PUNCH","confidence":0.87,"timestamp_ms":123456,'
    '"seq":42,"session_id":"k3J9xQ2b","source":"webcam","capture_latency_ms":38}'
)
DOC_HEARTBEAT = (
    '{"schema_version":1,"event":"HEARTBEAT","confidence":1.0,"timestamp_ms":123500,"seq":43,'
    '"session_id":"k3J9xQ2b","source":"webcam","guard_active":true,"tracking_ok":true,"calibrated":true}'
)
STATE = TrackerState(guard_active=False, tracking_ok=True, calibrated=True)
INT_FIELDS = ("schema_version", "timestamp_ms", "seq", "capture_latency_ms")


def _valid() -> dict:
    return json.loads(DOC_EXAMPLE)


def _encode(d: dict) -> bytes:
    return json.dumps(d, separators=(",", ":")).encode()


def test_to_json_matches_documented_examples_byte_for_byte() -> None:
    msg = TrackingMessage(EventType.LEFT_PUNCH, 0.87, 123456, 42, "k3J9xQ2b", Source.WEBCAM, 38)
    assert msg.to_json() == DOC_EXAMPLE
    assert msg.to_bytes() == DOC_EXAMPLE.encode("utf-8")
    hb = TrackingMessage(
        EventType.HEARTBEAT, 1.0, 123500, 43, "k3J9xQ2b", Source.WEBCAM,
        guard_active=True, tracking_ok=True, calibrated=True,
    )
    assert hb.to_json() == DOC_HEARTBEAT
    assert validate_datagram(hb.to_bytes()).ok


@pytest.mark.skipif(not PROTOCOL_DOC.is_file(), reason="protocol document not present")
def test_documented_examples_and_tables_match_implementation() -> None:
    text = PROTOCOL_DOC.read_text(encoding="utf-8")
    m = re.search(r"```json\s*(.*?)\s*```", text, re.S)
    assert m is not None
    assert m.group(1).splitlines() == [DOC_EXAMPLE, DOC_HEARTBEAT]
    section = text.split("## Event names", 1)[1].split("##", 1)[0]
    documented = set(re.findall(r"^\| `([A-Z_]+)` \|", section, re.M))
    assert documented == {e.value for e in EventType}
    kinds = text.split("## Action vs state events", 1)[1].split("##", 1)[0]
    action_row = next(line for line in kinds.splitlines() if line.startswith("| Action"))
    state_row = next(line for line in kinds.splitlines() if line.startswith("| State"))
    assert set(re.findall(r"`([A-Z_]+)`", action_row)) == {e.value for e in ACTION_EVENTS}
    assert set(re.findall(r"`([A-Z_]+)`", state_row)) == {e.value for e in STATE_EVENTS}


def test_heartbeat_carries_state_and_no_latency() -> None:
    s = Session("abcdefgh")
    msg = make_message(s, EventType.HEARTBEAT, 0.3, 10, Source.SYNTHETIC, state=STATE)
    d = json.loads(msg.to_json())
    assert "capture_latency_ms" not in d
    assert d["confidence"] == 1.0  # state event
    assert (d["guard_active"], d["tracking_ok"], d["calibrated"]) == (False, True, True)
    assert validate_datagram(msg.to_bytes()).ok


def test_heartbeat_without_state_cannot_be_built() -> None:
    with pytest.raises(ValueError):
        make_message(Session("abcdefgh"), EventType.HEARTBEAT, 1.0, 10, Source.SYNTHETIC)


def test_state_fields_only_encoded_on_heartbeat() -> None:
    m = make_message(Session("abcdefgh"), EventType.LEFT_PUNCH, 0.9, 10, Source.WEBCAM, state=STATE)
    d = json.loads(m.to_json())
    assert not {"guard_active", "tracking_ok", "calibrated"} & set(d)


@pytest.mark.parametrize("field", ["guard_active", "tracking_ok", "calibrated"])
def test_heartbeat_missing_state_field_rejected(field: str) -> None:
    d = json.loads(DOC_HEARTBEAT)
    del d[field]
    r = validate_datagram(_encode(d))
    assert not r.ok and field in r.errors[0]


@pytest.mark.parametrize("field", ["guard_active", "tracking_ok", "calibrated"])
@pytest.mark.parametrize("value", [0, 1, 1.0, "true", None, [True]])
def test_heartbeat_state_field_must_be_boolean(field: str, value: object) -> None:
    d = json.loads(DOC_HEARTBEAT)
    d[field] = value
    assert not validate_datagram(_encode(d)).ok


def test_state_fields_ignored_on_other_events() -> None:
    d = _valid()
    d.update(guard_active=1, tracking_ok="yes", calibrated=None)  # wrong types, but ignored
    assert validate_datagram(_encode(d)).ok


FRACTIONAL_INT = re.compile(r'"(' + "|".join(INT_FIELDS) + r')":-?\d+[.eE]')


@pytest.mark.parametrize("field", INT_FIELDS)
def test_encoder_never_emits_fractional_integers(field: str) -> None:
    base: dict = dict(
        event=EventType.LEFT_PUNCH, confidence=0.87, timestamp_ms=123456, seq=42,
        session_id="k3J9xQ2b", source=Source.WEBCAM, capture_latency_ms=38, schema_version=1,
    )
    text = TrackingMessage(**{**base, field: float(base[field])}).to_json()  # e.g. seq=42.0 in memory
    assert text == DOC_EXAMPLE
    assert not FRACTIONAL_INT.search(text)
    assert '"seq":42.0' not in text


def test_whole_scenario_stream_has_no_fractional_integers() -> None:
    from conftest import run_scenario
    from nexora_tracking.synthetic import scenario_demo

    run = run_scenario(scenario_demo(0))
    assert len(run.sink.payloads) > 30
    for p in run.sink.payloads:
        assert not FRACTIONAL_INT.search(p.decode()), p


def test_encoder_converts_numpy_ints_and_rejects_non_integral() -> None:
    import numpy as np

    m = TrackingMessage(EventType.LEFT_PUNCH, 0.5, np.int64(7), np.int32(3), "abcdefgh", Source.WEBCAM)
    assert '"timestamp_ms":7,"seq":3,' in m.to_json()
    with pytest.raises(ValueError):
        TrackingMessage(EventType.LEFT_PUNCH, 0.5, 7, 42.5, "abcdefgh", Source.WEBCAM).to_json()
    with pytest.raises(ValueError):
        TrackingMessage(EventType.LEFT_PUNCH, 0.5, True, 1, "abcdefgh", Source.WEBCAM).to_json()


@pytest.mark.parametrize(
    ("raw", "ok"),
    [
        ('"seq":42.0', True),
        ('"seq":4.2e1', True),
        ('"seq":42.5', False),
        ('"timestamp_ms":123456.0', True),
        ('"timestamp_ms":1e3', True),
        ('"capture_latency_ms":38.0', True),
        ('"capture_latency_ms":38.5', False),
        ('"schema_version":1.0', True),
    ],
)
def test_receiver_accepts_integral_floats_as_written_on_the_wire(raw: str, ok: bool) -> None:
    key = raw.split(":")[0]
    text = re.sub(key + r":[^,}]+", raw, DOC_EXAMPLE)
    assert raw in text
    assert validate_datagram(text.encode()).ok is ok


def test_example_is_valid() -> None:
    r = validate_datagram(DOC_EXAMPLE.encode())
    assert r.ok, r.errors
    assert r.event == "LEFT_PUNCH"


@pytest.mark.parametrize(
    "field",
    ["schema_version", "event", "confidence", "timestamp_ms", "seq", "session_id", "source"],
)
def test_missing_required_field_rejected(field: str) -> None:
    d = _valid()
    del d[field]
    r = validate_datagram(_encode(d))
    assert not r.ok
    assert field in r.errors[0]


BAD_VALUES = [
    ("schema_version", 2),
    ("schema_version", "1"),
    ("schema_version", True),
    ("schema_version", 1.5),
    ("schema_version", 2.0),
    ("event", "left_punch"),
    ("event", "UPPERCUT"),
    ("event", 3),
    ("confidence", -0.01),
    ("confidence", 1.0001),
    ("confidence", "0.5"),
    ("confidence", True),
    ("confidence", None),
    ("timestamp_ms", -1),
    ("timestamp_ms", 1.5),
    ("timestamp_ms", "5"),
    ("timestamp_ms", True),
    ("timestamp_ms", 2**53),
    ("timestamp_ms", float(2**53)),
    ("seq", -1),
    ("seq", 2**53),
    ("seq", 42.5),
    ("seq", False),
    ("session_id", "abc1234"),  # 7 chars
    ("session_id", "a" * 33),
    ("session_id", "bad id!!"),
    ("session_id", "abcdefgh\n"),
    ("session_id", 12345678),
    ("source", "camera"),
    ("source", "WEBCAM"),
    ("capture_latency_ms", -1),
    ("capture_latency_ms", 5001),
    ("capture_latency_ms", None),
    ("capture_latency_ms", 1.5),
]


@pytest.mark.parametrize(("field", "value"), BAD_VALUES)
def test_invalid_field_values_rejected(field: str, value: object) -> None:
    d = _valid()
    d[field] = value
    r = validate_datagram(_encode(d))
    assert not r.ok, f"{field}={value!r} should be rejected"


GOOD_VALUES = [
    ("confidence", 0),
    ("confidence", 1),
    ("confidence", 0.0),
    ("confidence", 1.0),
    ("seq", 0),
    ("seq", 2**53 - 1),
    ("seq", 42.0),  # integral float: receivers must accept (UE stores doubles)
    ("schema_version", 1.0),
    ("timestamp_ms", 0),
    ("timestamp_ms", 2**53 - 1),
    ("timestamp_ms", 123456.0),
    ("capture_latency_ms", 38.0),
    ("session_id", "a" * 8),
    ("session_id", "Az09_-" + "x" * 26),  # 32 chars
    ("capture_latency_ms", 0),
    ("capture_latency_ms", 5000),
]


@pytest.mark.parametrize(("field", "value"), GOOD_VALUES)
def test_boundary_values_accepted(field: str, value: object) -> None:
    d = _valid()
    d[field] = value
    r = validate_datagram(_encode(d))
    assert r.ok, r.errors


@pytest.mark.parametrize("event", list(EventType))
@pytest.mark.parametrize("source", list(Source))
def test_every_event_and_source_accepted(event: EventType, source: Source) -> None:
    d = _valid()
    d["event"] = event.value
    d["source"] = source.value
    if event is EventType.HEARTBEAT:
        d.update(guard_active=False, tracking_ok=True, calibrated=False)
    assert validate_datagram(_encode(d)).ok


def test_unknown_extra_fields_ignored() -> None:
    d = _valid()
    d["future_field"] = {"nested": [1, 2, 3]}
    assert validate_datagram(_encode(d)).ok


def test_datagram_size_limit_exactly_1024_ok_1025_rejected() -> None:
    d = _valid()
    d["pad"] = ""
    base = len(_encode(d))
    d["pad"] = "x" * (MAX_DATAGRAM_BYTES - base)
    assert len(_encode(d)) == MAX_DATAGRAM_BYTES
    assert validate_datagram(_encode(d)).ok
    d["pad"] += "x"
    r = validate_datagram(_encode(d))
    assert not r.ok and "bytes" in r.errors[0]


def test_largest_possible_tracker_message_fits_in_a_datagram() -> None:
    longest = max(EventType, key=lambda e: len(e.value))
    msg = TrackingMessage(longest, 0.123, 2**53 - 1, 2**53 - 1, "Z" * 32, Source.SYNTHETIC, 5000)
    hb = TrackingMessage(
        EventType.HEARTBEAT, 1.0, 2**53 - 1, 2**53 - 1, "Z" * 32, Source.SYNTHETIC, 5000,
        guard_active=False, tracking_ok=False, calibrated=False,
    )
    for payload in (msg.to_bytes(), hb.to_bytes()):
        assert len(payload) < MAX_DATAGRAM_BYTES
        assert len(payload) < 300  # plenty of headroom


@pytest.mark.parametrize(
    "payload",
    [
        b"\xff\xfe{}",  # not UTF-8
        "﻿".encode() + DOC_EXAMPLE.encode(),  # BOM
        b"[1,2,3]",  # not an object
        b"null",
        b"",
        b'{"schema_version":1,',  # truncated
        DOC_EXAMPLE.replace("0.87", "NaN").encode(),
        DOC_EXAMPLE.replace("0.87", "Infinity").encode(),
    ],
)
def test_malformed_datagrams_rejected(payload: bytes) -> None:
    assert not validate_datagram(payload).ok


def test_session_ids_are_valid_and_unique() -> None:
    ids = {new_session_id() for _ in range(2000)}
    assert len(ids) == 2000
    assert all(SESSION_ID_PATTERN.fullmatch(i) for i in ids)


def test_session_seq_starts_at_zero_and_increments_by_one() -> None:
    s = Session()
    seqs = [make_message(s, EventType.HEARTBEAT, 1.0, i, Source.WEBCAM, state=STATE).seq for i in range(50)]
    assert seqs == list(range(50))


def test_invalid_explicit_session_id_rejected() -> None:
    with pytest.raises(ValueError):
        Session("short")


def test_make_message_clamps_and_rounds() -> None:
    s = Session("abcdefgh")
    m = make_message(s, EventType.LEFT_PUNCH, 1.7, -5, Source.WEBCAM, capture_latency_ms=99999)
    assert m.confidence == 1.0 and m.timestamp_ms == 0 and m.capture_latency_ms == 5000
    m = make_message(s, EventType.LEFT_PUNCH, 0.123456, 1, Source.WEBCAM, capture_latency_ms=-3)
    assert m.confidence == 0.123 and m.capture_latency_ms == 0
    with pytest.raises(ValueError):
        make_message(s, EventType.LEFT_PUNCH, float("nan"), 1, Source.WEBCAM)


def test_to_bytes_refuses_invalid_message() -> None:
    bad = TrackingMessage(EventType.LEFT_PUNCH, 0.5, 1, -1, "abcdefgh", Source.WEBCAM)
    with pytest.raises(ValueError):
        bad.to_bytes()
