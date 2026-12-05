# Nexora user guide

Nexora is a set of interactive games you play by moving and speaking. The first one is a
sparring session with Tobi "The Metronome" Adeyemi, a fictional boxer who sees your punches
through a webcam, hears what you say and talks back. Keyboard and gamepad always work too.

## What you need

| | Needed for | Notes |
|---|---|---|
| Windows 10/11 PC | everything | The picture quality adjusts itself to the PC (an Intel UHD 630 runs it at about 55 FPS) |
| Webcam (USB, 720p is plenty) | moving to play | Optional: keyboard and gamepad always work |
| Microphone | talking to him | Optional: you can type to him (T) |
| Python 3.12 | the tracker and the voice service | Both are separate local programs; the game runs without them. Not needed with the single-file `Nexora.exe` (it brings its own) |
| An Anthropic API key, or Ollama | free AI replies | Optional: without one he answers from his line library |

## Before you play: space and safety

- Clear about 2 x 2 metres. Nothing within arm's reach: walls, furniture, screens, people, pets.
- You never touch anything. Punches go into the air towards the screen.
- Warm up, stop if anything hurts, take breaks between rounds. Nexora's "stamina" is a game
  value from the fight, not a measurement of your body.
- The first start shows this once and asks about the microphone.

## Starting

A narrated guide video shows all of this: [Video/Nexora_Guide.mp4](Video/Nexora_Guide.mp4).

