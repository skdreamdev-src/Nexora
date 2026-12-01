"""Builds the game's sound effects, ambience, interface sounds and music from the licensed
sources in AudioAssets/Sources (see Sources/SOURCES.md), into AudioAssets/Build/<Kind>/*.wav.

    VoiceService\\.venv\\Scripts\\python AudioAssets\\build_audio.py [--check-speech]

Everything is scripted and reproducible: decoding, trimming, layering, synthesis (whooshes,
body thumps, room tail), level matching and loop seams. Scripts\\import_audio.ps1 then imports
Build/ into Unreal. Output levels (so the mix starts balanced):
  effects: peak -3 dBFS     interface: peak -6 dBFS     ambience: speech-level RMS -30 dBFS
  music:   RMS -20 dBFS (the sound classes and the dialogue duck do the rest)
"""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "Sources"
OUT = ROOT / "Build"
RATE = 48000
KENNEY_IMPACT = SRC / "kenney_impact_sounds" / "extracted" / "Audio"
KENNEY_UI = SRC / "kenney_interface_sounds" / "extracted" / "Audio"


# --------------------------------------------------------------------------- io

def decode(path: Path, mono: bool = True, rate: int = RATE) -> np.ndarray:
    """Any format PyAV reads -> float32, shape (n,) mono or (2, n) stereo, at `rate`."""
    import av

    layout = "mono" if mono else "stereo"
    chunks = []
    with av.open(str(path)) as container:
        stream = container.streams.audio[0]
        resampler = av.AudioResampler(format="fltp", layout=layout, rate=rate)
        for frame in container.decode(stream):
            for f in resampler.resample(frame):
                chunks.append(f.to_ndarray())
        for f in resampler.resample(None):
            chunks.append(f.to_ndarray())
    a = np.concatenate(chunks, axis=1).astype(np.float32)
    return a[0] if mono else a


def write(path: Path, x: np.ndarray, rate: int = RATE) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.asarray(x, dtype=np.float32)
    channels = 1 if x.ndim == 1 else x.shape[0]
    inter = x if x.ndim == 1 else x.T.reshape(-1)
    pcm = (np.clip(inter, -1.0, 1.0) * 32767.0).astype("<i2")
    with wave.open(str(path), "wb") as f:
        f.setnchannels(channels)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(pcm.tobytes())


# --------------------------------------------------------------------------- dsp

def peak_db(x):
    return 20 * math.log10(max(float(np.max(np.abs(x))), 1e-9))


def rms_db(x):
    return 10 * math.log10(max(float(np.mean(np.square(x, dtype=np.float64))), 1e-12))


def to_peak(x, db):
    return x * (10 ** ((db - peak_db(x)) / 20))


def to_rms(x, db, ceiling=-1.0):
    g = 10 ** ((db - rms_db(x)) / 20)
    y = x * g
    if peak_db(y) > ceiling:  # soft safety: never clip
        y = to_peak(y, ceiling)
    return y


def trim(x, threshold_db=-50.0, keep_ms=5.0):
    mono = x if x.ndim == 1 else np.max(np.abs(x), axis=0)
    idx = np.nonzero(np.abs(mono) > 10 ** (threshold_db / 20))[0]
    if len(idx) == 0:
        return x
    a = max(0, idx[0] - int(RATE * keep_ms / 1000))
    b = min(len(mono), idx[-1] + int(RATE * 0.02))
    return x[..., a:b]


def fade(x, in_ms=2.0, out_ms=20.0):
    y = x.copy()
    n_in, n_out = int(RATE * in_ms / 1000), int(RATE * out_ms / 1000)
    if n_in:
        y[..., :n_in] *= np.linspace(0, 1, n_in, dtype=np.float32)
    if n_out:
        y[..., -n_out:] *= np.linspace(1, 0, n_out, dtype=np.float32)
    return y


