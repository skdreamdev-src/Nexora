from __future__ import annotations

import json
from pathlib import Path

import pytest

from nexora_tracking.config import DEFAULT_CONFIG_PATH, Config, ConfigError, config_from_dict, load_config


def test_default_toml_matches_builtin_defaults() -> None:
    assert DEFAULT_CONFIG_PATH.is_file()
    assert load_config() == Config()


def test_protocol_defaults() -> None:
    c = load_config()
    assert (c.transport.host, c.transport.port) == ("127.0.0.1", 47777)
    assert c.transport.heartbeat_interval_ms == 500
    assert c.events.min_confidence == 0.6
    assert c.punch.cooldown_ms == 250
    assert c.dodge.cooldown_ms == 600
    assert c.guard.hold_ms == 200
    assert c.dodge.threshold == pytest.approx(0.35)


def test_partial_json_config(tmp_path: Path) -> None:
    p = tmp_path / "c.json"
    p.write_text(json.dumps({"punch": {"cooldown_ms": 300}, "transport": {"port": 9000}}), encoding="utf-8")
    c = load_config(p)
    assert c.punch.cooldown_ms == 300 and c.transport.port == 9000
    assert c.guard == Config().guard


def test_partial_toml_config(tmp_path: Path) -> None:
    p = tmp_path / "c.toml"
    p.write_text("[events]\nmin_confidence = 0.7\n", encoding="utf-8")
    assert load_config(p).events.min_confidence == 0.7


@pytest.mark.parametrize(
    "raw",
    [
        {"punchh": {}},
        {"punch": {"cooldown": 100}},
        {"transport": {"port": "7777"}},
        {"transport": {"port": 70000}},
        {"events": {"min_confidence": 1.5}},
        {"punch": {"weight_velocity": 0.9}},
        {"dodge": {"rearm_threshold": 0.5}},
        {"guard": {"exit_scale": 0.9}},
        {"dodge": {"enabled": 1}},
        {"camera": {"backend": "v4l2"}},
        {"tracking": {"lost_visibility": 0.9}},
    ],
)
def test_invalid_config_rejected(raw: dict) -> None:
    with pytest.raises(ConfigError):
        config_from_dict(raw)


def test_unsupported_extension_and_missing_file(tmp_path: Path) -> None:
    p = tmp_path / "c.yaml"
    p.write_text("x: 1", encoding="utf-8")
    with pytest.raises(ConfigError):
        load_config(p)
    with pytest.raises(ConfigError):
        load_config(tmp_path / "missing.toml")


def test_transport_override() -> None:
    c = Config().with_transport("127.0.0.1", 9999)
    assert c.transport.port == 9999
    with pytest.raises(ConfigError):
        Config().with_transport(None, 0)