**With the single file `Nexora.exe`** (the portable build: the game, Tobi's voice and the
webcam tracker in one file, nothing else to install, not even Python; download it from the
[latest release](https://github.com/skdreamdev-src/Nexora/releases/latest)): double-click it. The
first start unpacks it into `%LOCALAPPDATA%\Nexora\App` with a progress window (about 2 GB, a
minute or a few); later starts begin at once. It then does what `Play Nexora.cmd` does (below).
Windows may warn "Windows protected your PC" because the file is not code-signed: "More info",
then "Run anyway". Settings and saves are in `%LOCALAPPDATA%\Nexora\Saved`, helper logs in
`%LOCALAPPDATA%\Nexora\Logs`; to remove Nexora, delete the file and `%LOCALAPPDATA%\Nexora`.
`Scripts\build_portable.ps1` builds it into `Packaged\Portable\` (with a README and the
third-party licence notices).

**From the project folder:**

1. Double-click **`Play Nexora.cmd`** in the project folder. A small window starts the voice
   service (he speaks and, once you allow the microphone, hears you) and the webcam tracker, which
   finds your camera by itself; then the game starts. Closing the game stops both. With `ANTHROPIC_API_KEY` set it uses Claude for free replies; otherwise he answers from
   his line library. By hand instead: the packaged `Packaged\Windows\Nexora.exe`, the tracker
   `MotionTracking\.venv\Scripts\python -m nexora_tracking run --preview`, and the voice service
   `VoiceService\.venv\Scripts\python -m nexora_voice serve`.
2. The first start shows a safety screen and asks about the microphone.
3. Sit or stand 0.7 - 2.5 m from the camera with your head, shoulders and hands in the picture
   and light in front of you. **Your virtual arms and head now move as you do; there is nothing to
   calibrate.** The small figure in the lower right shows what the camera sees; an arm drawn in
   colour is one the game is moving, a grey one is not, and a line in the figure says why. In the hub,
   **Calibration** shows it larger with a check-list of moves: raise your right hand, and the orange
   arm must go up (if the blue one does, choose "Swap left and right"). Say "hello Tobi" to test
   the microphone.
4. Choose a game: **Sparring**, or one of the seven others (see "The other games" below).

## Playing the sparring session

| Move | Webcam | Keyboard / mouse | Gamepad |
|---|---|---|---|
| Left / right punch | punch straight at the screen | Q / E, mouse buttons | LB / RB |
| Guard | both hands up by your face | hold Space | hold LT |
| Slip | lean head and shoulders left / right | A / D, arrows | D-pad |
| Pause menu | | P or Esc | Start |
| Talk | just speak (or hold V with push-to-talk) | | right stick button |
| Type to him | | T, Enter to send | |

He telegraphs each punch: his attacking glove glows and the screen says INCOMING. Guard to
block, slip to make him miss, or punch in the second half of the wind-up to counter. Every
punch costs stamina; guard up to recover. Rounds, round length and difficulty are in Settings.

**Talking.** Taunt him, ask him things, praise him, or just talk. He answers in his own voice
and remembers how the session is going: taunts and abuse make him angrier (he presses, but
his punches are still fully telegraphed), praise and respect calm him, a good counter dents
his confidence. Voice commands work any time: "pause", "resume", "start the fight", "end the
session" (he asks you to confirm with "yes"). Subtitles show what he says and what the game
heard you say.

## The other games

Every game uses the same moves (webcam, keyboard or gamepad): left / right punch (Q / E),
guard (hold Space), slip left / right (A / D). P or Esc pauses; the results screen offers
"Again" or "Back to the hub". Settings > Difficulty makes each game slower and more forgiving
(Easy) or faster (Hard).

| Game | How to play |
|---|---|
| **Reflex Lights** (reaction, 1 min) | A lamp board calls a move: punch the lit pad (left/right), slip towards the amber arrow, or raise your guard for the red lamp. Answer before the lamp fades. The window shrinks as your streak grows and grows after a miss. Results show your average and best reaction time. |
| **Target Range** (accuracy, 45 s) | Discs slide along a rail through a glowing frame in front of each fist. Punch with that fist while a disc is inside its frame; the nearer the centre, the more points ("PERFECT"). Gold discs score double. Red discs must be let through: hitting one costs points. |
| **Slip Line** (footwork, up to 75 s) | Padded bags swing toward you along three lanes. Slip away from the side a bag comes at (a sign under the bags and the screen show the way); slip either way for one at your head; meet a heavy red bag with your guard. A slip protects you for half a second, so time it. Three lives. Nothing touches you: the bags are on screen only. |
| **Training Circuit** (timed workout, 2 min) | Four 20-second stations on a heavy bag, 5 s rest between: speed punches (alternate hands), slip rhythm (alternate sides), guard and counter (hold the guard; when the board's light turns green, punch left then right), combo finisher (copy the four-move combos shown on screen). Each station earns bronze, silver or gold. |
| **Goalkeeper** (sports skill, 1 min) | A ball machine shoots ten penalties. Its lamp shows where it is aiming just before it kicks. Once the ball is in the air, dive that way with a punch or slip (left or right), or catch a high ball in the middle with your guard. Moving before the kick does nothing; faster saves score more. (With Settings > High-contrast warnings the aim is also written on screen.) |
| **Corner Quiz** (talk, about 4 min) | Tobi reads eight questions about boxing, training and safety, each with answers A, B and C. Answer by saying the letter or the answer (microphone on), by typing (T, then Enter), with the keys 1 2 3, or with a move: left punch A, guard B, right punch C. You have 15 seconds after each question; Tobi tells you if you were right and why. |
| **Beat Pads** (rhythm, 70 s) | An original 112 BPM training track plays; glowing notes fly into five pads in time with it. Hit each pad as its note arrives: left / right punch for the big pads, guard for the top pad, slips for the side pads. Within 70 ms of the beat is perfect, within 140 ms good. Every 10 in a row raises the multiplier. |

## Settings

- **Audio**: master, music, ambience, opponent voice, combat effects, interface. Music and
  ambience step back automatically while he speaks.
- **Voice and microphone**: microphone on/off, push-to-talk, device, opponent voice (off =
  subtitles only), AI replies (off = scripted lines only).
- **Gameplay**: difficulty (Easy: longer warnings and softer hits; Hard: faster, busier
  opponent), rounds, round length, webcam tracking on/off, arms and head follow you, swap left
  and right (mirrored cameras), show my figure.
- **Graphics**: picture quality (Automatic adjusts to the PC while you play; Low if it stutters).
- **Accessibility and comfort**: subtitles and their size, reduce flashes (no red flash when
  hit), high-contrast warnings (brighter glow and an on-screen arrow for the attacking hand),
  guard toggles instead of hold, camera motion (less sway and shake).

## Privacy

- The microphone is off until you allow it, and the voice service closes the device when it is
  turned off. Speech recognition (Whisper) runs on your computer; audio is never stored or sent.
- With AI replies on and the Anthropic provider chosen, the recognised **text** of what you
  said and a short fight summary are sent to that service for each reply. With Ollama or no
  model, nothing leaves your computer.
- The webcam is used only by the tracker on your computer; images are not stored or sent. The
  tracker sends the game only where your arms and head are, and your moves, over the local
  loopback. The camera is on while Nexora runs (its light shows it); start with
  `--nexora-no-tracking` to leave it off.
- The game keeps dialogue context for the current session only.

## Troubleshooting

| Symptom | What to do |
|---|---|
| The arms do not follow me | Look at the small figure in the lower right: grey arms are not being followed, and its bottom line says why. "Arms follow: OFF" means Settings > Gameplay > "Arms and head follow you" is off. Your hands must be in the picture, with light in front of you (the elbows may be outside it). `Nexora.exe --nexora-camera-check` shows what the camera sees. Two files tell what happened; please send them with a report: `%LOCALAPPDATA%\Nexora\Logs\tracker.log` (what the camera program saw, every 30 s) and `%LOCALAPPDATA%\Nexora\Saved\Logs\ArmsReport.txt` (what reached the game, every 10 s). |
| "No camera found" | Plug it in (no restart needed), close other programs that use it (video calls), and allow desktop apps in Windows Settings > Privacy & security > Camera. |
| "The camera picture is black" | Open the camera's cover; check the same privacy setting; `--nexora-tracker-args="--camera 1"` chooses another camera. |
| My left arm moves the right glove | Settings > Gameplay > Swap left and right. |
| "Camera: waiting for the camera program" | Start the game with `Nexora.exe` or `Play Nexora.cmd`, not the game's own exe. |
| "Voice service: not running" | Start the game with `Play Nexora.cmd` (or start `nexora_voice serve`); F4 shows the link and each provider's state. |
| "microphone UNAVAILABLE" | Check the device in Windows sound settings and in Settings > Voice > Microphone device. |
| He replies with stock lines only | AI replies are off, no model is configured, or the model took longer than 2.6 s (his line library takes over). F4 shows why. |
| No sound when the window is in the background | Windows games mute when unfocused; click the game window. |
| Low frame rate | The automatic quality needs a few seconds of play to settle. Otherwise Settings > Graphics > Picture quality: Low. |

## Known issues

- The camera was tested with recorded films of a moving player and of real people, not with a
  physical webcam on the development PC; depth (how far a hand is towards the camera) is an
  estimate, as with any single webcam. The microphone was tested with recorded speech.
- His voice has no emotion control; mood shows in tempo and word choice, not tone.
- His mouth opens and closes with his voice, but there is no full lip sync (no visemes) and no
  facial expressions yet.
- Your own arms are simple shapes.
- No screen-reader support in the menus.
