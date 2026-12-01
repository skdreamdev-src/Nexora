"""The service over a real loopback TCP connection, with fake STT/TTS so it runs fast."""

import asyncio
import base64
import dataclasses
import json
import socket

import numpy as np
import pytest

from nexora_voice.config import Config, LinkConfig, LlmConfig, SttConfig, TtsConfig
from nexora_voice.protocol import parse_line, validate_from_service
from nexora_voice.service import VoiceService
from nexora_voice.stt import SttResult
from nexora_voice.tts import TtsResult


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class FakeTts:
    name, ready, detail = "fake", True, "fake"

    def load(self):
        pass

    def synthesize(self, text, style="neutral"):
        return TtsResult(np.sin(np.arange(2400) / 10).astype(np.float32) * 0.3, 24000, 5)


class FakeStt:
    name, ready, detail = "fake", True, "fake"

    def load(self):
        pass

    def transcribe(self, audio, rate):
        return SttResult("You're too slow", 0.9, int(len(audio) * 1000 / rate), 3)


def make_service(**llm):
    cfg = Config(link=LinkConfig(port=free_port()), stt=SttConfig(provider="none"), tts=TtsConfig(provider="none"),
                 llm=LlmConfig(**{"provider": "mock", "mock_delay_s": 0.05, **llm}))
    svc = VoiceService(cfg)
    svc.tts, svc.stt = FakeTts(), FakeStt()
    return svc


class Client:
    def __init__(self, port):
        self.port = port

    async def __aenter__(self):
        for _ in range(50):
            try:
                self.r, self.w = await asyncio.open_connection("127.0.0.1", self.port)
                self.pinger = asyncio.create_task(self._ping())  # the protocol: ping every 2 s when idle
                return self
            except OSError:
                await asyncio.sleep(0.05)
        raise RuntimeError("service did not start")

    async def __aexit__(self, *a):
        self.pinger.cancel()
        self.w.close()

    async def _ping(self):
        while True:
            await asyncio.sleep(1.0)
            self.send(type="ping")

    def send(self, **m):
        self.w.write(json.dumps({"v": 1, **m}).encode() + b"\n")

    async def recv(self, type_, timeout=5.0):
        while True:
            m = parse_line(await asyncio.wait_for(self.r.readuntil(b"\n"), timeout))
            assert validate_from_service(m) is not None, m
            if m["type"] == type_:
                return m


async def scenario(svc, body):
    task = asyncio.create_task(svc.run(duration_s=20))
    try:
        async with Client(svc.cfg.link.port) as c:
            await body(c)
    finally:
        task.cancel()
        try:
            await task
        except asyncio.CancelledError:
            pass


def test_hello_say_generate_cancel():
    svc = make_service()

    async def body(c):
        hello = await c.recv("hello")
        assert hello["tts"]["ready"] and hello["llm"]["provider"] == "mock"
        c.send(type="hello", client="test", persona="Opponent01")
        c.send(type="config", mic_enabled=False, push_to_talk=False, input_device="", tts_enabled=True, llm_enabled=True)
        c.send(type="say", id=5, text="Hands up.", style="taunt")
        speech = await c.recv("speech")
        assert speech["id"] == 5 and speech["sample_rate"] == 24000
        assert len(base64.b64decode(speech["audio"])) == 2400 * 2
        c.send(type="generate", id=6, utterance="You're too slow!", intent="taunt", context={"phase": "fighting"},
               recent_lines=[], max_words=16, actions=["press"])
        reply = await c.recv("reply")
        assert reply["id"] == 6 and reply["provider"] == "mock" and reply["action"] == "press"
        # A cancelled request is never answered.
        c.send(type="generate", id=7, utterance="hello", intent="greeting", context={}, recent_lines=[], max_words=10, actions=[])
        c.send(type="cancel", id=7)
        c.send(type="say", id=8, text="Next.", style="")
        assert (await c.recv("speech"))["id"] == 8
        await asyncio.sleep(0.2)

    asyncio.run(scenario(svc, body))
    assert svc.stats.replies_sent == 1 and svc.stats.speech_sent == 2


