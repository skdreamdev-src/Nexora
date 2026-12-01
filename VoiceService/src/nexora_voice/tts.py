"""Text to speech providers.

* ``kokoro``: Kokoro-82M (Apache-2.0 weights and voices) through kokoro-onnx (MIT), on the
  CPU. Natural, consistent voice; the same voice renders the pre-recorded line library, so
  live lines and recorded lines sound like the same person.
* ``sapi``: the Windows speech synthesizer (System.Speech). Always present on Windows,
  robotic; a fallback only.
* ``none``: no audio; the game shows subtitles.

All providers return mono float32 audio, trimmed, levelled to a common speech loudness
and peak-limited, so lines from different sources sit at the same level in the mix.
"""

from __future__ import annotations

import logging
import os
import subprocess
import tempfile
import threading
import time
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .audio_io import fade, normalize, read_wav, trim_silence
from .config import TtsConfig, resolve_path

log = logging.getLogger("nexora_voice.tts")

# Delivery per dialogue style: Kokoro has no emotion control, so tempo carries it.
STYLE_SPEED = {
    "neutral": 1.0, "calm": 0.96, "taunt": 1.04, "angry": 1.08, "provoked": 1.06,
    "confident": 1.02, "tired": 0.92, "respect": 0.97, "respectful": 0.97, "urgent": 1.1,
}


@dataclass(slots=True)
class TtsResult:
    audio: np.ndarray  # float32 mono
    rate: int
    tts_ms: int


class TtsUnavailable(RuntimeError):
    pass


def _finish(audio: np.ndarray, rate: int, cfg: TtsConfig) -> np.ndarray:
    x = trim_silence(np.asarray(audio, dtype=np.float32), rate)
    x = normalize(x, rate, cfg.target_rms_dbfs, cfg.peak_dbfs)
    x = fade(x, rate)
    tail = np.zeros(int(rate * 0.08), np.float32)  # breath of silence so playback never clips the end
    x = np.concatenate([x, tail])
    limit = int(cfg.max_seconds * rate)
    if len(x) > limit:
        x = fade(x[:limit], rate, 30.0)
    return x


class NullTts:
    name = "none"
    ready = False
    detail = "voice synthesis disabled"

    def load(self) -> None:
        pass

    def synthesize(self, text: str, style: str = "neutral") -> TtsResult:
        raise TtsUnavailable(self.detail)


class KokoroTts:
    name = "kokoro"

    def __init__(self, cfg: TtsConfig, voice: str):
        self.cfg = cfg
        self.voice = cfg.voice or voice or "bm_george"
        self._k = None
        self._lock = threading.Lock()
        self.ready = False
        self.detail = f"{self.voice} (loading)"

    def load(self) -> None:
        with self._lock:
            if self._k is not None:
                return
            model, voices = resolve_path(self.cfg.kokoro_model), resolve_path(self.cfg.kokoro_voices)
            if not model.is_file() or not voices.is_file():
                self.detail = "Kokoro model files missing: run VoiceService/scripts/setup_voice_models.ps1"
                log.error(self.detail)
                return
            try:
                from kokoro_onnx import Kokoro

                t = time.perf_counter()
                self._k = Kokoro(str(model), str(voices))
                if self.voice not in self._k.voices.files:
                    raise ValueError(f"voice '{self.voice}' not in {voices.name}")
                self.ready = True
                self.detail = self.voice
                log.info("kokoro loaded in %.1f s (voice %s)", time.perf_counter() - t, self.voice)
            except Exception as e:
                self._k = None
                self.ready = False
                self.detail = f"cannot load Kokoro: {e}"
                log.error(self.detail)

    def synthesize(self, text: str, style: str = "neutral") -> TtsResult:
        if self._k is None:
            self.load()
        if self._k is None:
            raise TtsUnavailable(self.detail)
        speed = float(np.clip(self.cfg.speed * STYLE_SPEED.get(style, 1.0), 0.5, 2.0))
        lang = "en-gb" if self.voice.startswith("b") else "en-us"
        t = time.perf_counter()
        with self._lock:
            audio, rate = self._k.create(text, voice=self.voice, speed=speed, lang=lang)
        ms = int((time.perf_counter() - t) * 1000)
        return TtsResult(_finish(audio, rate, self.cfg), rate, ms)


# The text reaches PowerShell through an environment variable, never through the command
# line, so nothing in it can be interpreted as script.
_SAPI_SCRIPT = r"""
Add-Type -AssemblyName System.Speech
$s = New-Object System.Speech.Synthesis.SpeechSynthesizer
try { $s.SelectVoiceByHints([System.Speech.Synthesis.VoiceGender]::$env:NEXORA_TTS_GENDER) } catch { }
$s.Rate = [int]$env:NEXORA_TTS_RATE
$s.SetOutputToWaveFile($env:NEXORA_TTS_OUT)
$s.Speak($env:NEXORA_TTS_TEXT)
$s.Dispose()
"""


class SapiTts:
    name = "sapi"

    def __init__(self, cfg: TtsConfig, gender: str = "male"):
        self.cfg = cfg
        self.gender = "Female" if gender.lower().startswith("f") else "Male"
        self.ready = os.name == "nt"
        self.detail = f"Windows System.Speech ({self.gender.lower()})" if self.ready else "Windows only"

    def load(self) -> None:
        pass

    def synthesize(self, text: str, style: str = "neutral") -> TtsResult:
        if not self.ready:
            raise TtsUnavailable(self.detail)
        rate = int(np.clip(round((STYLE_SPEED.get(style, 1.0) * self.cfg.speed - 1.0) * 10), -10, 10))
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "line.wav"
            env = dict(os.environ, NEXORA_TTS_TEXT=text, NEXORA_TTS_OUT=str(out),
                       NEXORA_TTS_RATE=str(rate), NEXORA_TTS_GENDER=self.gender)
            t = time.perf_counter()
            try:
                subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", _SAPI_SCRIPT],
                               env=env, capture_output=True, timeout=20, check=True)
                audio, sr = read_wav(out)
            except (OSError, subprocess.SubprocessError, ValueError) as e:
                raise TtsUnavailable(f"System.Speech failed: {e}") from e
            ms = int((time.perf_counter() - t) * 1000)
        return TtsResult(_finish(audio, sr, self.cfg), sr, ms)


def make_tts(cfg: TtsConfig, persona_voice: str = "", persona_gender: str = "male"):
    if cfg.provider == "kokoro":
        return KokoroTts(cfg, persona_voice)
    if cfg.provider == "sapi":
        return SapiTts(cfg, persona_gender)
    return NullTts()