def biquad(x, kind, freq, q=0.707, gain_db=0.0):
    """RBJ biquad (lowpass, highpass, bandpass, peak). Vectorised per sample via lfilter-like loop."""
    w = 2 * math.pi * freq / RATE
    alpha = math.sin(w) / (2 * q)
    cw = math.cos(w)
    A = 10 ** (gain_db / 40)
    if kind == "lowpass":
        b = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2]; a = [1 + alpha, -2 * cw, 1 - alpha]
    elif kind == "highpass":
        b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]; a = [1 + alpha, -2 * cw, 1 - alpha]
    elif kind == "bandpass":
        b = [alpha, 0, -alpha]; a = [1 + alpha, -2 * cw, 1 - alpha]
    elif kind == "peak":
        b = [1 + alpha * A, -2 * cw, 1 - alpha * A]; a = [1 + alpha / A, -2 * cw, 1 - alpha / A]
    else:
        raise ValueError(kind)
    b = np.array(b) / a[0]
    a = np.array(a) / a[0]
    return _lfilter(b, a, x)


def _lfilter(b, a, x):
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 2:
        return np.stack([_lfilter(b, a, ch) for ch in x]).astype(np.float32)
    y = np.zeros_like(x)
    x1 = x2 = y1 = y2 = 0.0
    b0, b1, b2 = b
    _, a1, a2 = a
    for i, xi in enumerate(x):
        yi = b0 * xi + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, xi, y1, yi
        y[i] = yi
    return y.astype(np.float32)


def convolve(x, ir):
    n = len(x) + len(ir) - 1
    size = 1 << (n - 1).bit_length()
    y = np.fft.irfft(np.fft.rfft(x, size) * np.fft.rfft(ir, size), size)[:n]
    return y.astype(np.float32)


def room_ir(seconds=0.45, seed=0):
    """A small, damped room: decaying noise, darker as it decays."""
    rng = np.random.default_rng(seed)
    n = int(RATE * seconds)
    t = np.arange(n) / RATE
    ir = rng.normal(0, 1, n) * np.exp(-6.9 * t / seconds)
    ir = biquad(ir, "lowpass", 3500)
    ir[: int(RATE * 0.004)] = 0  # pre-delay
    return (ir / np.sqrt(np.sum(ir ** 2))).astype(np.float32)


IR = None


def with_room(x, wet=0.12):
    global IR
    if IR is None:
        IR = room_ir()
    wet_part = convolve(x, IR)
    y = np.concatenate([x, np.zeros(len(wet_part) - len(x), np.float32)])
    return (y + wet * wet_part).astype(np.float32)


def thump(freq=70.0, ms=110.0, level_db=-8.0, seed=0):
    """Low body resonance of a punch landing (a decaying sine with a quick pitch drop)."""
    n = int(RATE * ms / 1000)
    t = np.arange(n) / RATE
    f = freq * (1.0 + 0.6 * np.exp(-t * 60))
    phase = 2 * math.pi * np.cumsum(f) / RATE
    x = np.sin(phase) * np.exp(-t * (1000 / ms) * 3)
    return (x * 10 ** (level_db / 20)).astype(np.float32)


def layer(*parts):
    n = max(len(p) for p in parts)
    out = np.zeros(n, np.float32)
    for p in parts:
        out[: len(p)] += p
    return out


def pitch(x, factor):
    """Resample to shift pitch and length together (like a slower/faster sample)."""
    n = int(len(x) / factor)
    return np.interp(np.linspace(0, len(x) - 1, n), np.arange(len(x)), x).astype(np.float32)


def whoosh(seed, ms=380.0):
    """Air moving past: band-passed noise with a swept centre and a fast-in, slow-out envelope."""
    rng = np.random.default_rng(100 + seed)
    n = int(RATE * ms / 1000)
    noise = rng.normal(0, 1, n).astype(np.float32)
    out = np.zeros(n, np.float32)
    block = 512
    lo, hi = 300 + 80 * seed, 1600 + 250 * seed
    for start in range(0, n, block):
        seg = noise[start : start + block]
        u = start / n
        centre = lo + (hi - lo) * math.sin(math.pi * min(1.0, u * 1.3)) ** 2
        spec = np.fft.rfft(seg, block)
        f = np.fft.rfftfreq(block, 1 / RATE)
        spec *= np.exp(-0.5 * ((f - centre) / (centre * 0.55)) ** 2)
        out[start : start + len(seg)] = np.fft.irfft(spec, block)[: len(seg)]
    t = np.linspace(0, 1, n)
    env = np.where(t < 0.35, (t / 0.35) ** 1.5, np.exp(-(t - 0.35) * 6))
    return fade((out * env).astype(np.float32), 2, 30)


