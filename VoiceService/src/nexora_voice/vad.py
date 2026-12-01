"""Utterance segmentation: an energy voice-activity detector with an adaptive noise floor,
plus push-to-talk. Works on fixed-length blocks (20 ms) at any sample rate.

Why energy-based: it is deterministic, needs no model, and copes with the steady fan and
room noise of a home setup because the floor follows slow changes. Whisper itself rejects
most non-speech that gets through (no_speech_prob).
"""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass

import numpy as np

from .config import VadConfig


@dataclass(slots=True)
class Segment:
    audio: np.ndarray  # float32 mono
    rate: int
    cut: bool = False  # True when max_utterance_ms ended it


@dataclass(slots=True)
class VadState:
    speaking: bool
    level: float      # 0..1 display level of the last block
    level_dbfs: float
    floor_dbfs: float


class Segmenter:
    def __init__(self, cfg: VadConfig, rate: int, block_ms: int = 20):
        self.cfg = cfg
        self.rate = rate
        self.block_ms = block_ms
        self.reset()

    def reset(self) -> None:
        self.floor = self.cfg.noise_floor_init_dbfs
        self.calibration: list[float] = []
        self.speaking = False
        self.loud_run = 0
        self.quiet_ms = 0
        self.current: list[np.ndarray] = []
        self.pre: deque[np.ndarray] = deque(maxlen=max(1, self.cfg.pre_roll_ms // self.block_ms))
        self.ptt_mode = False
        self.ptt_down = False
        self.ptt_tail_ms = 0
        self.last_level = 0.0
        self.last_db = -120.0

    # ------------------------------------------------------------ push-to-talk
    def set_push_to_talk(self, enabled: bool) -> None:
        if enabled != self.ptt_mode:
            self.reset()
            self.ptt_mode = enabled

    def set_ptt(self, down: bool) -> Segment | None:
        if not self.ptt_mode:
            return None
        if down and not self.ptt_down:
            self.ptt_down = True
            self.current = list(self.pre)
            self.speaking = True
        elif not down and self.ptt_down:
            self.ptt_down = False
            self.ptt_tail_ms = self.cfg.ptt_tail_ms
        return None

    # ------------------------------------------------------------ processing
    def process(self, block: np.ndarray) -> tuple[Segment | None, VadState]:
        db = 10.0 * np.log10(max(float(np.mean(np.square(block, dtype=np.float64))), 1e-12))
        self.last_db = db
        self.last_level = float(np.clip((db + 60.0) / 50.0, 0.0, 1.0))
        seg = self._ptt(block) if self.ptt_mode else self._vad(block, db)
        return seg, VadState(self.speaking, self.last_level, db, self.floor)

    def _ptt(self, block: np.ndarray) -> Segment | None:
        if self.ptt_down:
            self.current.append(block)
            if self._ms(self.current) >= self.cfg.max_utterance_ms:
                return self._finish(cut=True, keep_speaking=True)
            return None
        if self.speaking:
            self.current.append(block)
            self.ptt_tail_ms -= self.block_ms
            if self.ptt_tail_ms <= 0:
                return self._finish()
            return None
        self.pre.append(block)
        return None

    def _vad(self, block: np.ndarray, db: float) -> Segment | None:
        cfg = self.cfg
        dt = self.block_ms / 1000.0
        # The first 200 ms only measure the room: the floor starts at their median level.
        if len(self.calibration) < 10:
            self.calibration.append(db)
            self.pre.append(block)
            if len(self.calibration) == 10:
                self.floor = float(np.median(self.calibration))
            return None
        # Noise floor: falls quickly to quieter blocks, rises in steady noise, and barely
        # learns during speech (so a noise burst that started "speech" eventually ends it).
        if db < self.floor:
            self.floor = 0.7 * self.floor + 0.3 * db
        else:
            rate = cfg.noise_adapt_per_s if not self.speaking else cfg.noise_adapt_per_s / 3.0
            self.floor = min(db, self.floor + rate * dt)
        start_thr = max(self.floor + cfg.start_db, cfg.min_level_dbfs)
        stop_thr = max(self.floor + cfg.stop_db, cfg.min_level_dbfs - 3.0)

        if not self.speaking:
            self.pre.append(block)
            self.loud_run = self.loud_run + 1 if db >= start_thr else 0
            if self.loud_run >= cfg.start_blocks:
                self.speaking = True
                self.quiet_ms = 0
                self.current = list(self.pre)
                self.pre.clear()
            return None

        self.current.append(block)
        self.quiet_ms = 0 if db >= stop_thr else self.quiet_ms + self.block_ms
        if self._ms(self.current) >= cfg.max_utterance_ms:
            return self._finish(cut=True, keep_speaking=True)
        if self.quiet_ms >= cfg.hangover_ms:
            return self._finish()
        return None

    def _finish(self, cut: bool = False, keep_speaking: bool = False) -> Segment | None:
        audio = np.concatenate(self.current) if self.current else np.zeros(0, np.float32)
        self.current = []
        self.speaking = keep_speaking
        self.loud_run = 0
        self.quiet_ms = 0
        # Trailing hangover silence is not speech: measure without it.
        speech_ms = len(audio) * 1000 // self.rate - (0 if cut else min(self.cfg.hangover_ms, len(audio) * 1000 // self.rate))
        if speech_ms < self.cfg.min_speech_ms:
            return None
        return Segment(audio=audio, rate=self.rate, cut=cut)

    def _ms(self, blocks: list[np.ndarray]) -> int:
        return sum(len(b) for b in blocks) * 1000 // self.rate
