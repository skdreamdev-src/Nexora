import dataclasses
import json
import tomllib

import pytest

from nexora_voice import protocol as P
from nexora_voice.config import DEFAULT_CONFIG_PATH, Config, ConfigError, load_config, with_overrides


def line(**m):
    return json.dumps({"v": 1, **m}).encode()


def parse(**m):
    return P.validate_from_game(P.parse_line(line(**m)))


def test_default_toml_matches_dataclass_defaults():
    assert load_config() == Config()
    data = tomllib.loads(DEFAULT_CONFIG_PATH.read_text(encoding="utf-8"))
    for section in ("link", "mic", "vad", "stt", "tts", "llm"):
        assert set(data[section]) == {f.name for f in dataclasses.fields(getattr(Config(), section))}, section


def test_unknown_and_mistyped_keys_rejected(tmp_path):
    p = tmp_path / "c.toml"
    p.write_text("[link]\nprot = 1\n")
    with pytest.raises(ConfigError, match="unknown"):
        load_config(p)
    p.write_text("[link]\nport = \"x\"\n")
    with pytest.raises(ConfigError, match="expected int"):
        load_config(p)
    p.write_text("[link]\nhost = \"0.0.0.0\"\n")
    with pytest.raises(ConfigError, match="loopback"):
        load_config(p)


def test_overrides_ignore_none_and_validate():
    cfg = with_overrides(Config(), llm={"provider": "mock"}, stt={"provider": None})
    assert cfg.llm.provider == "mock" and cfg.stt.provider == "faster-whisper"
    with pytest.raises(ConfigError):
        with_overrides(Config(), llm={"provider": "gpt"})


def test_encode_is_one_line_with_version():
    data = P.encode({"type": "reply", "id": 1, "text": "Line\nbreak", "action": "", "provider": "x", "llm_ms": 1})
    assert data.endswith(b"\n") and data.count(b"\n") == 1
    assert json.loads(data)["v"] == 1


def test_encode_rejects_nan():
    with pytest.raises(ValueError):
        P.encode({"type": "status", "mic": "off", "level": float("nan"), "detail": ""})


@pytest.mark.parametrize("raw, error", [
    (b"not json", "invalid JSON"),
    (b"[1,2]", "object"),
    (json.dumps({"v": 2, "type": "ping"}).encode(), "version"),
    (json.dumps({"v": True, "type": "ping"}).encode(), "version"),
    (json.dumps({"v": 1}).encode(), "type"),
    (b'{"v":1,"type":"ping","x":NaN}', "non-finite"),
])
def test_parse_line_rejects(raw, error):
    with pytest.raises(P.ProtocolError, match=error):
        P.parse_line(raw)


def test_game_messages_validate():
    assert parse(type="hello", client="Nexora", persona="Opponent01")["persona"] == "Opponent01"
    cfg = parse(type="config", mic_enabled=True, push_to_talk=False, input_device="", tts_enabled=True, llm_enabled=False)
    assert cfg["mic_enabled"] is True and cfg["llm_enabled"] is False
    assert parse(type="say", id=3, text="Hands up.", style="taunt")["id"] == 3
    assert parse(type="say", id=3.0, text="Hands up.", style="")["id"] == 3  # integral float accepted
    gen = parse(type="generate", id=4, utterance="You're slow", intent="taunt",
                context={"phase": "fighting", "round": 2, "last_events": ["hit"], "paused": False},
                recent_lines=["Too slow."], max_words=18, actions=["press", "taunt"])
    assert gen["context"]["round"] == 2
    assert parse(type="future_thing") is None  # unknown types are ignored


@pytest.mark.parametrize("msg", [
    {"type": "hello", "client": "x", "persona": ""},
    {"type": "hello", "client": "x", "persona": "y" * 65},
    {"type": "config", "mic_enabled": 1, "push_to_talk": False, "input_device": "", "tts_enabled": True, "llm_enabled": True},
    {"type": "say", "id": 0, "text": "x", "style": ""},
    {"type": "say", "id": 1, "text": "", "style": ""},
    {"type": "say", "id": 1, "text": "x" * 301, "style": ""},
    {"type": "say", "id": True, "text": "x", "style": ""},
    {"type": "generate", "id": 1, "utterance": "x", "intent": "t", "context": {"a": {"nested": 1}}, "recent_lines": [], "max_words": 10, "actions": []},
    {"type": "generate", "id": 1, "utterance": "x", "intent": "t", "context": {}, "recent_lines": [], "max_words": 99, "actions": []},
    {"type": "generate", "id": 1, "utterance": "x", "intent": "t", "context": {}, "recent_lines": ["a"] * 9, "max_words": 10, "actions": []},
    {"type": "ptt", "down": "yes"},
])
def test_game_messages_rejected(msg):
    with pytest.raises(P.ProtocolError):
        parse(**msg)


def test_service_messages_validate_like_the_game():
    ok = {"v": 1, "type": "speech", "id": 1, "sample_rate": 24000, "format": "pcm_s16le", "audio": "AAAA", "tts_ms": 3}
    assert P.validate_from_service(ok)
    with pytest.raises(P.ProtocolError, match="sample rate"):
        P.validate_from_service({**ok, "sample_rate": 12345})
    too_long = "A" * int(16 * 24000 * 2 * 4 / 3)
    with pytest.raises(P.ProtocolError, match="longer"):
        P.validate_from_service({**ok, "audio": too_long})
    with pytest.raises(P.ProtocolError, match="mic state"):
        P.validate_from_service({"v": 1, "type": "status", "mic": "loud", "level": 0.5, "detail": ""})
    with pytest.raises(P.ProtocolError):
        P.validate_from_service({"v": 1, "type": "utterance", "id": 1, "text": "x", "confidence": 1.5, "duration_ms": 1, "stt_ms": 1})


def test_clip():
    assert P.clip("a  b\nc", 10) == "a b c"
    assert len(P.clip("x" * 500, 200)) == 200