def test_disabled_features_answer_with_errors_and_bad_input_is_counted():
    svc = make_service()

    async def body(c):
        await c.recv("hello")
        c.send(type="config", mic_enabled=False, push_to_talk=False, input_device="", tts_enabled=False, llm_enabled=False)
        c.send(type="say", id=1, text="x", style="")
        assert "disabled" in (await c.recv("speech_error"))["reason"]
        c.send(type="generate", id=2, utterance="hi", intent="greeting", context={}, recent_lines=[], max_words=10, actions=[])
        assert "disabled" in (await c.recv("reply_error"))["reason"]
        c.w.write(b'{"v":1,"type":"say","id":-1}\n')  # invalid: dropped, counted, connection stays
        c.w.write(b"garbage\n")
        c.send(type="ping")
        await asyncio.sleep(0.2)

    asyncio.run(scenario(svc, body))
    assert svc.stats.invalid == 2


def test_second_client_is_refused():
    svc = make_service()

    async def body(c):
        await c.recv("hello")
        async with Client(svc.cfg.link.port) as c2:
            assert (await c2.recv("error"))["reason"] == "busy"

    asyncio.run(scenario(svc, body))


def test_microphone_unavailable_is_reported(monkeypatch):
    svc = make_service()
    from nexora_voice import service as service_mod

    class NoMic:
        def __init__(self, *a):
            pass

        def start(self, device):
            return "cannot open microphone: no device"

    monkeypatch.setattr(service_mod, "MicrophoneSource", NoMic)

    async def body(c):
        await c.recv("hello")
        c.send(type="config", mic_enabled=True, push_to_talk=False, input_device="", tts_enabled=True, llm_enabled=True)
        status = await c.recv("status")
        while status["mic"] != "unavailable":
            status = await c.recv("status")
        assert "no device" in status["detail"]

    asyncio.run(scenario(svc, body))


def test_simulated_microphone_produces_utterances():
    """The simulated microphone feeds speech-like audio through the real VAD into STT."""
    svc = make_service()
    svc.simulate, svc.simulate_start_s = ["one", "two"], 0.0
    svc._loaded.set()

    class ToneVoice(FakeTts):
        def synthesize(self, text, style="neutral"):
            t = np.arange(int(0.8 * 24000)) / 24000
            return TtsResult((0.5 * np.sin(2 * np.pi * 200 * t)).astype(np.float32), 24000, 1)

    svc._player_voice = lambda: ToneVoice()

    async def body(c):
        await c.recv("hello")
        c.send(type="config", mic_enabled=True, push_to_talk=False, input_device="", tts_enabled=True, llm_enabled=True)
        u1 = await c.recv("utterance", timeout=15)
        u2 = await c.recv("utterance", timeout=15)
        assert (u1["id"], u2["id"]) == (1, 2) and u1["confidence"] == 0.9

    asyncio.run(scenario(svc, body))


def test_speech_streams_sentence_by_sentence():
    svc = make_service()

    async def body(c):
        await c.recv("hello")
        c.send(type="config", mic_enabled=False, push_to_talk=False, input_device="", tts_enabled=True, llm_enabled=True)
        c.send(type="say", id=9, text="Bold words. Let's see if your hands can keep up.", style="taunt")
        first = await c.recv("speech")
        second = await c.recv("speech")
        assert (first["id"], first["part"], first["final"]) == (9, 0, False)
        assert (second["id"], second["part"], second["final"]) == (9, 1, True)

    asyncio.run(scenario(svc, body))
    assert svc.stats.speech_sent == 1  # one line, two parts


def test_split_sentences():
    from nexora_voice.service import split_sentences
    assert split_sentences("Bold words. Let's see if your hands can keep up.") == ["Bold words.", "Let's see if your hands can keep up."]
    assert split_sentences("Hm. Fine. Go on then.") == ["Hm. Fine.", "Go on then."]
    assert split_sentences("Too slow?") == ["Too slow?"]
