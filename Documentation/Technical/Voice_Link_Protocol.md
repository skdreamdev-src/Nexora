# Nexora Voice Link Protocol v1

The local link between the game (client) and the voice service `VoiceService/` (server).
The service does the heavy, optional work: microphone capture, speech recognition (STT),
text to speech (TTS) and calls to a dialogue model (LLM). The game owns everything that
affects play: what an utterance means, which line the opponent says, whether a command is
obeyed, subtitles and playback.

**The game never depends on the link.** With no service running, the opponent still talks
(pre-rendered lines and subtitles), the player can type to him, and combat is unaffected.
Every request has a timeout on the game side, after which a local fallback is used.

## Transport

| | |
|---|---|
| Endpoint | TCP `127.0.0.1:47781` (the service listens; loopback only) |
| Framing | One JSON object per line, UTF-8, terminated by `\n` (NDJSON). No `\n` inside a message (JSON escapes it). |
| Max line | 4 MiB (speech audio is base64 inside the line). Longer lines: the receiver closes the connection. |
| Clients | One at a time. A second connection gets `{"type":"error","reason":"busy"}` and is closed. |
| Liveness | Each side sends `ping` every 2 s when idle; a peer silent for 6 s is considered gone. |
| Reconnect | The game retries every 2 s while disconnected. |

Every message has `"v": 1` and a `"type"`. Unknown types are ignored (forward compatibility);
a message with the wrong `v`, a missing required field or a field of the wrong type is dropped
and counted. Strings are limited as stated; numbers must be finite.

## Game → service

| type | fields | meaning |
|---|---|---|
| `hello` | `client` (str ≤ 64), `persona` (str ≤ 64, id of the persona file) | first message after connecting |
| `config` | `mic_enabled` (bool), `push_to_talk` (bool), `input_device` (str ≤ 128, `""` = system default), `tts_enabled` (bool), `llm_enabled` (bool) | user settings; sent after `hello` and whenever they change. `mic_enabled=false` closes the microphone stream: no audio is captured at all. |
| `ptt` | `down` (bool) | push-to-talk key state (only used when `push_to_talk`) |
| `say` | `id` (int ≥ 1), `text` (str 1..300), `style` (str ≤ 16) | synthesize a line; answered by `speech` or `speech_error` |
| `generate` | `id` (int ≥ 1), `utterance` (str 1..300), `intent` (str ≤ 24), `context` (object, ≤ 32 keys), `recent_lines` (array of str ≤ 8), `max_words` (int 3..40), `actions` (array of str ≤ 8: the allowed action tags) | ask the dialogue model for the opponent's reply; answered by `reply` or `reply_error` |
| `cancel` | `id` (int) | the game no longer needs the answer to `id` (timed out) |
| `ping` | – | liveness |

`context` keys used by the shipped game: `phase`, `round`, `rounds`, `clock_s`, `score`,
`player_stamina`, `opponent_stamina`, `opponent_state`, `mood`, `anger`, `confidence`,
`focus`, `respect`, `last_events` (array of short strings). Values are strings, numbers,
booleans or arrays of strings.

## Service → game

| type | fields | meaning |
|---|---|---|
| `hello` | `service` (str), `stt` / `tts` / `llm` (objects: `provider` str, `ready` bool, `detail` str) , `devices` (array of str ≤ 32) | capabilities; sent on connect and again when a provider's readiness changes (models finish loading) |
| `status` | `mic` (one of `off`, `listening`, `hearing`, `processing`, `muted`, `unavailable`), `level` (0..1), `detail` (str ≤ 200) | microphone state; on change and at most 10 per second while hearing speech |
| `utterance` | `id` (int ≥ 1), `text` (str 1..300), `confidence` (0..1), `duration_ms` (int), `stt_ms` (int) | the player said something |
| `speech` | `id` (int, the `say` id), `sample_rate` (one of 16000, 22050, 24000, 44100, 48000), `format` (`"pcm_s16le"`, mono), `audio` (base64, ≤ 15 s of audio), `tts_ms` (int), optional `part` (int 0..32, default 0) and `final` (bool, default true) | synthesized audio. A line may arrive in several parts (one per sentence, in order, all with the same sample rate) so playback can start after the first sentence; the part with `final: true` ends it. |
| `speech_error` | `id`, `reason` (str ≤ 200) | TTS failed or is disabled |
| `reply` | `id`, `text` (str 1..300), `action` (str ≤ 24, `""` for none), `provider` (str ≤ 32), `llm_ms` (int) | model reply candidate. **The game validates it again** (length, wording, repetition, action allowlist) and may discard it. |
| `reply_error` | `id`, `reason` (str ≤ 200) | no reply (disabled, timeout, provider error, refused, invalid) |
| `ping` | – | liveness |
| `error` | `reason` (str ≤ 200) | protocol-level problem; may be followed by closing the connection |

## Rules

1. The service never sends audio or text it was not asked for, except `utterance` (only while
   the microphone is enabled by `config`) and `status`.
2. The service keeps no conversation memory of its own. Everything the model may know comes in
   each `generate` request, so clearing the game session clears the dialogue context.
3. Requests are answered in any order; the game matches answers by `id` and ignores answers to
   ids it no longer waits for.
4. The game treats every field as untrusted: `reply.text` goes through the same validator as any
   generated line, `reply.action` must be in the allowlist the game sent, audio is bounded by
   size and duration before it is played.
5. Secrets (API keys) live only in the service's environment. They are never sent over the link
   or written to logs.

## Example

```
game → {"v":1,"type":"hello","client":"Nexora 0.1","persona":"Opponent01"}
svc  → {"v":1,"type":"hello","service":"nexora-voice 0.1","stt":{"provider":"faster-whisper","ready":true,"detail":"small int8"},"tts":{"provider":"kokoro","ready":true,"detail":"bm_george"},"llm":{"provider":"none","ready":false,"detail":"no API key"},"devices":["Microphone (USB)"]}
game → {"v":1,"type":"config","mic_enabled":true,"push_to_talk":false,"input_device":"","tts_enabled":true,"llm_enabled":true}
svc  → {"v":1,"type":"utterance","id":1,"text":"You're too slow!","confidence":0.91,"duration_ms":1180,"stt_ms":420}
game → {"v":1,"type":"generate","id":7,"utterance":"You're too slow!","intent":"taunt","context":{"phase":"fighting","round":2,"mood":"provoked"},"recent_lines":["Keep your hands up."],"max_words":18,"actions":["press","cover_up","taunt"]}
svc  → {"v":1,"type":"reply","id":7,"text":"Slow? Count the beats, then try me.","action":"press","provider":"anthropic","llm_ms":1630}
game → {"v":1,"type":"say","id":8,"text":"Slow? Count the beats, then try me.","style":"taunt"}
svc  → {"v":1,"type":"speech","id":8,"sample_rate":24000,"format":"pcm_s16le","audio":"…","tts_ms":610}
```
