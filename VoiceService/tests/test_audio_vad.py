import numpy as np
import pytest

from nexora_voice.audio_io import envelope, fade, from_pcm16, normalize, read_wav, resample, speech_rms_dbfs, to_pcm16, trim_silence, write_wav
from nexora_voice.config import VadConfig
from nexora_voice.vad import Segmenter

RATE = 16000
BLOCK = RATE // 50


def tone(seconds, amp=0.3, freq=220.0, rate=RATE):
    t = np.arange(int(seconds * rate)) / rate
    # A voiced-speech-like signal: harmonic tone with a syllable-rate envelope.
    env = 0.6 + 0.4 * np.sin(2 * np.pi * 4.0 * t)
    return (amp * env * np.sin(2 * np.pi * freq * t)).astype(np.float32)


def noise(seconds, level=0.003, seed=1):
    return np.random.default_rng(seed).normal(0, level, int(seconds * RATE)).astype(np.float32)


def run(seg, x):
    out = []
    for i in range(0, len(x) - BLOCK + 1, BLOCK):
        s, _ = seg.process(x[i : i + BLOCK])
        if s is not None:
            out.append(s)
    return out


def test_resample_preserves_tone_and_length():
    x = tone(1.0, freq=440.0, rate=24000)
    y = resample(x, 24000, 16000)
    assert len(y) == 16000
    spectrum = np.abs(np.fft.rfft(y))
    assert abs(np.argmax(spectrum) * 16000 / len(y) - 440.0) < 2.0
    assert abs(np.sqrt(np.mean(y[2000:-2000] ** 2)) - np.sqrt(np.mean(x[3000:-3000] ** 2))) < 0.01


def test_wav_roundtrip(tmp_path):
    x = tone(0.5)
    write_wav(tmp_path / "a.wav", x, RATE)
    y, rate = read_wav(tmp_path / "a.wav")
    assert rate == RATE and np.max(np.abs(x - y)) < 1e-3
    assert np.allclose(from_pcm16(to_pcm16(x).tobytes()), x, atol=1e-3)


def test_normalize_reaches_target_without_clipping():
    quiet = tone(1.0, amp=0.01)
    y = normalize(quiet, RATE, -20.0, -1.0)
    assert abs(speech_rms_dbfs(y, RATE) - (-20.0)) < 0.5
    spiky = quiet.copy()
    spiky[100] = 0.5  # one transient: the peak limit wins
    z = normalize(spiky, RATE, -20.0, -1.0)
    assert np.max(np.abs(z)) <= 10 ** (-1 / 20) + 1e-4


def test_trim_fade_envelope():
    x = np.concatenate([np.zeros(RATE), tone(0.5), np.zeros(RATE)])
    t = trim_silence(x, RATE)
    assert 0.5 <= len(t) / RATE < 0.65
    f = fade(t, RATE)
    assert abs(f[0]) < 1e-6 and abs(f[-1]) < 1e-6
    env = envelope(x, RATE, 30)
    assert len(env) == int(np.ceil(len(x) / (RATE // 30)))
    assert max(env[:25]) == 0 and max(env[35:45]) > 150


def test_vad_segments_speech_in_noise():
    seg = Segmenter(VadConfig(), RATE)
    x = np.concatenate([noise(2.0), tone(1.2) + noise(1.2, seed=2), noise(1.5, seed=3), tone(0.8) + noise(0.8, seed=4), noise(1.0, seed=5)])
    segments = run(seg, x)
    assert len(segments) == 2
    assert 1.2 <= len(segments[0].audio) / RATE <= 1.2 + 0.25 + 0.45 + 0.1  # speech + pre-roll + hangover


def test_vad_ignores_clicks_and_steady_noise():
    seg = Segmenter(VadConfig(), RATE)
    x = noise(3.0, level=0.02)  # loud fan: the floor adapts, nothing is speech
    click = np.zeros(RATE, np.float32)
    click[1000:1100] = 0.8
    assert run(seg, np.concatenate([x, click, noise(1.0)])) == []


def test_vad_cuts_long_speech():
    seg = Segmenter(VadConfig(max_utterance_ms=2000), RATE)
    segments = run(seg, np.concatenate([noise(1.0), tone(5.0), noise(1.0)]))
    assert len(segments) >= 2 and segments[0].cut


def test_push_to_talk_only_records_while_held():
    seg = Segmenter(VadConfig(), RATE)
    seg.set_push_to_talk(True)
    assert run(seg, np.concatenate([noise(0.5), tone(1.0)])) == []  # talking without the key: nothing
    seg.set_ptt(True)
    assert run(seg, tone(1.0)) == []
    seg.set_ptt(False)
    out = run(seg, noise(0.5))
    assert len(out) == 1 and len(out[0].audio) / RATE >= 1.0