def onsets(x, min_gap_s=0.25, rise_db=12.0):
    """Sample indices where the level jumps (bell strikes)."""
    hop = 256
    frames = len(x) // hop
    e = 10 * np.log10(np.maximum(np.array([np.mean(x[i * hop : (i + 1) * hop] ** 2) for i in range(frames)]), 1e-12))
    out, last = [], -10**9
    for i in range(4, frames):
        if e[i] - np.min(e[i - 4 : i]) > rise_db and e[i] > np.max(e) - 30 and (i - last) * hop > min_gap_s * RATE:
            out.append(i * hop)
            last = i
    return out


# --------------------------------------------------------------------------- builders

def kenney(name):
    return decode(KENNEY_IMPACT / f"{name}.ogg")


def build_effects(report):
    out = OUT / "Sfx"
    made = {}

    def save(name, x, peak=-3.0):
        x = fade(trim(x), 1, 25)
        write(out / f"{name}.wav", to_peak(x, peak))
        made[name] = round(len(x) / RATE, 3)

    for i in range(5):
        # The player's punch landing on him: leather slap + chest/head thump + a little room.
        base = kenney(f"impactPunch_medium_{i:03d}")
        save(f"SFX_PunchLand_{i + 1:02d}", with_room(layer(base, thump(78 + 6 * i, 100, -9, i)), 0.10))
        heavy = kenney(f"impactPunch_heavy_{i:03d}")
        save(f"SFX_PunchCounter_{i + 1:02d}", with_room(layer(heavy, thump(64 + 5 * i, 140, -6, i)), 0.12))
        # Punches into his gloves: duller, padded.
        soft = kenney(f"impactSoft_medium_{i:03d}")
        save(f"SFX_PunchBlocked_{i + 1:02d}", with_room(biquad(soft, "lowpass", 4200), 0.10), -5.0)
        # Getting hit: close, heavy, a low "inside the head" weight, slightly muffled top.
        hit = biquad(layer(heavy, thump(55 + 4 * i, 180, -4, i)), "lowpass", 6000)
        save(f"SFX_PlayerHit_{i + 1:02d}", with_room(hit, 0.06))
        # Blocking his punch: glove on glove, close.
        block = kenney(f"impactSoft_heavy_{i:03d}")
        save(f"SFX_PlayerBlock_{i + 1:02d}", layer(block, thump(90, 70, -14, i)))
        save(f"SFX_Whoosh_{i + 1:02d}", whoosh(i), -6.0)
        step = biquad(kenney(f"footstep_carpet_{i:03d}"), "lowpass", 2500)
        save(f"SFX_StepIn_{i + 1:02d}", with_room(step, 0.08), -8.0)
    for i in range(3):
        brk = layer(kenney(f"impactPunch_heavy_{(i + 2) % 5:03d}"), 0.8 * kenney(f"impactSoft_heavy_{i:03d}"), thump(60, 160, -5, i))
        save(f"SFX_GuardBreak_{i + 1:02d}", with_room(brk, 0.12))
    for i in range(2):
        stag = layer(pitch(kenney(f"impactPunch_heavy_{i + 3:03d}"), 0.85), thump(48, 260, -3, i))
        save(f"SFX_Stagger_{i + 1:02d}", with_room(stag, 0.15))
    report["effects"] = made


