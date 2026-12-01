"""Write the cross-language conformance vectors for Tracking Event Protocol v1.

    python scripts/make_protocol_vectors.py          # rewrite the vectors file
    python scripts/make_protocol_vectors.py --check  # exit 1 if the file is stale

Every vector is a raw datagram plus the verdict the protocol document requires
(accept or reject). The verdicts are written here by hand from the spec. They
are NOT computed by either validator, so the file can catch a bug in both:

* ``tests/test_protocol_vectors.py`` checks the Python validator, and
* ``Nexora.Tracking.Protocol.ConformanceVectors`` (Unreal automation) checks
  the C++ receiver against the same file.

Payloads are stored as hex so that invalid UTF-8, NUL bytes and BOMs survive
unchanged; ``text`` repeats the payload for readers when it is printable.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parents[2] / "Documentation" / "Technical" / "Tracking_Protocol_v1_Vectors.json"

# Base messages as (key, raw JSON value text) pairs so numbers keep their exact spelling.
BASE: list[tuple[str, str]] = [
    ("schema_version", "1"),
    ("event", '"LEFT_PUNCH"'),
    ("confidence", "0.87"),
    ("timestamp_ms", "123456"),
    ("seq", "42"),
    ("session_id", '"k3J9xQ2b"'),
    ("source", '"webcam"'),
]
HEARTBEAT: list[tuple[str, str]] = [
    ("schema_version", "1"),
    ("event", '"HEARTBEAT"'),
    ("confidence", "1.0"),
    ("timestamp_ms", "123500"),
    ("seq", "43"),
    ("session_id", '"k3J9xQ2b"'),
    ("source", '"webcam"'),
    ("guard_active", "true"),
    ("tracking_ok", "true"),
    ("calibrated", "false"),
]
REQUIRED = ["schema_version", "event", "confidence", "timestamp_ms", "seq", "session_id", "source"]
STATE_FIELDS = ["guard_active", "tracking_ok", "calibrated"]


def build(
    base: list[tuple[str, str]] = BASE,
    *,
    set_: dict[str, str] | None = None,
    drop: tuple[str, ...] = (),
    extra: list[tuple[str, str]] | None = None,
    raw_keys: bool = True,
) -> bytes:
    """Compact JSON object text from raw value texts (``set_`` replaces in place)."""
    set_ = set_ or {}
    pairs = [(k, set_.get(k, v)) for k, v in base if k not in drop]
    pairs += [(k, v) for k, v in set_.items() if k not in dict(base)]
    pairs += extra or []
    body = ",".join(f'"{k}":{v}' if raw_keys else f"{k}:{v}" for k, v in pairs)
    return ("{" + body + "}").encode("utf-8")


def cases() -> list[tuple[str, bool, bytes]]:
    c: list[tuple[str, bool, bytes]] = []

    def add(name: str, valid: bool, payload: bytes | str) -> None:
        c.append((name, valid, payload.encode("utf-8") if isinstance(payload, str) else payload))

    # ------------------------------------------------------------- accepted
    add("doc_example_punch", True,
        '{"schema_version":1,"event":"LEFT_PUNCH","confidence":0.87,"timestamp_ms":123456,"seq":42,'
        '"session_id":"k3J9xQ2b","source":"webcam","capture_latency_ms":38}')
    add("doc_example_heartbeat", True,
        '{"schema_version":1,"event":"HEARTBEAT","confidence":1.0,"timestamp_ms":123500,"seq":43,'
        '"session_id":"k3J9xQ2b","source":"webcam","guard_active":true,"tracking_ok":true,"calibrated":true}')
    for ev in ["RIGHT_PUNCH", "GUARD_ON", "GUARD_OFF", "DODGE_LEFT", "DODGE_RIGHT",
               "CALIBRATED", "TRACKING_LOST", "TRACKING_RESTORED"]:
        add(f"event_{ev.lower()}", True, build(set_={"event": f'"{ev}"'}))
    add("heartbeat_all_false", True, build(HEARTBEAT, set_={"guard_active": "false", "tracking_ok": "false"}))
    add("source_keyboard", True, build(set_={"source": '"keyboard"'}))
    add("source_synthetic", True, build(set_={"source": '"synthetic"'}))
    add("integer_written_as_float", True, build(set_={"seq": "42.0", "timestamp_ms": "123456.0"}))
    add("integer_with_exponent", True, build(set_={"seq": "1e2", "timestamp_ms": "1E+3"}))
    add("negative_zero_seq", True, build(set_={"seq": "-0"}))
    add("confidence_int_zero", True, build(set_={"confidence": "0"}))
    add("confidence_int_one", True, build(set_={"confidence": "1"}))
    add("confidence_exponent", True, build(set_={"confidence": "8.7e-1"}))
    add("max_timestamp_and_seq", True, build(set_={"timestamp_ms": "9007199254740991", "seq": "9007199254740991"}))
    add("latency_zero", True, build(extra=[("capture_latency_ms", "0")]))
    add("latency_max", True, build(extra=[("capture_latency_ms", "5000")]))
    add("latency_as_float", True, build(extra=[("capture_latency_ms", "38.0")]))
    add("session_id_8_chars", True, build(set_={"session_id": '"ab_-1234"'}))
    add("session_id_32_chars", True, build(set_={"session_id": '"' + "Ab3_-" * 6 + 'xy"'}))
    add("unknown_fields_ignored", True,
        build(extra=[("extra", '{"nested":[1,2,{"a":null}],"s":"t"}'), ("flag", "true"), ("n", "null")]))
    add("state_fields_ignored_on_action", True,
        build(extra=[("guard_active", "1"), ("tracking_ok", '"x"'), ("calibrated", "null")]))
    add("whitespace_between_tokens", True,
        b' \r\n\t{ "schema_version" : 1 ,\n "event":\t"LEFT_PUNCH", "confidence" : 0.87 , "timestamp_ms":123456,'
        b'"seq":42,"session_id":"k3J9xQ2b" , "source":"webcam"\n}\n ')
    add("escaped_key", True, build(drop=("schema_version",), extra=[("sch\\u0065ma_version", "1")]))
    add("escaped_value", True, build(set_={"event": '"LEFT\\u005FPUNCH"'}))
    add("duplicate_key_last_wins", True, build(drop=("event",), extra=[("event", '"BOGUS"'), ("event", '"LEFT_PUNCH"')]))
    add("key_order_reversed", True, "{" + ",".join(f'"{k}":{v}' for k, v in reversed(BASE)) + "}")
    add("non_ascii_in_unknown_field", True, build(extra=[("note", '"héllo ✓"')]))
    add("escaped_surrogate_pair_in_unknown_field", True, build(extra=[("note", '"\\ud83e\\udd4a"')]))
    add("lone_surrogate_escape_in_unknown_field", True, build(extra=[("note", '"\\ud800"')]))
    add("escaped_nul_in_unknown_field", True, build(extra=[("note", '"a\\u0000b"')]))
    add("all_escapes_in_unknown_field", True, build(extra=[("note", '"\\" \\\\ \\/ \\b \\f \\n \\r \\t"')]))
    add("huge_number_in_unknown_field", True, build(extra=[("big", "1e400")]))
    add("deep_nesting_in_unknown_field", True, build(extra=[("deep", "[" * 200 + "]" * 200)]))
    exact = build(extra=[("pad", '""')])
    add("exactly_1024_bytes", True, build(extra=[("pad", '"' + "x" * (1024 - len(exact)) + '"')]))

    # ------------------------------------------------------------- rejected: framing / JSON
    add("empty_payload", False, b"")
    add("whitespace_only", False, b"   ")
    add("top_level_array", False, b"[" + build() + b"]")
    add("top_level_string", False, b'"LEFT_PUNCH"')
    add("top_level_number", False, b"42")
    add("top_level_null", False, b"null")
    add("top_level_true", False, b"true")
    add("truncated_object", False, build()[:-1])
    add("trailing_comma", False, build()[:-1] + b",}")
    add("single_quoted", False, build().replace(b'"', b"'"))
    add("unquoted_keys", False, build(raw_keys=False))
    add("trailing_garbage", False, build() + b" x")
    add("two_objects", False, build() + build())
    add("utf8_bom_prefix", False, b"\xef\xbb\xbf" + build())
    add("invalid_utf8_byte", False, build()[:-1] + b',"note":"a\xffb"}')
    add("overlong_utf8", False, build()[:-1] + b',"note":"\xc0\xaf"}')
    add("utf8_encoded_surrogate", False, build()[:-1] + b',"note":"\xed\xa0\x80"}')
    add("utf8_above_max_code_point", False, build()[:-1] + b',"note":"\xf4\x90\x80\x80"}')
    add("truncated_utf8_sequence", False, build()[:-1] + b',"note":"\xe2\x82"}')
    add("raw_tab_in_string", False, build()[:-1] + b',"note":"a\tb"}')
    add("raw_newline_in_string", False, build()[:-1] + b',"note":"a\nb"}')
    add("nul_after_object", False, build() + b"\x00")
    add("nul_in_string", False, build()[:-1] + b',"note":"a\x00b"}')
    add("control_char_between_tokens", False, build()[:-1] + b",\x01\"n\":1}")
    add("oversize_1025_bytes", False, build(extra=[("pad", '"' + "x" * (1025 - len(exact)) + '"')]))
    add("leading_zero", False, build(set_={"seq": "042"}))
    add("leading_plus", False, build(set_={"confidence": "+0.5"}))
    add("leading_dot", False, build(set_={"confidence": ".5"}))
    add("trailing_dot", False, build(set_={"confidence": "1."}))
    add("hex_number", False, build(set_={"seq": "0x1"}))
    add("lone_minus", False, build(set_={"seq": "-"}))
    add("exponent_without_digits", False, build(set_={"seq": "1e"}))
    add("invalid_escape", False, build(extra=[("note", '"\\x41"')]))
    add("short_unicode_escape", False, build(extra=[("note", '"\\u12"')]))
    add("unterminated_string", False, build()[:-1] + b',"note":"abc}')
    add("capitalised_true", False, build(extra=[("flag", "True")]))
    add("misspelt_null", False, build(extra=[("flag", "nul")]))
    add("comment", False, build()[:-1] + b",/* c */\"n\":1}")
    add("nan_literal", False, build(set_={"confidence": "NaN"}))
    add("infinity_literal", False, build(set_={"confidence": "Infinity"}))
    add("minus_infinity_literal", False, build(set_={"confidence": "-Infinity"}))

    # ------------------------------------------------------------- rejected: fields
    for name in REQUIRED:
        add(f"missing_{name}", False, build(drop=(name,)))
    for name in STATE_FIELDS:
        add(f"heartbeat_missing_{name}", False, build(HEARTBEAT, drop=(name,)))
    for label, raw in [("2", "2"), ("string", '"1"'), ("fraction", "1.5"), ("bool", "true")]:
        add(f"schema_version_{label}", False, build(set_={"schema_version": raw}))
    for label, raw in [("unknown", '"UPPERCUT"'), ("lowercase", '"left_punch"'), ("number", "1"), ("null", "null")]:
        add(f"event_{label}", False, build(set_={"event": raw}))
    for label, raw in [("negative", "-0.01"), ("above_one", "1.01"), ("string", '"0.5"'), ("bool", "true"),
                       ("null", "null"), ("overflow", "1e400"), ("huge_integer", "1" * 400)]:
        add(f"confidence_{label}", False, build(set_={"confidence": raw}))
    for label, raw in [("negative", "-1"), ("2_pow_53", "9007199254740992"), ("fraction", "1.5"),
                       ("string", '"1"'), ("overflow", "1e400"), ("huge_integer", "9" * 30)]:
        add(f"timestamp_{label}", False, build(set_={"timestamp_ms": raw}))
    for label, raw in [("negative", "-1"), ("2_pow_53", "9007199254740992"), ("fraction", "0.5"), ("bool", "true")]:
        add(f"seq_{label}", False, build(set_={"seq": raw}))
    for label, raw in [("7_chars", '"abcdefg"'), ("33_chars", '"' + "a" * 33 + '"'), ("space", '"abcd efgh"'),
                       ("dot", '"abcd.efgh"'), ("non_ascii", '"abcdéfgh"'), ("number", "12345678"),
                       ("empty", '""'), ("escaped_nul", '"abcdefg\\u0000"')]:
        add(f"session_id_{label}", False, build(set_={"session_id": raw}))
    for label, raw in [("unknown", '"camera"'), ("capitalised", '"Webcam"'), ("null", "null")]:
        add(f"source_{label}", False, build(set_={"source": raw}))
    for label, raw in [("negative", "-1"), ("above_max", "5001"), ("fraction", "1.5"), ("null", "null"),
                       ("string", '"38"')]:
        add(f"latency_{label}", False, build(extra=[("capture_latency_ms", raw)]))
    for field, label, raw in [("guard_active", "number", "1"), ("guard_active", "string", '"true"'),
                              ("guard_active", "null", "null"), ("tracking_ok", "number", "0"),
                              ("calibrated", "string", '"false"')]:
        add(f"heartbeat_{field}_{label}", False, build(HEARTBEAT, set_={field: raw}))
    return c


def render() -> str:
    vectors = []
    seen: set[str] = set()
    for name, valid, payload in cases():
        if name in seen:
            raise SystemExit(f"duplicate vector name {name}")
        seen.add(name)
        entry: dict[str, object] = {"name": name, "valid": valid, "payload_hex": payload.hex()}
        try:
            text = payload.decode("utf-8")
            if text.isprintable() and "﻿" not in text:
                entry["text"] = text
        except UnicodeDecodeError:
            pass
        vectors.append(entry)
    doc = {
        "protocol": "Nexora Tracking Event Protocol",
        "schema_version": 1,
        "about": (
            "Conformance vectors: raw datagrams (payload_hex) and the verdict the protocol requires. "
            "Generated by MotionTracking/scripts/make_protocol_vectors.py; do not edit by hand. "
            "Checked by the Python tests and the Unreal automation test Nexora.Tracking.Protocol.ConformanceVectors."
        ),
        "vectors": vectors,
    }
    return json.dumps(doc, indent=1, ensure_ascii=True) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="exit 1 if the vectors file is out of date")
    args = parser.parse_args()
    text = render()
    if args.check:
        current = OUT.read_text(encoding="utf-8") if OUT.exists() else ""
        if current != text:
            print(f"{OUT} is out of date; run scripts/make_protocol_vectors.py", file=sys.stderr)
            return 1
        print(f"{OUT.name} is up to date")
        return 0
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUT} ({len(json.loads(text)['vectors'])} vectors)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
