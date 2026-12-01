"""Audio helpers: WAV files, resampling, loudness, and the microphone source."""

from __future__ import annotations

import logging
import threading
import wave
from collections.abc import Callable
from pathlib import Path

import numpy as np

log = logging.getLogger("nexora_voice.audio")


def resample(x: np.ndarray, sr_in: int, sr_out: int) -> np.ndarray:
    """Band-limited resampling of a short clip (FFT method). Returns float32."""
    x = np.asarray(x, dtype=np.float32)
    if sr_in == sr_out or len(x) == 0:
        return x.copy()
    n_out = max(1, int(round(len(x) * sr_out / sr_in)))
    # Pad to soften the circular-convolution edge effect of the FFT method.
    pad = min(len(x), 256)
    xp = np.concatenate([np.zeros(pad, np.float32), x, np.zeros(pad, np.float32)])
    n_pad_out = int(round(len(xp) * sr_out / sr_in))
    spec = np.fft.rfft(xp)
    keep = n_pad_out // 2 + 1
    if keep <= len(spec):
        spec = spec[:keep]
    else:
        spec = np.concatenate([spec, np.zeros(keep - len(spec), dtype=spec.dtype)])
    y = np.fft.irfft(spec, n_pad_out) * (n_pad_out / len(xp))
    start = int(round(pad * sr_out / sr_in))
    return y[start : start + n_out].astype(np.float32)


def to_pcm16(x: np.ndarray) -> np.ndarray:
    return (np.clip(np.asarray(x, dtype=np.float32), -1.0, 1.0) * 32767.0).astype("<i2")


def from_pcm16(data: bytes | np.ndarray) -> np.ndarray:
    a = np.frombuffer(data, dtype="<i2") if isinstance(data, (bytes, bytearray)) else np.asarray(data, dtype="<i2")
    return a.astype(np.float32) / 32768.0


def read_wav(path: Path) -> tuple[np.ndarray, int]:
    """Mono float32 samples and the sample rate (16-bit PCM WAV; stereo is mixed down)."""
    with wave.open(str(path), "rb") as f:
        if f.getsampwidth() != 2:
            raise ValueError(f"{path}: only 16-bit PCM WAV is supported")
        rate, channels = f.getframerate(), f.getnchannels()
        data = np.frombuffer(f.readframes(f.getnframes()), dtype="<i2").astype(np.float32) / 32768.0
    if channels > 1:
        data = data.reshape(-1, channels).mean(axis=1)
    return data, rate