def build_bell(report):
    """A real ring bell (freesound #571096, CC0): find the cleanest single strike, then build
    the round-start (one ring) and round-end (three quick rings) signals from it."""
    src = SRC / "freesound" / "freesound_571096_TRP_boxing-bell-various-rings_preview-hq.mp3"
    x = decode(src)
    x = biquad(x, "highpass", 120)
    hits = onsets(x)
    best, best_score = None, -1e9
    for k, h in enumerate(hits):
        nxt = hits[k + 1] if k + 1 < len(hits) else len(x)
        if nxt - h < int(1.6 * RATE):
            continue  # need a clean ring-out
        seg = x[max(0, h - int(0.01 * RATE)) : h + int(1.6 * RATE)]
        pre = x[max(0, h - int(0.3 * RATE)) : max(0, h - int(0.02 * RATE))]
        # A single clean ring: after the strike the level only falls (another strike or a
        # "pulse" inside the window shows up as a rise of the 40 ms envelope).
        frame = int(0.04 * RATE)
        env = np.array([rms_db(seg[i : i + frame]) for i in range(0, len(seg) - frame, frame)])
        after = env[2:]
        rises = np.maximum(0.0, np.diff(np.maximum.accumulate(after[::-1])[::-1]))  # 0 if monotone
        rise = float(np.max(after[1:] - np.minimum.accumulate(after)[:-1])) if len(after) > 1 else 0.0
        if rise > 4.0:
            continue
        # loud strike, quiet before it, long natural decay
        score = peak_db(seg) - (rms_db(pre) if len(pre) else -90) * 0.5 + rms_db(seg[int(0.8 * RATE) :]) * 0.3 - rise
        if score > best_score:
            best, best_score = seg, score
    if best is None:
        raise RuntimeError("no clean bell strike found")
    ding = fade(best, 1, 300)
    write(OUT / "Sfx" / "SFX_BellStart.wav", to_peak(ding, -3.0))
    end = np.zeros(int(0.42 * 2 * RATE) + len(ding), np.float32)
    for k in range(3):
        o = int(0.42 * k * RATE)
        end[o : o + len(ding)] += ding * (1.0 - 0.08 * k)
    write(OUT / "Sfx" / "SFX_BellEnd.wav", to_peak(end, -3.0))
    report["bell"] = {"strikes_found": len(hits), "start_s": round(len(ding) / RATE, 2), "end_s": round(len(end) / RATE, 2)}


def build_ui(report):
    pick = {"UI_Move": "select_002", "UI_Select": "confirmation_001", "UI_Back": "back_001", "UI_Tick": "tick_001"}
    made = {}
    for name, src in pick.items():
        x = fade(trim(decode(KENNEY_UI / f"{src}.ogg")), 1, 10)
        write(OUT / "Ui" / f"{name}.wav", to_peak(x, -6.0))
        made[name] = src
    report["ui"] = made


def speech_segments(x, rate=RATE):
    """Seconds ranges where Whisper hears intelligible words (to keep voices out of the bed)."""
    try:
        from faster_whisper import WhisperModel
    except ImportError:
        return None
    m = WhisperModel("base", device="cpu", compute_type="int8")
    x16 = np.interp(np.linspace(0, len(x) - 1, int(len(x) * 16000 / rate)), np.arange(len(x)), x).astype(np.float32)
    segs, info = m.transcribe(x16, beam_size=1, vad_filter=True, condition_on_previous_text=False)
    out = []
    for s in segs:
        words = len(re.findall(r"[A-Za-zÀ-ſ']{2,}", s.text))
        if s.no_speech_prob < 0.5 and s.avg_logprob > -0.8 and words >= 2:
            out.append((round(s.start, 1), round(s.end, 1), s.text.strip()[:60]))
    return out


