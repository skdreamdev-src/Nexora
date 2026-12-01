"""Command line: ``python -m nexora_voice {serve,devices,say,transcribe,render-lines}``."""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import sys
import time
from collections.abc import Sequence
from pathlib import Path

from .config import ConfigError, load_config, resolve_path, with_overrides

log = logging.getLogger("nexora_voice")

# Delivery for recorded lines, from the line's trigger and moods.
_TRIGGER_STYLE = {
    "bark.hit_player": "taunt", "bark.stunned": "tired", "bark.counter_taken": "tired",
    "reply.taunt": "taunt", "reply.abuse": "calm", "bark.round_start": "confident",
    "bark.player_tired": "calm", "bark.break": "calm",
}
_MOOD_STYLE = (("provoked", "provoked"), ("frustrated", "provoked"), ("confident", "confident"),
               ("tired", "tired"), ("respectful", "respect"))


def line_style(trigger: str, moods: Sequence[str]) -> str:
    for mood, style in _MOOD_STYLE:
        if len(moods) == 1 and moods[0] == mood:
            return style
    return _TRIGGER_STYLE.get(trigger, "neutral")


def _common(p: argparse.ArgumentParser) -> None:
    p.add_argument("--config", type=Path, default=None, help="config file (default config/default.toml)")
    p.add_argument("--log-level", default="INFO", choices=["DEBUG", "INFO", "WARNING", "ERROR"])


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="python -m nexora_voice",
                                     description="Nexora voice service (Voice Link Protocol v1 over TCP loopback).")
    sub = parser.add_subparsers(dest="command", required=True)

    s = sub.add_parser("serve", help="run the service for the game")
    _common(s)
    s.add_argument("--port", type=int, default=None)
    s.add_argument("--stt", default=None, choices=["faster-whisper", "none"])
    s.add_argument("--tts", default=None, choices=["kokoro", "sapi", "none"])
    s.add_argument("--llm", default=None, choices=["anthropic", "ollama", "mock", "none"])
    s.add_argument("--model", default=None, help="dialogue model id for --llm anthropic/ollama")
    s.add_argument("--persona", default="Opponent01")
    s.add_argument("--duration", type=float, default=None, help="exit after N seconds (tests)")
    s.add_argument("--simulate-mic", default=None,
                   help="'phrase|phrase|...': instead of the microphone, speak these (synthesized) into the real VAD and STT")
    s.add_argument("--simulate-start", type=float, default=2.0, help="seconds before the first simulated phrase")

    sub.add_parser("devices", help="list microphones")

    say = sub.add_parser("say", help="synthesize a line to a WAV file")
    _common(say)
    say.add_argument("text")
    say.add_argument("--out", type=Path, required=True)
    say.add_argument("--style", default="neutral")
    say.add_argument("--voice", default=None)

    tr = sub.add_parser("transcribe", help="speech recognition on a WAV file")
    _common(tr)
    tr.add_argument("wav", type=Path)

    rl = sub.add_parser("render-lines", help="record a persona's whole line library (WAV + manifest)")
    _common(rl)
    rl.add_argument("--persona", default="Opponent01")
    rl.add_argument("--out", type=Path, required=True, help="output folder for <line id>.wav and voice_manifest.json")
    rl.add_argument("--check", action="store_true", help="also transcribe every line and report mismatches")
    rl.add_argument("--only", default="", help="comma-separated line ids: re-record just these, keep the rest of the manifest")
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    if args.command == "devices":
        from .audio_io import list_input_devices

        devices = list_input_devices()
        print("\n".join(devices) if devices else "no input devices found")
        return 0
    logging.basicConfig(level=args.log_level, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    try:
        cfg = load_config(args.config)
        if args.command == "serve":
            cfg = with_overrides(cfg, link={"port": args.port}, stt={"provider": args.stt},
                                 tts={"provider": args.tts}, llm={"provider": args.llm})
            if args.model:
                key = "ollama_model" if cfg.llm.provider == "ollama" else "model"
                cfg = with_overrides(cfg, llm={key: args.model})
    except ConfigError as e:
        print(f"config error: {e}", file=sys.stderr)
        return 2

    if args.command == "serve":
        from .service import VoiceService

        phrases = [p.strip() for p in args.simulate_mic.split("|") if p.strip()] if args.simulate_mic else None
        service = VoiceService(cfg, persona_id=args.persona, simulate=phrases, simulate_start_s=args.simulate_start)
        try:
            stats = asyncio.run(service.run(args.duration))
        except OSError as e:
            print(f"cannot listen on {cfg.link.host}:{cfg.link.port}: {e}", file=sys.stderr)
            return 3
        except KeyboardInterrupt:
            return 0
        print(f"NEXORA_VOICE summary connections={stats.connections} received={stats.received} invalid={stats.invalid} "
              f"utterances={stats.utterances} speech={stats.speech_sent} replies={stats.replies_sent} errors={stats.errors_sent}",
              flush=True)
        return 0

    if args.command == "say":
        from .audio_io import write_wav
        from .tts import make_tts

        import dataclasses
        tts_cfg = dataclasses.replace(cfg.tts, voice=args.voice) if args.voice else cfg.tts
        tts = make_tts(tts_cfg, "bm_george")
        res = tts.synthesize(args.text, args.style)
        write_wav(args.out, res.audio, res.rate)
        print(f"wrote {args.out} ({len(res.audio) / res.rate:.2f} s, {res.tts_ms} ms)")
        return 0

    if args.command == "transcribe":
        from .audio_io import read_wav
        from .stt import make_stt

        audio, rate = read_wav(args.wav)
        res = make_stt(cfg.stt).transcribe(audio, rate)
        print(json.dumps({"text": res.text, "confidence": res.confidence, "duration_ms": res.duration_ms, "stt_ms": res.stt_ms}))
        return 0

    if args.command == "render-lines":
        return render_lines(cfg, args.persona, args.out, args.check, args.only)
    return 1


def render_lines(cfg, persona_id: str, out: Path, check: bool, only: str = "") -> int:
    """Records every line of a persona with its voice: <id>.wav plus voice_manifest.json
    (duration and a 30 fps mouth envelope per line, used by the game for lip movement)."""
    import re

    from .audio_io import envelope, write_wav
    from .persona import load_persona
    from .stt import make_stt
    from .tts import make_tts

    persona = load_persona(resolve_path(cfg.persona_dir), persona_id)
    tts = make_tts(cfg.tts, persona.kokoro_voice, persona.gender)
    tts.load()
    if not tts.ready:
        print(f"TTS not ready: {tts.detail}", file=sys.stderr)
        return 2
    stt = make_stt(cfg.stt) if check else None
    out.mkdir(parents=True, exist_ok=True)
    manifest = {"persona": persona.id, "voice": f"{tts.name}:{getattr(tts, 'voice', '')}", "envelope_fps": 30, "lines": {}}
    wanted = {i.strip() for i in only.split(",") if i.strip()}
    manifest_path = out / "voice_manifest.json"
    if wanted and manifest_path.is_file():
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    valid_ids = {l.id for l in persona.lines}
    manifest["lines"] = {k: v for k, v in manifest["lines"].items() if k in valid_ids}
    mismatches = 0
    t0 = time.perf_counter()
    for line in persona.lines:
        if wanted and line.id not in wanted:
            continue
        style = line_style(line.trigger, line.mood)
        res = tts.synthesize(line.text, style)
        write_wav(out / f"{line.id}.wav", res.audio, res.rate)
        env = envelope(res.audio, res.rate, 30)
        manifest["lines"][line.id] = {
            "file": f"{line.id}.wav", "style": style, "sample_rate": res.rate,
            "duration_ms": int(len(res.audio) * 1000 / res.rate), "envelope": bytes(env).hex(),
        }
        if stt is not None:
            heard = stt.transcribe(res.audio, res.rate).text
            norm = lambda s: re.sub(r"[^a-z ]", "", s.lower().replace("-", " ")).split()
            missing = set(norm(line.text)) - set(norm(heard))
            if len(missing) > 1:
                mismatches += 1
                print(f"  check {line.id}: '{line.text}' heard as '{heard}'")
    (out / "voice_manifest.json").write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
    print(f"NEXORA_VOICE_RENDER lines={len(persona.lines)} seconds={time.perf_counter() - t0:.0f} "
          f"mismatches={mismatches if check else 'unchecked'} out={out}")
    return 0 if mismatches == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
