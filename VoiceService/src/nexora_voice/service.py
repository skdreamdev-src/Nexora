"""The voice service: a loopback TCP server speaking Voice Link Protocol v1 to the game.

Threads: asyncio runs the link and the microphone pipeline; speech recognition, synthesis
and the dialogue model each run in their own single worker thread, so a slow model never
delays recognition and nothing blocks the link.
"""

from __future__ import annotations

import asyncio
import base64
import concurrent.futures
import logging
import re
import time
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from . import __version__
from .audio_io import MicrophoneSource, list_input_devices, resample, to_pcm16
from .config import Config, resolve_path
from .llm import LlmError, make_llm
from .persona import Persona, PersonaError, load_persona
from .protocol import ProtocolError, clip, encode, parse_line, validate_from_game
from .stt import SttUnavailable, make_stt
from .tts import TtsUnavailable, make_tts
from .vad import Segmenter

log = logging.getLogger("nexora_voice.service")


@dataclass
class Settings:
    mic_enabled: bool = False
    push_to_talk: bool = False
    input_device: str = ""
    tts_enabled: bool = True
    llm_enabled: bool = True


@dataclass
class Stats:
    connections: int = 0
    received: int = 0
    invalid: int = 0
    utterances: int = 0
    speech_sent: int = 0
    replies_sent: int = 0
    errors_sent: int = 0
    stt_ms: list[int] = field(default_factory=list)


