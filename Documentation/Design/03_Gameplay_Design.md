# 03 — Gameplay Design

## Interaction channels
- Physical movement through webcam-based tracking initially; optional VR or sensor support can be explored later.
- Voice through microphone and speech-to-text.
- Gamepad/keyboard fallback for testing and accessibility.

## Physical interaction concepts
- Left punch and right punch (recognition should be configurable; use confidence thresholds and cooldowns).
- Guard: hands raised in a calibrated guard zone.
- Dodge/lean: limited directional upper-body or torso displacement.
- Footwork: later scope; webcam-based foot detection may be unreliable depending on camera position and occlusion.
- Calibrate user, camera placement, lighting and neutral stance before each session.

## Verbal combat
Player can trash-talk, challenge, encourage, ask questions, issue permitted commands or simply converse.
Dialogue is contextual: the opponent responds to what happened in the fight, recent utterances, its persona and game state.

### Illustrative exchange
Player: “You're too slow!”
Opponent: “Keep talking. Let's see if you can land a clean hit.”

Player: “I dodged that one.”
Opponent: “Nice move. Don't get comfortable.”

These are examples, not mandatory dialogue.

## Voice-command and dialogue routing
Separate utterances into categories:
- Combat command (e.g., start/stop training, where supported)
- Gameplay-relevant taunt or challenge
- Conversation
- Unclear/low-confidence speech

Never assume every utterance is a command. Provide a visible transcription or indicator when helpful, configurable confirmation for commands, and an option to disable microphone.

## Combat feedback
- Hit/miss/block indicators.
- Score and combo feedback.
- Round timer.
- Simulated stamina and opponent state.
- Optional performance metrics: action recognition confidence, reaction time and accuracy.
- Avoid treating camera-only estimates as validated medical or biomechanical metrics.

## Modes
Prototype: training session against one opponent.
Later: drills, round-based sparring, personality variants, challenge mode, tutorial and practice mode.

## Safety and comfort
- Provide play-space warning and calibration.
- Do not encourage hitting walls, furniture or people.
- Support pause immediately.
- No physical contact with the opponent or required wearable equipment in initial prototype.