def build_ambience(report, check_speech: bool):
    """A 90 s seamless gym bed from two CC0 recordings: a fight-club training session
    (freesound #338289) with weights and equipment (#360629) underneath."""
    a = decode(SRC / "freesound" / "freesound_338289_gladkiy_fight-club-training_preview-hq.mp3", mono=False)
    b = decode(SRC / "freesound" / "freesound_360629_Pfannkuchn_gym-ambience_preview-hq.mp3", mono=False)
    excluded = {}
    if check_speech:
        for name, sig in (("fight_club", a), ("weights", b)):
            excluded[name] = speech_segments(sig.mean(axis=0))
    length = 90 * RATE
    xfade = 3 * RATE

    def take(sig, name):
        # Skip any span with intelligible speech; then the quietest-varying 93 s window.
        bad = excluded.get(name) or []
        mask = np.ones(sig.shape[1], bool)
        for s, e, _ in bad:
            mask[int(s * RATE) : int(e * RATE) + RATE] = False
        need = length + xfade
        best, best_var = 0, 1e18
        for start in range(0, max(1, sig.shape[1] - need), RATE * 2):
            if not mask[start : start + need].all():
                continue
            seg = sig[:, start : start + need].mean(axis=0)
            blocks = seg[: len(seg) // RATE * RATE].reshape(-1, RATE)
            v = float(np.var(10 * np.log10(np.mean(blocks ** 2, axis=1) + 1e-12)))
            if v < best_var:
                best, best_var = start, v
        return sig[:, best : best + need], best / RATE

    sa, start_a = take(a, "fight_club")
    sb, start_b = take(b, "weights")
    n = min(sa.shape[1], sb.shape[1])
    mix = to_rms(sa[:, :n], -30.0) + 0.5 * to_rms(sb[:, :n], -30.0)
    mix = biquad(mix, "highpass", 60)
    # Seamless loop: the last 3 s crossfade (equal power) into the first 3 s.
    body = mix[:, :length].copy()
    tail = mix[:, length : length + xfade]
    t = np.linspace(0, math.pi / 2, xfade, dtype=np.float32)
    body[:, :xfade] = body[:, :xfade] * np.sin(t) + tail * np.cos(t)
    write(OUT / "Ambience" / "AMB_Gym.wav", to_rms(body, -30.0, ceiling=-6.0))
    report["ambience"] = {"seconds": 90, "from_fight_club_s": start_a, "from_weights_s": start_b,
                          "speech_found": excluded if check_speech else "not checked"}


def build_music(report):
    """Kevin MacLeod (CC BY 4.0, credited): round music and training music, level matched."""
    tracks = {"MUS_Fight": "Exit the Premises.mp3", "MUS_Training": "Limit 70.mp3"}
    made = {}
    for name, f in tracks.items():
        x = decode(SRC / "incompetech" / f, mono=False, rate=44100)
        x = to_rms(x, -20.0, ceiling=-1.0)
        write(OUT / "Music" / f"{name}.wav", x, rate=44100)
        made[name] = {"source": f, "seconds": round(x.shape[1] / 44100, 1), "peak_db": round(peak_db(x), 2)}
    report["music"] = made


# --------------------------------------------------------------------------- the hub's games

BEAT_BPM = 112.0       # must match FBeatConfig (UnrealProject/Source/NexoraDrills/Public/Games/BeatPadsModel.h)
BEAT_COUNT_IN = 4
BEAT_BARS = 32


def tone(freq, seconds, rate=RATE, harmonics=((1, 1.0),), decay=6.0):
    t = np.arange(int(rate * seconds)) / rate
    x = sum(a * np.sin(2 * math.pi * freq * h * t) for h, a in harmonics)
    return (x * np.exp(-t * decay)).astype(np.float32)


def bandlimited(kind, freq, t, cutoff):
    """A saw or square wave with only the harmonics below `cutoff` (a filtered synth tone, vectorised)."""
    x = np.zeros_like(t)
    k = 1
    while k * freq < cutoff:
        if kind == "saw":
            x += ((-1) ** (k + 1)) * np.sin(2 * math.pi * k * freq * t) / k
        elif k % 2 == 1:
            x += np.sin(2 * math.pi * k * freq * t) / k
        k += 1
    return (x * (2 / math.pi if kind == "saw" else 4 / math.pi)).astype(np.float32)


def whistle(seconds=0.75, seed=0):
    """A referee's pea whistle: a ~2.9 kHz tone with the pea's fast warble, and breath noise."""
    rng = np.random.default_rng(300 + seed)
    t = np.arange(int(RATE * seconds)) / RATE
    warble = 1 + 0.035 * np.sin(2 * math.pi * 27 * t + rng.uniform(0, 6)) + 0.01 * np.sin(2 * math.pi * 61 * t)
    phase = 2 * math.pi * np.cumsum(2900 * warble) / RATE
    body = np.sin(phase) + 0.25 * np.sin(2 * phase) + 0.08 * np.sin(3 * phase)
    am = 0.75 + 0.25 * np.sin(2 * math.pi * 27 * t)
    breath = biquad(rng.normal(0, 1, len(t)).astype(np.float32), "bandpass", 3000, q=0.8) * 0.25
    env = np.minimum(1, t / 0.025) * np.minimum(1, (seconds - t) / 0.06)
    return fade(((body * am + breath) * env).astype(np.float32), 2, 20)


def build_games(report):
    """Sounds for the hub's games: ball kick, whistle, quiz chimes (all original or CC0-based)."""
    out = OUT / "Sfx"
    made = {}
    kick = with_room(layer(kenney("impactSoft_heavy_000"), thump(62, 150, -6, 2)), 0.08)
    write(out / "SFX_Kick.wav", to_peak(fade(trim(kick), 1, 30), -3.0))
    made["SFX_Kick"] = "Kenney impactSoft_heavy_000 + synthesized thump"
    write(out / "SFX_Whistle.wav", to_peak(with_room(whistle(), 0.15), -4.0))
    made["SFX_Whistle"] = "synthesized pea whistle"
    # Quiz: a bright rising two-note chime for right, a soft falling buzz for wrong.
    bell = ((1, 1.0), (2, 0.35), (3, 0.12), (4.2, 0.05))
    right = np.zeros(int(RATE * 0.9), np.float32)
    for i, f in enumerate((880.0, 1318.5)):
        n = tone(f, 0.75, harmonics=bell, decay=5.0)
        right[int(i * 0.14 * RATE): int(i * 0.14 * RATE) + len(n)] += n[: len(right) - int(i * 0.14 * RATE)]
    write(out / "SFX_QuizRight.wav", to_peak(with_room(right, 0.12), -6.0))
    wrong = np.zeros(int(RATE * 0.6), np.float32)
    for i, f in enumerate((233.1, 185.0)):
        t = np.arange(int(RATE * 0.26)) / RATE
        n = (bandlimited("square", f, t, 900) * 0.5 + np.sin(2 * math.pi * f * t) * 0.5) * np.exp(-t * 4)
        wrong[int(i * 0.24 * RATE): int(i * 0.24 * RATE) + len(n)] += n
    write(out / "SFX_QuizWrong.wav", to_peak(fade(wrong, 2, 40), -8.0))
    made["SFX_QuizRight"] = made["SFX_QuizWrong"] = "synthesized chime"
    report["games"] = made


def build_beat_track(report):
    """Beat Pads' track: an original, fully synthesized training beat at exactly BEAT_BPM.
    A four-beat count-in (sticks), then BEAT_BARS bars whose sections follow the chart: warm-up
    (kick and hats), groove (+ clap and bass), slips (+ arpeggio), combos (+ pad), finale (all)."""
    rate = 48000
    beat = 60.0 / BEAT_BPM
    total_beats = BEAT_COUNT_IN + BEAT_BARS * 4
    n = int((total_beats * beat + 2.5) * rate)
    L = np.zeros(n, np.float32)
    R = np.zeros(n, np.float32)
    rng = np.random.default_rng(112)

    def put(x, t, gain=1.0, pan=0.0):
        i = int(round(t * rate))
        if i >= n:
            return
        x = x[: n - i] * gain
        L[i: i + len(x)] += x * math.sqrt(0.5 * (1 - pan))
        R[i: i + len(x)] += x * math.sqrt(0.5 * (1 + pan))

    cache = {}

    def variant(name, make, count=4):
        key = (name, rng.integers(0, count) if count > 1 else 0)
        if key not in cache:
            cache[key] = make()
        return cache[key]

    def kick():
        return variant("kick", make_kick, 1)

    def clap():
        return variant("clap", make_clap)

    def hat(open_=False):
        return variant("hat_open" if open_ else "hat", lambda: make_hat(open_))

    def sticks():
        return variant("sticks", make_sticks, 1)

    def make_kick():
        t = np.arange(int(0.42 * rate)) / rate
        f = 45 + 85 * np.exp(-t * 28)
        body = np.sin(2 * math.pi * np.cumsum(f) / rate) * np.exp(-t * 7)
        click = rng.normal(0, 1, len(t)) * np.exp(-t * 400) * 0.3
        return (body + click).astype(np.float32)

    def make_clap():
        t = np.arange(int(0.25 * rate)) / rate
        noise = rng.normal(0, 1, len(t)).astype(np.float32)
        bursts = sum(np.exp(-np.maximum(t - d, 0) * 60) * (t >= d) for d in (0.0, 0.011, 0.022))
        x = biquad(noise, "bandpass", 1500, q=0.9) * (bursts * 0.5 + np.exp(-t * 18) * 0.5)
        return (x + 0.25 * np.sin(2 * math.pi * 190 * t) * np.exp(-t * 30)).astype(np.float32)

    def make_hat(open_):
        t = np.arange(int((0.28 if open_ else 0.06) * rate)) / rate
        x = biquad(rng.normal(0, 1, len(t)).astype(np.float32), "highpass", 7000, q=0.7)
        return (x * np.exp(-t * (12 if open_ else 70))).astype(np.float32)

    def make_sticks():
        t = np.arange(int(0.08 * rate)) / rate
        return (np.sin(2 * math.pi * 2200 * t) * np.exp(-t * 60) + biquad(rng.normal(0, 1, len(t)).astype(np.float32), "bandpass", 3500) * np.exp(-t * 90) * 0.5).astype(np.float32)

    def saw(freq, seconds, cutoff, decay=3.0):
        t = np.arange(int(seconds * rate)) / rate
        return (bandlimited("saw", freq, t, cutoff) * np.minimum(1, t / 0.005) * np.exp(-t * decay)).astype(np.float32)

    # A minor: Am - F - C - G, one chord per bar.
    roots = [110.0, 87.31, 130.81, 98.0]
    chords = [(220.0, 261.63, 329.63), (174.61, 220.0, 261.63), (261.63, 329.63, 392.0), (196.0, 246.94, 293.66)]
    for b in range(BEAT_COUNT_IN):
        put(sticks(), b * beat, 0.6 if b < 3 else 0.8)
    start = BEAT_COUNT_IN * beat
    for bar in range(BEAT_BARS):
        p = bar / BEAT_BARS
        section = 0 if p < 0.125 else 1 if p < 0.375 else 2 if p < 0.625 else 3 if p < 0.875 else 4
        t0 = start + bar * 4 * beat
        chord = bar % 4
        for step in range(8):  # eighth notes
            t = t0 + step * beat / 2
            if step % 2 == 0:
                put(kick(), t, 0.9 if step in (0, 4) else (0.6 if section >= 3 and step == 6 else 0.0))
            put(hat(open_=(step == 7 and section >= 1)), t, 0.18 if step % 2 else 0.12, pan=0.3)
            if section >= 1 and step in (2, 6):
                put(clap(), t, 0.42, pan=-0.1)
            if section >= 1:
                note = roots[chord] * (2 if step in (3, 7) and section >= 3 else 1)
                put(saw(note, beat / 2 * 0.95, 600 + 300 * section), t, 0.28)
        if section >= 2:  # sixteenth-note arpeggio over the chord
            for k in range(16):
                f = chords[chord][k % 3] * (2 if (k // 3) % 2 else 1)
                put(tone(f, 0.2, harmonics=((1, 1.0), (3, 0.2)), decay=14), t0 + k * beat / 4, 0.07, pan=0.4 if k % 2 else -0.4)
        if section >= 3:  # a soft pad
            pad = sum(saw(f, 4 * beat, 900, decay=0.4) * 0.3 for f in chords[chord])
            put(np.asarray(pad, np.float32) * np.minimum(1, np.arange(len(pad)) / (0.3 * rate)), t0, 0.12)
    put(kick(), start + BEAT_BARS * 4 * beat, 1.0)  # the last hit
    put(clap(), start + BEAT_BARS * 4 * beat, 0.5)
    stereo = np.stack([L, R])
    stereo = to_rms(stereo, -16.0, ceiling=-1.0)
    write(OUT / "Music" / "MUS_BeatPads.wav", stereo, rate=rate)
    report["beat_track"] = {"bpm": BEAT_BPM, "count_in_beats": BEAT_COUNT_IN, "bars": BEAT_BARS,
                            "seconds": round(stereo.shape[1] / rate, 2), "first_note_s": round(start, 4), "peak_db": round(peak_db(stereo), 2)}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--check-speech", action="store_true", help="exclude spans with intelligible speech from the ambience (Whisper)")
    p.add_argument("--only", choices=["effects", "bell", "ui", "ambience", "music", "games", "beat"], default=None)
    args = p.parse_args(argv)
    report = {}
    steps = {"effects": build_effects, "bell": build_bell, "ui": build_ui,
             "ambience": lambda r: build_ambience(r, args.check_speech), "music": build_music,
             "games": build_games, "beat": build_beat_track}
    for name, fn in steps.items():
        if args.only in (None, name):
            print(f"building {name} ...", flush=True)
            fn(report)
    path = OUT / "build_report.json"
    if args.only and path.exists():
        report = {**json.loads(path.read_text(encoding="utf-8")), **report}
    path.write_text(json.dumps(report, indent=1), encoding="utf-8")
    files = sorted(str(f.relative_to(OUT)) for f in OUT.rglob("*.wav"))
    print(f"NEXORA_AUDIO_BUILD result=PASS files={len(files)}")
    print(json.dumps(report, indent=1)[:3000])
    return 0


if __name__ == "__main__":
    sys.exit(main())
