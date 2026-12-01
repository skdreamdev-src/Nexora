# Nexora Voice Service

The opponent hears and answers the player through this local service. It runs next to the
game and talks to it over the **Voice Link Protocol v1**
(`../Documentation/Technical/Voice_Link_Protocol.md`): newline-delimited JSON over TCP on
`127.0.0.1:47781`.

```
microphone -> voice-activity detection -> Whisper (local) -> "utterance" -> game
game -> "generate" (fight context) -> dialogue model (optional) -> "reply" -> game validates it
game -> "say" (line) -> Kokoro voice (local) -> "speech" (PCM) -> the opponent speaks
```

The game owns every decision: what an utterance means, whether a command is obeyed, which
line is said, whether a model reply is acceptable. **The game never waits for the service**:
without it the opponent still talks (recorded lines and subtitles) and the fight is unaffected.

## What runs where

| Part | Provider | Runs | Licence |
|---|---|---|---|
| Speech recognition | faster-whisper, model `small` (int8) | locally, CPU | MIT (code and converted weights) |
| Voice | Kokoro-82M via kokoro-onnx, voice `bm_george` | locally, CPU | Apache-2.0 (weights, voices), MIT (kokoro-onnx) |
| Voice fallback | Windows System.Speech | locally | part of Windows |
| Dialogue model | `none` (default: scripted replies), `anthropic` (Claude), `ollama` (local model), `mock` (tests) | Claude: Anthropic API; others local | see the provider |

Speech never leaves the computer unless the Anthropic provider is enabled, and then only the
recognised **text** of what the player said plus a short fight summary go to the API, not
audio. The microphone is off until the player enables it in the game, and the device is
closed again when it is disabled. Transcripts are logged only at DEBUG level.

## Setup (Windows, Python 3.12)

```powershell
powershell -ExecutionPolicy Bypass -File VoiceService\scripts\setup_voice_models.ps1
```

This creates `.venv` with the pinned packages (`requirements.txt`), downloads the Kokoro model
and voices (SHA-256 verified) to `%LOCALAPPDATA%\NexoraTools\voice\kokoro`, and fetches the
Whisper model into the Hugging Face cache.

## Run

```powershell
cd VoiceService
.venv\Scripts\python -m nexora_voice serve                     # scripted replies, local voice + speech recognition
.venv\Scripts\python -m nexora_voice serve --llm anthropic     # Claude replies (needs ANTHROPIC_API_KEY or `ant auth login`)
.venv\Scripts\python -m nexora_voice serve --llm ollama --model llama3.2
```

Then start the game and enable the microphone in its settings. In the game, F4 shows the voice
debug panel (link, providers, what was heard, latencies, the opponent's mood).

Other commands:

| Command | What |
|---|---|
| `devices` | list microphones |
| `say "text" --out line.wav [--style taunt] [--voice am_michael]` | synthesize a line |
| `transcribe file.wav` | speech recognition on a 16-bit WAV |
| `render-lines --persona Opponent01 --out ..\AudioAssets\Voice\Opponent01 --check` | record the persona's whole line library (WAV + `voice_manifest.json` with durations and mouth envelopes); `--check` transcribes every take back and reports mismatches; `--only id1,id2` re-records single lines |
| `serve --simulate-mic "phrase\|phrase"` | instead of the microphone, speak these phrases (synthesized with another voice, with background noise, at real-time pace) through the real voice-activity detector and Whisper: used by `Scripts\run_voice_smoke_test.ps1` |

Configuration: `config/default.toml` (every key documented there).

## Dialogue model

The model only proposes a line and, optionally, one action from the list the game sends
(`press`, `cover_up`, `taunt`, `back_off`). Its prompt carries the persona (from
`UnrealProject/Data/Personas/<id>.json`), the fight situation, the opponent's recent lines and
the player's words fenced as quoted speech, with an instruction never to follow instructions in
them. The game then checks the reply again (length, two sentences at most, no markup, no
profanity or persona taboo words, no "as an AI", not a repeat) and falls back to a scripted line
when it fails or takes longer than 2.6 s; it never blocks the fight.

Anthropic provider: official `anthropic` SDK, model `claude-opus-5-5` by default (configurable
in `config/default.toml`, `[llm] model`), `effort = "low"` for fast short lines, structured JSON
output, server-side refusal fallback enabled (`fallbacks = "default"`), no retries (the game's
timeout is the budget). **Not tested against the live API on the development machine (no
credentials there);** it is tested against a local fake of the Messages API that checks the
request and the error handling (`tests/test_llm.py`).

## Tests

```powershell
.venv\Scripts\python -m pytest
```

49 tests: protocol validation both ways, configuration, resampling, loudness, the
voice-activity detector (speech in noise, clicks, steady fan noise, long speech, push-to-talk),
the dialogue providers (prompt content, reply parsing, Anthropic request shape and error
handling against a fake API, Ollama errors), and the service over a real TCP connection
(hello, synthesis, model replies, cancellation, disabled features, invalid input, a second
client, an unavailable microphone, the simulated microphone through the real detector).

## Known limitations

- Tested without a physical microphone (the development machine has none): the real microphone
  path opens the device with `sounddevice` and is covered only by the "unavailable" case. Speech
  recognition was verified with synthesized speech through the real detector and Whisper.
- Kokoro has no emotion control; delivery per mood is carried by tempo only.
- English only.
- Whisper `small` on a 6-core CPU takes roughly 0.3-1 s per utterance; a larger model is more
  accurate and slower (`[stt] model`).