class VoiceService:
    def __init__(self, cfg: Config, *, persona_id: str = "Opponent01", simulate: list[str] | None = None,
                 simulate_start_s: float = 2.0, simulate_voice: str = "am_michael"):
        self.cfg = cfg
        self.persona_dir = resolve_path(cfg.persona_dir)
        self.persona = self._load_persona(persona_id)
        self.stt = make_stt(cfg.stt)
        self.tts = make_tts(cfg.tts, self.persona.kokoro_voice if self.persona else "", self.persona.gender if self.persona else "male")
        self.llm = make_llm(cfg.llm)
        self.settings = Settings()
        self.stats = Stats()
        self.simulate = simulate or []
        self.simulate_start_s = simulate_start_s
        self.simulate_voice = simulate_voice
        self._stt_exec = concurrent.futures.ThreadPoolExecutor(1, thread_name_prefix="stt")
        self._tts_exec = concurrent.futures.ThreadPoolExecutor(1, thread_name_prefix="tts")
        self._llm_exec = concurrent.futures.ThreadPoolExecutor(1, thread_name_prefix="llm")
        self._writer: asyncio.StreamWriter | None = None
        self._send_lock = asyncio.Lock()
        self._loop: asyncio.AbstractEventLoop | None = None
        self._cancelled: set[int] = set()
        self._next_utterance = 1
        self._last_sent = 0.0
        self._last_received = 0.0
        self._mic: MicrophoneSource | None = None
        self._segmenter: Segmenter | None = None
        self._mic_state = "off"
        self._mic_detail = ""
        self._last_level_sent = 0.0
        self._processing = 0
        self._sim_task: asyncio.Task | None = None
        self._loaded = asyncio.Event()

    # ------------------------------------------------------------ lifecycle
    def _load_persona(self, persona_id: str) -> Persona | None:
        try:
            return load_persona(self.persona_dir, persona_id)
        except PersonaError as e:
            log.error("persona: %s", e)
            return None

    async def run(self, duration_s: float | None = None) -> Stats:
        self._loop = asyncio.get_running_loop()
        server = await asyncio.start_server(self._on_client, self.cfg.link.host, self.cfg.link.port,
                                            limit=self.cfg.link.max_line_bytes + 1, reuse_address=False)
        addr = server.sockets[0].getsockname()
        log.info("NEXORA_VOICE listening on %s:%d", addr[0], addr[1])
        print(f"NEXORA_VOICE ready port={addr[1]}", flush=True)
        loader = asyncio.create_task(self._load_models())
        try:
            async with server:
                if duration_s is None:
                    await server.serve_forever()
                else:
                    await asyncio.sleep(duration_s)
        finally:
            loader.cancel()
            self._stop_mic()
            for ex in (self._stt_exec, self._tts_exec, self._llm_exec):
                ex.shutdown(wait=False, cancel_futures=True)
        return self.stats

    async def _load_models(self) -> None:
        loop = asyncio.get_running_loop()
        await asyncio.gather(
            loop.run_in_executor(self._stt_exec, self.stt.load),
            loop.run_in_executor(self._tts_exec, self.tts.load),
        )
        self._loaded.set()
        log.info("providers: stt=%s(%s) tts=%s(%s) llm=%s(%s)", self.stt.name, self.stt.ready,
                 self.tts.name, self.tts.ready, self.llm.name, self.llm.ready)
        if self._writer is not None:
            await self._send_hello()  # readiness changed

    # ------------------------------------------------------------ connection
    async def _on_client(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        if self._writer is not None:
            writer.write(encode({"type": "error", "reason": "busy"}))
            await writer.drain()
            writer.close()
            return
        self._writer = writer
        self.stats.connections += 1
        self._last_received = time.monotonic()
        log.info("game connected")
        await self._send_hello()
        pinger = asyncio.create_task(self._ping_loop())
        try:
            while True:
                try:
                    line = await reader.readuntil(b"\n")
                except asyncio.LimitOverrunError:
                    await self._send({"type": "error", "reason": "line too long"})
                    break
                except (asyncio.IncompleteReadError, ConnectionError):
                    break
                self._last_received = time.monotonic()
                await self._dispatch(line)
        finally:
            pinger.cancel()
            self._writer = None
            self._stop_mic()
            if self._sim_task:
                self._sim_task.cancel()
                self._sim_task = None
            self._cancelled.clear()
            try:
                writer.close()
            except Exception:
                pass
            log.info("game disconnected")

    async def _ping_loop(self) -> None:
        link = self.cfg.link
        while self._writer is not None:
            await asyncio.sleep(link.ping_interval_s / 2)
            now = time.monotonic()
            if now - self._last_received > link.peer_timeout_s:
                log.warning("game silent for %.0f s: closing", now - self._last_received)
                if self._writer:
                    self._writer.close()
                return
            if now - self._last_sent >= link.ping_interval_s:
                await self._send({"type": "ping"})

    async def _send(self, message: dict) -> None:
        writer = self._writer
        if writer is None:
            return
        try:
            data = encode(message)
        except (ProtocolError, ValueError) as e:
            log.error("cannot encode %s: %s", message.get("type"), e)
            return
        async with self._send_lock:
            try:
                writer.write(data)
                await writer.drain()
                self._last_sent = time.monotonic()
            except ConnectionError:
                pass

    async def _send_hello(self) -> None:
        def p(provider) -> dict:
            return {"provider": provider.name, "ready": bool(provider.ready), "detail": clip(provider.detail, 200)}
        await self._send({"type": "hello", "service": f"nexora-voice {__version__}", "stt": p(self.stt),
                          "tts": p(self.tts), "llm": p(self.llm), "devices": [clip(d, 128) for d in list_input_devices()[:32]]})

    # ------------------------------------------------------------ messages from the game
    async def _dispatch(self, line: bytes) -> None:
        self.stats.received += 1
        try:
            m = validate_from_game(parse_line(line))
        except ProtocolError as e:
            self.stats.invalid += 1
            log.warning("invalid message: %s", e)
            return
        if m is None:
            return
        t = m["type"]
        if t == "hello":
            if not self.persona or m["persona"] != self.persona.id:
                persona = self._load_persona(m["persona"])
                if persona:
                    self.persona = persona
                else:
                    await self._send({"type": "error", "reason": clip(f"unknown persona {m['persona']}", 200)})
        elif t == "config":
            await self._apply_config(m)
        elif t == "ptt":
            if self._segmenter:
                self._segmenter.set_ptt(m["down"])
                await self._set_mic_state("listening" if m["down"] else "muted")
        elif t == "say":
            asyncio.create_task(self._say(m))
        elif t == "generate":
            asyncio.create_task(self._generate(m))
        elif t == "cancel":
            self._cancelled.add(m["id"])

    async def _apply_config(self, m: dict) -> None:
        old = self.settings
        self.settings = Settings(m["mic_enabled"], m["push_to_talk"], m["input_device"], m["tts_enabled"], m["llm_enabled"])
        if not self.settings.mic_enabled:
            self._stop_mic()
            await self._set_mic_state("off")
            return
        if self.simulate:
            await self._start_simulated_mic()
            return
        if self._mic is None or old.input_device != self.settings.input_device:
            self._stop_mic()
            self._mic = MicrophoneSource(self.cfg.mic.sample_rate, self.cfg.mic.block_ms, self._on_audio_thread_block)
            error = self._mic.start(self.settings.input_device)
            if error:
                self._mic = None
                log.warning(error)
                await self._set_mic_state("unavailable", error)
                return
            self._segmenter = Segmenter(self.cfg.vad, self._mic.device_rate, self.cfg.mic.block_ms)
        if self._segmenter:
            self._segmenter.set_push_to_talk(self.settings.push_to_talk)
        await self._set_mic_state("muted" if self.settings.push_to_talk else "listening")

    def _stop_mic(self) -> None:
        if self._mic is not None:
            self._mic.stop()
            self._mic = None
        self._segmenter = None

    # ------------------------------------------------------------ microphone pipeline
    def _on_audio_thread_block(self, block: np.ndarray) -> None:
        loop = self._loop
        if loop is not None and not loop.is_closed():
            loop.call_soon_threadsafe(self._on_block, block)

    def _on_block(self, block: np.ndarray) -> None:
        seg_er = self._segmenter
        if seg_er is None or not self.settings.mic_enabled:
            return
        segment, state = seg_er.process(block)
        now = time.monotonic()
        if state.speaking and self._mic_state != "hearing":
            asyncio.create_task(self._set_mic_state("hearing"))
        elif not state.speaking and self._mic_state == "hearing" and segment is None:
            asyncio.create_task(self._set_mic_state("listening"))
        elif state.speaking and now - self._last_level_sent > 0.1:
            self._last_level_sent = now
            asyncio.create_task(self._send({"type": "status", "mic": "hearing", "level": round(state.level, 3), "detail": ""}))
        if segment is not None:
            asyncio.create_task(self._recognize(segment.audio, segment.rate))

    async def _set_mic_state(self, state: str, detail: str = "") -> None:
        self._mic_state, self._mic_detail = state, detail
        level = self._segmenter.last_level if self._segmenter else 0.0
        await self._send({"type": "status", "mic": state, "level": round(level, 3), "detail": clip(detail, 200)})

    async def _recognize(self, audio: np.ndarray, rate: int) -> None:
        self._processing += 1
        await self._set_mic_state("processing")
        loop = asyncio.get_running_loop()
        try:
            result = await loop.run_in_executor(self._stt_exec, self.stt.transcribe, audio, rate)
        except SttUnavailable as e:
            await self._set_mic_state("unavailable", str(e))
            return
        except Exception as e:  # never let one bad clip stop the pipeline
            log.exception("speech recognition failed: %s", e)
            return
        finally:
            self._processing -= 1
        if self.settings.mic_enabled and self._processing == 0:
            await self._set_mic_state("muted" if self.settings.push_to_talk else "listening")
        self.stats.stt_ms.append(result.stt_ms)
        if not result.text:
            log.info("speech discarded (no words, %d ms audio)", result.duration_ms)
            return
        if not self.settings.mic_enabled:
            return  # microphone turned off while recognising: drop it
        uid = self._next_utterance
        self._next_utterance += 1
        self.stats.utterances += 1
        log.info("utterance %d: %d chars, confidence %.2f, %d ms audio, stt %d ms", uid, len(result.text),
                 result.confidence, result.duration_ms, result.stt_ms)
        log.debug("utterance %d text: %s", uid, result.text)
        await self._send({"type": "utterance", "id": uid, "text": result.text, "confidence": result.confidence,
                          "duration_ms": result.duration_ms, "stt_ms": result.stt_ms})

    # ------------------------------------------------------------ simulated microphone
    async def _start_simulated_mic(self) -> None:
        if self._sim_task and not self._sim_task.done():
            return
        self._segmenter = Segmenter(self.cfg.vad, 16000, self.cfg.mic.block_ms)
        self._segmenter.set_push_to_talk(False)
        await self._set_mic_state("listening")
        self._sim_task = asyncio.create_task(self._simulated_mic())

    async def _simulated_mic(self) -> None:
        """Plays synthesized phrases through the real VAD and STT at real-time pace, with
        background noise, as if the player said them into a microphone."""
        await self._loaded.wait()
        loop = asyncio.get_running_loop()
        voice_tts = self._player_voice()
        rng = np.random.default_rng(7)
        block = 16000 * self.cfg.mic.block_ms // 1000
        clips: list[np.ndarray] = []
        for phrase in self.simulate:
            res = await loop.run_in_executor(self._tts_exec, voice_tts.synthesize, phrase, "neutral")
            clips.append(resample(res.audio, res.rate, 16000) * 0.5)
        await asyncio.sleep(self.simulate_start_s)

        async def feed(x: np.ndarray) -> None:
            for i in range(0, len(x) - block + 1, block):
                if self._segmenter is None:
                    return
                noise = rng.normal(0.0, 0.002, block).astype(np.float32)
                self._on_block(x[i : i + block] + noise)
                await asyncio.sleep(block / 16000)

        silence = np.zeros(int(16000 * 2.5), np.float32)
        await feed(silence)
        for c in clips:
            await feed(c)
            await feed(silence)
            while self._processing:  # let recognition finish before the next phrase
                await asyncio.sleep(0.05)
        log.info("simulated microphone: %d phrases played", len(clips))

    def _player_voice(self):
        from .tts import KokoroTts, SapiTts

        if isinstance(self.tts, KokoroTts) and self.tts.ready:
            v = KokoroTts(self.cfg.tts, self.simulate_voice)
            v._k, v.ready, v.voice = self.tts._k, True, self.simulate_voice  # share the loaded model
            return v
        return SapiTts(self.cfg.tts, "female")

    # ------------------------------------------------------------ requests
    async def _say(self, m: dict) -> None:
        """Synthesizes sentence by sentence and sends each part as soon as it is ready, so
        playback starts after the first sentence instead of after the whole line."""
        rid = m["id"]
        if not self.settings.tts_enabled:
            await self._error("speech_error", rid, "voice disabled in settings")
            return
        loop = asyncio.get_running_loop()
        parts = split_sentences(m["text"])
        for index, part in enumerate(parts):
            if rid in self._cancelled:
                self._cancelled.discard(rid)
                return
            try:
                res = await loop.run_in_executor(self._tts_exec, self.tts.synthesize, part, m["style"])
            except TtsUnavailable as e:
                await self._error("speech_error", rid, str(e))
                return
            except Exception as e:
                log.exception("synthesis failed")
                await self._error("speech_error", rid, f"synthesis failed: {e}")
                return
            if rid in self._cancelled:
                self._cancelled.discard(rid)
                return
            audio, rate = res.audio, res.rate
            if rate not in (16000, 22050, 24000, 44100, 48000):
                audio, rate = resample(audio, rate, 24000), 24000
            pcm = to_pcm16(audio).tobytes()
            final = index == len(parts) - 1
            if final:
                self.stats.speech_sent += 1
            await self._send({"type": "speech", "id": rid, "sample_rate": rate, "format": "pcm_s16le",
                              "audio": base64.b64encode(pcm).decode("ascii"), "tts_ms": res.tts_ms,
                              "part": index, "final": final})

    async def _generate(self, m: dict) -> None:
        rid = m["id"]
        if not self.settings.llm_enabled:
            await self._error("reply_error", rid, "dialogue model disabled in settings")
            return
        if not self.llm.ready or self.persona is None:
            await self._error("reply_error", rid, self.llm.detail if self.persona else "no persona loaded")
            return
        loop = asyncio.get_running_loop()
        try:
            reply = await loop.run_in_executor(self._llm_exec, self.llm.generate, m, self.persona)
        except LlmError as e:
            await self._error("reply_error", rid, str(e))
            return
        except Exception as e:
            log.exception("dialogue model failed")
            await self._error("reply_error", rid, f"model failed: {e}")
            return
        if rid in self._cancelled:
            self._cancelled.discard(rid)
            return
        self.stats.replies_sent += 1
        await self._send({"type": "reply", "id": rid, "text": reply.text, "action": reply.action,
                          "provider": self.llm.name, "llm_ms": reply.llm_ms})

    async def _error(self, kind: str, rid: int, reason: str) -> None:
        self.stats.errors_sent += 1
        self._cancelled.discard(rid)
        await self._send({"type": kind, "id": rid, "reason": clip(reason, 200)})


def split_sentences(text: str) -> list[str]:
    """Sentences to synthesize separately; a one-word sentence joins the next ("Hm. Fine." stays one)."""
    pieces = [p.strip() for p in re.split(r"(?<=[.!?\u2026])\s+", text.strip()) if p.strip()]
    out: list[str] = []
    for piece in pieces:
        if out and len(out[-1].split()) < 2:
            out[-1] = f"{out[-1]} {piece}"
        else:
            out.append(piece)
    return out or [text]


def persona_dir_of(cfg: Config) -> Path:
    return resolve_path(cfg.persona_dir)
