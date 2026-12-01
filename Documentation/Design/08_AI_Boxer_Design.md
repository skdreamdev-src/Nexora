# 08 — AI Boxer Design

## Persona
Each opponent should have a distinct fictional persona, vocabulary, voice, movement and tactics. Persona profiles are configuration-driven.

## Suggested bounded state variables
- `anger`: 0–100
- `confidence`: 0–100
- `focus`: 0–100
- `respect`: 0–100
These are game variables, not psychological measurements.

## State update inputs
- Player action and performance.
- Dialogue category and sentiment/context.
- Opponent successful/failed actions.
- Round state and simulated stamina.
- Explicit scripted game events.

## Behavior states
- Calm: balanced attack and defense.
- Provoked: more assertive, may take risks.
- Frustrated: less disciplined or more varied behavior, but never unfairly aggressive.
- Confident: taunts and tries to dictate pace.
- Tired (simulated): slower animation/action choices.
- Respectful: controlled dialogue and tactics.

## Dialogue architecture
1. Transcribe player utterance.
2. Classify intent and relevance.
3. Assemble limited context (persona, current game state, recent events and dialogue).
4. Generate concise response.
5. Validate output for length, appropriateness, and game constraints.
6. Display subtitles and synthesize voice.
7. Store only session-relevant context; clear on session end unless the user chooses otherwise.

## Fallbacks
- If transcription confidence is low, ask for repetition or use a short fallback.
- If LLM/API fails, use local scripted dialogue.
- If TTS fails, show subtitles.
- If a request is actually a command, require appropriate confirmation where accidental triggering could disrupt gameplay.
- Dialogue processing must not block combat.

## AI behavior
Use Unreal gameplay state and animation logic for deterministic action selection where possible. LLM should primarily influence dialogue and high-level personality/intent, not directly control unrestricted physics, timing or arbitrary game functions. Validate every generated action against a finite allowlist of gameplay actions.

## Repetition
Track a short session-level history of recent lines and response categories; avoid repeating lines or behaviors. Include cooldowns and personality-specific variation.
