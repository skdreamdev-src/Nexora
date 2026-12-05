# Guide video

`Nexora_Guide.mp4` (with captions burned in, and `Nexora_Guide.srt` beside it) shows a new
player how to start Nexora and play it. Everything in it is rebuilt by scripts from the game
itself:

| Step | Command | Makes |
|---|---|---|
| 1. Package the game | `powershell -ExecutionPolicy Bypass -File Scripts\package_game.ps1` | the packaged game and its menu screenshots (`Packaged\Windows\Nexora\Saved\Smoke`) |
| 2. Voice screenshot | `powershell -ExecutionPolicy Bypass -File Scripts\run_voice_smoke_test.ps1` | `UnrealProject\Saved\Smoke\NexoraVoiceSmoke.png` |
| 3. Footage | `powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_footage.ps1` | `Work\<clip>` for the fight and each other game (drill, range, slip, circuit, keeper, quiz, beat): every frame plus the game's cue log |
| 4. Camera beside game | `powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_moves.ps1`, then `MotionTracking\.venv\Scripts\python Documentation\Video\prepare_moves.py` | `Work\move_<name>`: the camera window and the game window, recorded live with one clock (boxing, targets, keeper, beats, menus, and off: boxing with the switch "Arms and head follow you" turned off for 20 s, so that the figure shows grey arms), and which moment of the test film each picture shows |
| 5. Download pages | `powershell -ExecutionPolicy Bypass -File Documentation\Video\capture_page.ps1` | `Work\stills`: the public release page and the Download folder with the zip parts, without a login |
| 6. Narration | `VoiceService\.venv\Scripts\python Documentation\Video\render_narration.py --check` | `Work\narration`: one WAV per line; `--check` transcribes each with Whisper |
| 7. Video | `MotionTracking\.venv\Scripts\python Documentation\Video\make_guide_video.py` | `Nexora_Guide.mp4` and `.srt` (`--preview 0` writes one PNG per segment instead) |

The test film (`MotionTracking/tools/render_test_player.ps1`) must exist, the game's audio files must be built (`AudioAssets\build_audio.py`), and ffmpeg must be on PATH.

How it works:

- **Script:** `guide_script.json` holds every segment: what is shown (game footage, a menu
  screenshot with highlight boxes, or a drawn slide) and what is said. A line's `text` is the
  caption; `say` (optional) is what the voice speaks when the two differ.
- **Footage:** the packaged game runs the scripted fight and each of the other seven games (their
  smoke-test players, launched from the hub) with `-dumpmovie`
  (every frame saved as an image) and `-UseFixedTimeStep -FPS=30` (each frame advances the game
  exactly 1/30 s), so the footage is smooth 30 fps on any PC. Menus are Slate widgets, which
  frame dumps do not include, so menus are shown from the smoke tests' screenshots or a live recording.
- **Live recordings:** the real tracker watches the filmed test player (rendered by
  `MotionTracking/tools/render_test_player.ps1`; computer-made, MakeHuman, CC0) and shows what it
  detects, as `Nexora.exe --nexora-camera-check` does; the packaged game draws the arms. ffmpeg
  (8 or newer, Windows Graphics Capture) records exactly these two windows in real time, so the delay
  in the film is the real one, and nothing else on the desktop can get into it. The menus are driven
  with key messages sent to the game's own window. This needs a connected desktop session.
- **Sound:** `-NexoraCueLog` makes the game log every sound it starts (and the music levels)
  with its frame number; the video's game sound is rebuilt from that log with the same built
  audio files and the game's default mix. If a capture's sound drifts from the picture,
  `sync.json` (`{"fight": 0, "quiz": 0, ...}`, in frames) corrects it.
- **Narration:** Kokoro (`af_heart`), the voice service's local text-to-speech; "Tobi" is spoken
  as "Toby" and "Play Nexora" with a short pause, so that it is pronounced as intended.

Licences: music by Kevin MacLeod (CC BY 4.0, credited at the end of the video), Kokoro-82M
(Apache-2.0), Roboto (Apache-2.0, from the engine), slide icons are Segoe UI Emoji glyphs (Windows) rendered as images.
