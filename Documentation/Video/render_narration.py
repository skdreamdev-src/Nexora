"""Speaks every line of guide_script.json with Kokoro (the voice service's local TTS).

    VoiceService\\.venv\\Scripts\\python Documentation\\Video\\render_narration.py [--check]

Writes Documentation/Video/Work/narration/<segment>_<n>.wav (24 kHz mono) and index.json with
each line's duration. Lines whose text, voice and speed are unchanged are not re-synthesized.
--check also transcribes every line with Whisper (base.en, as the game uses) and reports the
word error rate, so mispronounced lines are caught before the video is built.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import wave
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "VoiceService" / "src"))

from nexora_voice.config import load_config, resolve_path  # noqa: E402


# Spellings that Kokoro pronounces as intended (checked with Whisper); captions keep the real ones.
PRONOUNCE = [("Tobi", "Toby"), ("Play Nexora", "Play, Nexora")]


def spoken(line: dict) -> str:
    text = line.get("say") or line["text"]
    for a, b in PRONOUNCE:
        text = text.replace(a, b)
    return text


def write_wav(path: Path, audio: np.ndarray, rate: int) -> None:
    pcm = (np.clip(audio, -1.0, 1.0) * 32767).astype("<i2")
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(pcm.tobytes())


SAME = {"toby": "tobi", "q": "queue", "cue": "queue", "d": "dee", "pad": "pad", "metres": "meters"}


def words(text: str) -> list[str]:
    # Whisper does not know the game's name ("next aura", "next Sora", "next or a", ...) and writes numbers its own way.
    text = re.sub(r"\bnext[ -]?(sora|aura|order|or a)\b", "nexora", text, flags=re.I)
    text = re.sub(r"(\d) ?GB\b", r"\1 gigabytes", text)
    for digit, word in (("1", "one"), ("2", "two"), ("3", "three"), ("8", "eight"), ("10", "ten"), ("11", "eleven"), ("70", "seventy")):
        text = re.sub(rf"\b{digit}\b", word, text)
    text = re.sub("github", "git hub", text, flags=re.I).replace("centimeters", "centimetres")
    return [SAME.get(w, w) for w in re.findall(r"[a-z0-9']+", text.lower().replace("-", " "))]


def wer(ref: list[str], hyp: list[str]) -> float:
    d = list(range(len(hyp) + 1))
    for i, r in enumerate(ref, 1):
        prev, d[0] = d[0], i
        for j, h in enumerate(hyp, 1):
            prev, d[j] = d[j], min(d[j] + 1, d[j - 1] + 1, prev + (r != h))
    return d[len(hyp)] / max(1, len(ref))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="transcribe each line with Whisper and report errors")
    args = ap.parse_args()
    script = json.loads((HERE / "guide_script.json").read_text(encoding="utf-8"))
    voice, speed = script["voice"], float(script["speed"])
    out = HERE / "Work" / "narration"
    out.mkdir(parents=True, exist_ok=True)
    index_path = out / "index.json"
    old = json.loads(index_path.read_text(encoding="utf-8")) if index_path.exists() else {}

    cfg = load_config()
    from kokoro_onnx import Kokoro

    kokoro = None
    index, made = {}, 0
    for seg in script["segments"]:
        for n, line in enumerate(seg["lines"]):
            key = f"{seg['id']}_{n}"
            text = spoken(line)
            digest = hashlib.sha256(f"{voice}|{speed}|{text}".encode()).hexdigest()[:16]
            wav = out / f"{key}.wav"
            if key in old and old[key]["digest"] == digest and wav.exists():
                index[key] = old[key]
                continue
            if kokoro is None:
                kokoro = Kokoro(str(resolve_path(cfg.tts.kokoro_model)), str(resolve_path(cfg.tts.kokoro_voices)))
            audio, rate = kokoro.create(text, voice=voice, speed=speed, lang="en-gb" if voice.startswith("b") else "en-us")
            audio = np.asarray(audio, dtype=np.float32)
            # Trim leading/trailing near-silence, then normalise to -1 dBFS peak.
            loud = np.flatnonzero(np.abs(audio) > 0.01)
            if len(loud):
                audio = audio[max(0, loud[0] - int(0.03 * rate)): loud[-1] + int(0.08 * rate)]
            audio = audio / max(1e-6, float(np.max(np.abs(audio)))) * 0.89
            write_wav(wav, audio, rate)
            index[key] = {"digest": digest, "seconds": round(len(audio) / rate, 3), "rate": rate, "text": line["text"]}
            made += 1
            print(f"spoke {key}: {index[key]['seconds']:.2f} s")
    index_path.write_text(json.dumps(index, indent=1), encoding="utf-8")
    total = sum(v["seconds"] for v in index.values())
    print(f"NARRATION lines={len(index)} new={made} speech_seconds={total:.1f}")

    if args.check:
        from faster_whisper import WhisperModel

        model = WhisperModel("base.en", device="cpu", compute_type="int8")
        worst = []
        for seg in script["segments"]:
            for n, line in enumerate(seg["lines"]):
                key = f"{seg['id']}_{n}"
                with wave.open(str(out / f"{key}.wav"), "rb") as f:
                    rate = f.getframerate()
                    x = np.frombuffer(f.readframes(f.getnframes()), "<i2").astype(np.float32) / 32768.0
                if rate != 16000:  # Whisper wants 16 kHz
                    t = np.arange(0, len(x) / rate, 1 / 16000)
                    x = np.interp(t, np.arange(len(x)) / rate, x).astype(np.float32)
                segs, _ = model.transcribe(x, language="en", beam_size=5)
                heard = " ".join(s.text for s in segs).strip()
                e = wer(words(spoken(line)), words(heard))
                worst.append((e, key, heard))
                print(f"{key}: WER {e:.2f} | {heard}")
        bad = [w for w in worst if w[0] > 0.25]
        print(f"NARRATION_CHECK lines={len(worst)} mean_wer={np.mean([w[0] for w in worst]):.3f} over_25pct={len(bad)}")
        return 1 if bad else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
