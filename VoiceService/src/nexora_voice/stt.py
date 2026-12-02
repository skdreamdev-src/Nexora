"""Speech to text providers.

``faster-whisper`` (MIT; Whisper weights MIT) runs locally on the CPU, so speech never
leaves the machine. Audio is passed as 16 kHz float32 arrays (no file decoding).
"""

from __future__ import annotations

import logging
import math
import re
import threading
import time
from dataclasses import dataclass

import numpy as np

from .audio_io import resample
from .config import SttConfig, resolve_path

log = logging.getLogger("nexora_voice.stt")

# Whisper invents these on silence or noise; on their own they are not speech.
_HALLUCINATIONS = {
    "thank you", "thanks for watching", "thank you for watching", "you", "bye", "so",
    "subtitles by the amara.org community", "please subscribe", "uh", "um", "hmm",
}


@dataclass(slots=True)
class SttResult:
    text: str
    confidence: float
    duration_ms: int
    stt_ms: int


class SttUnavailable(RuntimeError):
    pass


class NullStt:
    name = "none"
    ready = False
    detail = "speech recognition disabled"

    def load(self) -> None:
        pass

    def transcribe(self, audio: np.ndarray, rate: int) -> SttResult:
        raise SttUnavailable(self.detail)


class FasterWhisperStt:
    name = "faster-whisper"

    def __init__(self, cfg: SttConfig):
        self.cfg = cfg
        self._model = None
        self._lock = threading.Lock()
        self.ready = False
        self.detail = f"{cfg.model} {cfg.compute_type} (loading)"

    def load(self) -> None:
        """Loads the model (slow: seconds). Safe to call from a worker thread."""
        with self._lock:
            if self._model is not None:
                return
            try:
                from faster_whisper import WhisperModel

                t = time.perf_counter()
                # A size name ("base.en") downloads once to the Hugging Face cache; a folder path
                # (the portable build ships the model) is relative to VoiceService/.
                model = self.cfg.model
                if "/" in model or "\\" in model:
                    model = str(resolve_path(model))
                self._model = WhisperModel(model, device="cpu", compute_type=self.cfg.compute_type)
                self.ready = True
                self.detail = f"{self.cfg.model} {self.cfg.compute_type}"
                log.info("whisper model '%s' loaded in %.1f s", self.cfg.model, time.perf_counter() - t)
            except Exception as e:  # missing model files, no network for the first download, ...
                self.ready = False
                self.detail = f"cannot load whisper '{self.cfg.model}': {e}"
                log.error(self.detail)

    def transcribe(self, audio: np.ndarray, rate: int) -> SttResult:
        if self._model is None:
            self.load()
        if self._model is None:
            raise SttUnavailable(self.detail)
        x = resample(audio, rate, 16000)
        duration_ms = int(len(x) * 1000 / 16000)
        t = time.perf_counter()
        with self._lock:  # CTranslate2 models are not re-entrant per instance
            segments, _info = self._model.transcribe(
                x,
                language=self.cfg.language or None,
                beam_size=self.cfg.beam_size,
                initial_prompt=self.cfg.initial_prompt or None,
                condition_on_previous_text=False,
                vad_filter=False,
                without_timestamps=True,
            )
            segments = list(segments)
        stt_ms = int((time.perf_counter() - t) * 1000)
        kept = [s for s in segments if s.no_speech_prob <= self.cfg.max_no_speech_prob and s.text.strip()]
        text = " ".join(s.text.strip() for s in kept).strip()
        text = re.sub(r"\s+", " ", text)
        if not kept or _normal(text) in _HALLUCINATIONS:
            return SttResult("", 0.0, duration_ms, stt_ms)
        # Confidence: geometric-mean token probability, discounted by the chance it was not speech.
        words = sum(max(1, len(s.text.split())) for s in kept)
        logprob = sum(s.avg_logprob * max(1, len(s.text.split())) for s in kept) / words
        no_speech = max(s.no_speech_prob for s in kept)
        confidence = float(np.clip(math.exp(logprob) * (1.0 - 0.5 * no_speech), 0.0, 1.0))
        return SttResult(text[:300], round(confidence, 3), duration_ms, stt_ms)


def _normal(text: str) -> str:
    return re.sub(r"[^a-z' ]", "", text.lower()).strip()


def make_stt(cfg: SttConfig):
    return FasterWhisperStt(cfg) if cfg.provider == "faster-whisper" else NullStt()
