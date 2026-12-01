"""Cross-language conformance: the Python validator against the shared vectors.

The same vectors file is checked by the Unreal automation test
``Nexora.Tracking.Protocol.ConformanceVectors``, so both receivers agree on
every datagram in it.
"""

from __future__ import annotations

import importlib.util
import json
from pathlib import Path

import pytest

from nexora_tracking.listener import ReceiverModel, Verdict
from nexora_tracking.protocol import validate_datagram

ROOT = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location("make_protocol_vectors", ROOT / "scripts" / "make_protocol_vectors.py")
assert _spec is not None and _spec.loader is not None
gen = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gen)

VECTORS = json.loads(gen.OUT.read_text(encoding="utf-8"))["vectors"]


def test_vectors_file_is_up_to_date() -> None:
    assert gen.OUT.read_text(encoding="utf-8") == gen.render(), "run scripts/make_protocol_vectors.py"


def test_vector_set_covers_both_verdicts() -> None:
    assert len(VECTORS) >= 100
    assert sum(v["valid"] for v in VECTORS) >= 30
    assert sum(not v["valid"] for v in VECTORS) >= 60


@pytest.mark.parametrize("vector", VECTORS, ids=[v["name"] for v in VECTORS])
def test_python_validator_matches_vector(vector: dict) -> None:
    payload = bytes.fromhex(vector["payload_hex"])
    if "text" in vector:
        assert vector["text"].encode("utf-8") == payload
    result = validate_datagram(payload)
    assert result.ok is vector["valid"], result.errors


@pytest.mark.parametrize("vector", [v for v in VECTORS if v["valid"]], ids=lambda v: v["name"])
def test_receiver_model_accepts_valid_vectors(vector: dict) -> None:
    model = ReceiverModel()
    outcome = model.receive(bytes.fromhex(vector["payload_hex"]), now_ms=0)
    assert outcome.verdict is Verdict.ACCEPTED
