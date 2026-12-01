"""Checks a recording of the game's mixed audio output (Scripts/run_audio_smoke_test.ps1).

    VoiceService\\.venv\\Scripts\\python Scripts\\analyze_audio.py UnrealProject\\Saved\\Smoke\\NexoraAudioSmoke.wav

Checks (the recording covers a scripted fight: music, ambience, punches, blocks, the bell,
the opponent's lines):
  * not silent, and the bed (music + ambience) is continuous: no 1 s window below -55 dBFS
    (after 1.5 s of recorder warm-up, which is skipped)
  * no clipping: fewer than 0.001 % of samples at full scale, and the true peak below 0 dBFS
  * a sensible level: overall RMS between -38 and -12 dBFS
  * combat is audible over the bed: at least 8 transients standing 8 dB above their surroundings
Prints NEXORA_AUDIO_ANALYSIS result=PASS|FAIL with the measurements; exit code 0/1.
"""
from __future__ import annotations

import json
import sys
import wave

import numpy as np


def load(path):
    with wave.open(path, "rb") as f:
        rate, ch, width = f.getframerate(), f.getnchannels(), f.getsampwidth()
        raw = f.readframes(f.getnframes())
    if width == 2:
        x = np.frombuffer(raw, "<i2").astype(np.float32) / 32768.0
    elif width == 4:
        x = np.frombuffer(raw, "<f4").astype(np.float32)  # float WAV
    else:
        raise SystemExit(f"unsupported sample width {width}")
    return x.reshape(-1, ch), rate


def db(v):
    return 20 * np.log10(np.maximum(v, 1e-9))


def main(path):
    x, rate = load(path)
    # The recorder starts with the round; its first buffers can be empty: skip 1.5 s of warm-up.
    x = x[int(1.5 * rate):]
    mono = x.mean(axis=1)
    seconds = len(mono) / rate
    failures = []
    # Skip the very start (the recording begins as the round does) for bed continuity.
    win = rate
    rms_windows = np.array([np.sqrt(np.mean(mono[i : i + win] ** 2)) for i in range(0, len(mono) - win, win)])
    overall = float(db(np.sqrt(np.mean(mono ** 2))))
    peak = float(db(np.max(np.abs(x))))
    clipped = float(np.mean(np.abs(x) >= 0.999) * 100)
    quietest = float(db(rms_windows.min())) if len(rms_windows) else -120.0
    # Transients: 10 ms energy vs the median of the surrounding 1 s.
    hop = rate // 100
    e = np.array([np.sqrt(np.mean(mono[i : i + hop] ** 2)) for i in range(0, len(mono) - hop, hop)])
    edb = db(e)
    transients, last = 0, -100
    for i in range(50, len(edb) - 50):
        local = np.median(edb[i - 50 : i + 50])
        if edb[i] - local > 8.0 and edb[i] == edb[max(0, i - 3) : i + 4].max() and i - last > 15:
            transients += 1
            last = i
    if seconds < 5:
        failures.append(f"recording too short ({seconds:.1f} s)")
    if overall < -60:
        failures.append("silent")
    if quietest < -55:
        failures.append(f"the bed drops out (quietest second {quietest:.1f} dBFS)")
    if clipped > 0.001 or peak >= 0.0:
        failures.append(f"clipping (peak {peak:.2f} dBFS, {clipped:.4f} % at full scale)")
    if not -38 <= overall <= -12:
        failures.append(f"overall level {overall:.1f} dBFS outside -38..-12")
    if transients < 8:
        failures.append(f"only {transients} combat transients above the bed")
    result = {
        "seconds": round(seconds, 1), "rate": rate, "channels": x.shape[1], "overall_rms_dbfs": round(overall, 1),
        "peak_dbfs": round(peak, 2), "clipped_percent": round(clipped, 5), "quietest_second_dbfs": round(quietest, 1),
        "loudest_second_dbfs": round(float(db(rms_windows.max())), 1) if len(rms_windows) else None, "transients": transients,
    }
    print(f"NEXORA_AUDIO_ANALYSIS result={'PASS' if not failures else 'FAIL'} {json.dumps(result)}"
          + (f" failures={'; '.join(failures)}" if failures else ""))
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
