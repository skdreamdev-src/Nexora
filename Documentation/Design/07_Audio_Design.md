# 07 — Audio Design

## Audio goal
Immersive, believable and dynamic audio that makes the player feel present in a boxing gym. Audio quality is a first-class feature.

## Audio layers
- **Room/ring ambience:** crowd or gym ambience appropriate to the scene, ventilation, subtle environmental details.
- **Music:** training or fight music, controlled by mode and session state.
- **Opponent voice:** varied, expressive voice with believable timing.
- **Player voice input:** microphone capture, clear input level and optional push-to-talk.
- **Combat sounds:** punches, blocks, glove contact, foot movement, ropes, corner and body movement sounds.
- **UI:** restrained menu, calibration, feedback and state-transition sounds.

## Mix
- Separate buses for music, ambience, dialogue, combat effects and UI.
- Dialogue ducking: reduce music/ambience when important speech occurs.
- Avoid clipping and excessively loud transients.
- Voice and punch effects should remain intelligible.
- Use spatialization where appropriate.
- Provide master, music, ambience, dialogue and effects sliders; microphone mute and input selection.
- Include subtitles and text display for voice responses.
- Allow user to disable or limit AI voice generation.

## Voice system
- Evaluate multiple TTS voices and vendors/local options.
- Confirm commercial use, generated audio rights, cost and privacy before selection.
- Avoid impersonating real individuals without permission.
- Use dialogue context and character voice profiles; avoid one-line repetition.
- Cache approved/reusable lines only if policy, privacy and licensing permit.
- Handle latency: use filler behavior or short local lines while generation is pending; do not stall combat.

## Dynamic audio states
- Training calm state.
- Active round.
- Player action.
- Opponent action.
- Impact/blocked/missed event.
- Low stamina.
- Round transition.
- Session end.

## Acceptance checks
- Audio remains clear at low/high volume.
- Dialogue is intelligible.
- Ducking is smooth.
- No looping sound becomes conspicuously repetitive.
- No unexpected microphone capture; user controls are clear.
- No unsupported claim that the system can infer precise real-world physical condition.