def write_wav(path: Path, x: np.ndarray, rate: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(to_pcm16(x).tobytes())


def rms_dbfs(x: np.ndarray) -> float:
    if len(x) == 0:
        return -120.0
    r = float(np.sqrt(np.mean(np.square(x, dtype=np.float64))))
    return 20.0 * np.log10(max(r, 1e-6))


def speech_rms_dbfs(x: np.ndarray, rate: int) -> float:
    """RMS over the louder half of 20 ms blocks: a speech level that ignores pauses."""
    n = max(1, rate // 50)
    blocks = len(x) // n
    if blocks == 0:
        return rms_dbfs(x)
    e = np.mean(np.square(x[: blocks * n].reshape(blocks, n), dtype=np.float64), axis=1)
    loud = np.sort(e)[blocks // 2 :]
    return 10.0 * np.log10(max(float(np.mean(loud)), 1e-12))


def normalize(x: np.ndarray, rate: int, target_rms_dbfs: float, peak_dbfs: float) -> np.ndarray:
    """Gain to the target speech level, limited so the peak stays below peak_dbfs."""
    x = np.asarray(x, dtype=np.float32)
    if len(x) == 0:
        return x
    gain_db = target_rms_dbfs - speech_rms_dbfs(x, rate)
    peak = float(np.max(np.abs(x))) or 1e-6
    max_gain_db = peak_dbfs - 20.0 * np.log10(peak)
    g = 10.0 ** (min(gain_db, max_gain_db) / 20.0)
    return (x * g).astype(np.float32)


def fade(x: np.ndarray, rate: int, ms: float = 6.0) -> np.ndarray:
    n = min(len(x) // 2, int(rate * ms / 1000.0))
    if n <= 1:
        return x
    y = x.copy()
    ramp = np.linspace(0.0, 1.0, n, dtype=np.float32)
    y[:n] *= ramp
    y[-n:] *= ramp[::-1]
    return y


def trim_silence(x: np.ndarray, rate: int, threshold_db: float = -45.0, keep_ms: float = 40.0) -> np.ndarray:
    """Removes leading/trailing near-silence, keeping a short margin."""
    n = max(1, rate // 100)
    blocks = len(x) // n
    if blocks == 0:
        return x
    e = 10.0 * np.log10(np.maximum(np.mean(np.square(x[: blocks * n].reshape(blocks, n)), axis=1), 1e-12))
    loud = np.nonzero(e > threshold_db)[0]
    if len(loud) == 0:
        return x[:0]
    margin = int(rate * keep_ms / 1000.0)
    start = max(0, loud[0] * n - margin)
    end = min(len(x), (loud[-1] + 1) * n + margin)
    return x[start:end]


def envelope(x: np.ndarray, rate: int, fps: int = 30) -> list[int]:
    """Mouth-movement envelope: 0..255 per 1/fps second (smoothed, speech-normalised RMS)."""
    n = max(1, rate // fps)
    blocks = int(np.ceil(len(x) / n))
    if blocks == 0:
        return []
    padded = np.zeros(blocks * n, dtype=np.float32)
    padded[: len(x)] = x
    r = np.sqrt(np.mean(np.square(padded.reshape(blocks, n)), axis=1))
    ref = float(np.percentile(r, 90)) or 1e-6
    v = np.clip(r / ref, 0.0, 1.0) ** 0.7
    # light smoothing so the jaw does not chatter
    k = np.array([0.25, 0.5, 0.25], dtype=np.float32)
    v = np.convolve(v, k, mode="same")
    return [int(round(float(a) * 255)) for a in np.clip(v, 0.0, 1.0)]


# ---------------------------------------------------------------- microphone

def list_input_devices() -> list[str]:
    try:
        import sounddevice as sd
    except Exception as e:  # PortAudio missing
        log.warning("sounddevice unavailable: %s", e)
        return []
    names: list[str] = []
    try:
        for d in sd.query_devices():
            if d.get("max_input_channels", 0) > 0 and d["name"] not in names:
                names.append(d["name"])
    except Exception as e:
        log.warning("cannot list audio devices: %s", e)
    return names


class MicrophoneSource:
    """Captures mono float32 blocks at ``rate`` and hands them to ``on_block`` (audio thread).

    Opening fails cleanly (``start`` returns an error string) when there is no device, the
    device is in use, or permission is denied; the caller reports it as ``unavailable``.
    """

    def __init__(self, rate: int, block_ms: int, on_block: Callable[[np.ndarray], None]):
        self.rate = rate
        self.block = max(1, rate * block_ms // 1000)
        self.on_block = on_block
        self._stream = None
        self._lock = threading.Lock()
        self._device_rate = rate
        self._carry = np.zeros(0, np.float32)

    @property
    def running(self) -> bool:
        return self._stream is not None

    def start(self, device: str = "") -> str | None:
        with self._lock:
            if self._stream is not None:
                return None
            try:
                import sounddevice as sd
            except Exception as e:
                return f"audio library unavailable: {e}"
            dev = None
            if device:
                matches = [i for i, d in enumerate(sd.query_devices()) if d["name"] == device and d["max_input_channels"] > 0]
                if not matches:
                    return f"input device not found: {device}"
                dev = matches[0]
            # Prefer capturing at 16 kHz; fall back to the device's own rate and resample.
            for rate in (self.rate, None):
                try:
                    if rate is None:
                        info = sd.query_devices(dev, "input")
                        rate = int(info["default_samplerate"])
                    stream = sd.InputStream(samplerate=rate, channels=1, dtype="float32", device=dev,
                                            blocksize=max(1, rate * self.block // self.rate), callback=self._callback)
                    stream.start()
                    self._stream = stream
                    self._device_rate = rate
                    log.info("microphone open: %s at %d Hz", device or "default input", rate)
                    return None
                except Exception as e:
                    last = str(e)
            return f"cannot open microphone: {last}"

    def stop(self) -> None:
        with self._lock:
            stream, self._stream = self._stream, None
        if stream is not None:
            try:
                stream.stop()
                stream.close()
            except Exception as e:
                log.warning("closing microphone: %s", e)
            log.info("microphone closed")

    @property
    def device_rate(self) -> int:
        """Rate of the blocks handed to on_block (the device's rate; utterances are
        resampled to 16 kHz as a whole, which is cleaner than resampling each block)."""
        return self._device_rate

    def _callback(self, indata, frames, time_info, status) -> None:  # audio thread
        x = np.concatenate([self._carry, np.asarray(indata[:, 0], dtype=np.float32)])
        block = max(1, self._device_rate * self.block // self.rate)
        while len(x) >= block:
            self.on_block(x[:block].copy())
            x = x[block:]
        self._carry = x
