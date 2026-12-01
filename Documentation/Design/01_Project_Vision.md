# 01 — Project Vision

## Working title
**AI Interactive Boxing Simulator**

## Core experience
The player stands in front of a camera and/or uses supported motion hardware. The game recognizes selected body actions such as punches, guard posture and lateral movement. A lifelike opponent reacts to these actions in Unreal Engine and also engages in voice-based verbal interaction.

The opponent is more than a combat bot: it has a distinctive personality, dialogue style and contextual state that can influence its combat decisions and lines.

## Expansion vision\nThe project should be extensible into a broader interactive game world with multiple games and activities. Boxing remains the initial flagship game. Additional game modules should reuse shared player input, voice, AI character, UI, audio, session and environment systems where appropriate, while keeping game-specific rules isolated.\n\n## Experience pillars
1. **Physical interaction:** responsive, clearly recognized movements and calibrated controls.
2. **Verbal interaction:** the player can speak directly to the opponent; dialogue affects contextual responses and game state.
3. **Believable opponent:** animation, movement, reaction, personality and combat logic work together.
4. **Immersion:** realistic ring, gym, character art, lighting, ambience and dynamic sound mix.
5. **Buildability:** a modular, testable project that Claude Code can implement incrementally.

## Initial prototype scope
- Unreal Engine boxing gym scene and ring.
- One player-facing opponent.
- Webcam input and configurable motion tracking.
- Left/right punch event recognition, guard recognition and simple lateral dodge recognition.
- Microphone speech input, transcription and contextual dialogue.
- Opponent voice playback.
- Basic combat state machine and reaction animations.
- HUD: round timer, score, stamina (simulated initially), recognized actions and feedback.
- Audio ambience, music, voice and impact effects.
- Calibration, pause, accessibility and privacy controls.

## Scope exclusions for the first prototype
- Full competitive multiplayer.
- Tournament, career and online ranking systems.
- Advanced full-body tracking without supported hardware.
- Guaranteed detection of every real-world punch from a single webcam.
- Physical force or collision feedback hardware.
