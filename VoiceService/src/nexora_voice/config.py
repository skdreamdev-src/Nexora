"""Typed configuration loaded from ``config/default.toml``.

The dataclass defaults are the documented defaults and match ``config/default.toml``
(a test enforces this). Unknown keys are rejected so a typo fails loudly.
Paths may contain ``%LOCALAPPDATA%``-style environment references and are resolved
relative to the VoiceService folder.
"""

from __future__ import annotations

import dataclasses
import os
import tomllib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, TypeVar

PACKAGE_ROOT = Path(__file__).resolve().parent
PROJECT_ROOT = PACKAGE_ROOT.parent.parent  # VoiceService/
REPO_ROOT = PROJECT_ROOT.parent
DEFAULT_CONFIG_PATH = PROJECT_ROOT / "config" / "default.toml"


class ConfigError(ValueError):
    pass


@dataclass(frozen=True, slots=True)
class LinkConfig:
    host: str = "127.0.0.1"
    port: int = 47781
    max_line_bytes: int = 4 * 1024 * 1024
    ping_interval_s: float = 2.0
    peer_timeout_s: float = 6.0


@dataclass(frozen=True, slots=True)
class MicConfig:
    sample_rate: int = 16000
    block_ms: int = 20
    device: str = ""


@dataclass(frozen=True, slots=True)
class VadConfig:
    start_db: float = 12.0          # speech starts this far above the noise floor
    stop_db: float = 7.0            # ... and continues while above floor + stop_db
    min_level_dbfs: float = -50.0   # never treat anything quieter than this as speech
    start_blocks: int = 3           # consecutive loud blocks needed to start (60 ms)
    hangover_ms: int = 450          # silence that ends an utterance
    pre_roll_ms: int = 250          # audio kept from before the start
    min_speech_ms: int = 250        # shorter bursts are discarded (clicks, coughs)
    max_utterance_ms: int = 8000    # longer speech is cut and sent
    noise_floor_init_dbfs: float = -60.0
    noise_adapt_per_s: float = 3.0  # dB per second the floor may rise in steady noise
    ptt_tail_ms: int = 200          # audio kept after push-to-talk is released


@dataclass(frozen=True, slots=True)
class SttConfig:
    provider: str = "faster-whisper"   # faster-whisper | none
    model: str = "base.en"
    compute_type: str = "int8"
    language: str = "en"
    beam_size: int = 1
    initial_prompt: str = "Boxing sparring with Tobi, The Metronome. Jab, cross, hook, uppercut. Pause, resume."
    max_no_speech_prob: float = 0.6     # segments more likely silence than this are dropped


@dataclass(frozen=True, slots=True)
class TtsConfig:
    provider: str = "kokoro"          # kokoro | sapi | none
    kokoro_model: str = "%LOCALAPPDATA%/NexoraTools/voice/kokoro/kokoro-v1.0.onnx"
    kokoro_voices: str = "%LOCALAPPDATA%/NexoraTools/voice/kokoro/voices-v1.0.bin"
    voice: str = ""                   # empty: the persona's voice
    speed: float = 1.0
    max_seconds: float = 15.0
    target_rms_dbfs: float = -20.0
    peak_dbfs: float = -1.0


@dataclass(frozen=True, slots=True)
class LlmConfig:
    provider: str = "none"            # anthropic | ollama | mock | none
    model: str = "claude-opus-5-5"    # anthropic model id (configurable)
    effort: str = "low"
    max_tokens: int = 1024
    timeout_s: float = 6.0
    fallbacks: str = "default"        # anthropic server-side refusal fallback; "" disables
    ollama_url: str = "http://127.0.0.1:11434"
    ollama_model: str = "llama3.2"
    mock_delay_s: float = 0.3


@dataclass(frozen=True, slots=True)
class Config:
    link: LinkConfig = field(default_factory=LinkConfig)
    mic: MicConfig = field(default_factory=MicConfig)
    vad: VadConfig = field(default_factory=VadConfig)
    stt: SttConfig = field(default_factory=SttConfig)
    tts: TtsConfig = field(default_factory=TtsConfig)
    llm: LlmConfig = field(default_factory=LlmConfig)
    persona_dir: str = "../UnrealProject/Data/Personas"


T = TypeVar("T")


def _build(cls: type[T], data: dict[str, Any], where: str) -> T:
    if not isinstance(data, dict):
        raise ConfigError(f"{where}: expected a table")
    fields = {f.name: f for f in dataclasses.fields(cls)}  # type: ignore[arg-type]
    unknown = set(data) - set(fields)
    if unknown:
        raise ConfigError(f"{where}: unknown key(s) {sorted(unknown)}")
    kwargs: dict[str, Any] = {}
    for name, value in data.items():
        f = fields[name]
        default = f.default if f.default is not dataclasses.MISSING else f.default_factory()  # type: ignore[misc]
        if dataclasses.is_dataclass(default):
            kwargs[name] = _build(type(default), value, f"{where}.{name}" if where else name)
            continue
        expected = type(default)
        if expected is float and isinstance(value, int) and not isinstance(value, bool):
            value = float(value)
        if type(value) is not expected:
            raise ConfigError(f"{where}.{name}: expected {expected.__name__}, got {type(value).__name__}")
        kwargs[name] = value
    return cls(**kwargs)


def load_config(path: Path | None = None) -> Config:
    path = path or DEFAULT_CONFIG_PATH
    try:
        data = tomllib.loads(path.read_text(encoding="utf-8"))
    except OSError as e:
        raise ConfigError(f"cannot read {path}: {e}") from e
    except tomllib.TOMLDecodeError as e:
        raise ConfigError(f"{path}: {e}") from e
    cfg = _build(Config, data, "")
    _check(cfg)
    return cfg


def _check(cfg: Config) -> None:
    if cfg.link.host not in ("127.0.0.1", "localhost", "::1"):
        raise ConfigError("link.host must be a loopback address (the link has no authentication)")
    if not 1 <= cfg.link.port <= 65535:
        raise ConfigError("link.port out of range")
    if cfg.stt.provider not in ("faster-whisper", "none"):
        raise ConfigError(f"stt.provider: unknown '{cfg.stt.provider}'")
    if cfg.tts.provider not in ("kokoro", "sapi", "none"):
        raise ConfigError(f"tts.provider: unknown '{cfg.tts.provider}'")
    if cfg.llm.provider not in ("anthropic", "ollama", "mock", "none"):
        raise ConfigError(f"llm.provider: unknown '{cfg.llm.provider}'")
    if not 0.5 <= cfg.tts.speed <= 2.0:
        raise ConfigError("tts.speed must be within 0.5..2.0")


def with_overrides(cfg: Config, **sections: dict[str, Any]) -> Config:
    """Returns a copy with some fields of some sections replaced (CLI flags)."""
    changes = {}
    for name, values in sections.items():
        values = {k: v for k, v in values.items() if v is not None}
        if values:
            changes[name] = dataclasses.replace(getattr(cfg, name), **values)
    out = dataclasses.replace(cfg, **changes)
    _check(out)
    return out


def resolve_path(value: str) -> Path:
    """Expands %VAR% / $VAR references; relative paths are relative to VoiceService/."""
    expanded = os.path.expandvars(value)
    p = Path(expanded)
    return p if p.is_absolute() else (PROJECT_ROOT / p).resolve()
