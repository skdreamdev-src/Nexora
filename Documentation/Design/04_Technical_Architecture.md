# 04 — Technical Architecture

## Suggested stack
- Unreal Engine 5 (choose and document a compatible stable version).
- C++ for foundational systems and integration; Blueprint for iteration, animation and gameplay composition.
- Python tracking prototype (MediaPipe or another suitable library, after checking licensing, availability and compatibility).
- Local process communication initially via UDP or WebSocket, with schema and validation.
- Speech recognition: evaluate local/offline and online options; choose based on latency, accuracy, privacy, license and costs.
- Dialogue AI: use a configurable provider abstraction. Local model or cloud API choices must be explicit, not hardcoded.
- Text-to-speech: configurable voice/provider abstraction; evaluate quality, latency, license, costs and offline availability.
- Blender for original procedural/scripted asset creation.
- Unreal AI: AI Controller, state machine/Behavior Tree, animation system and combat state logic.

## High-level flow
1. Webcam capture in tracking service.
2. Pose/hand landmarks, filtering and normalization.
3. Gesture/action classifier and confidence score.
4. Structured event emitted to Unreal.
5. Unreal validates event, applies cooldown and combat rules.
6. Combat state and animation response.
7. Dialogue context updated by events and utterances.
8. AI dialogue response generated, filtered and rendered as subtitles/audio.
9. Dynamic audio mix reacts to fight state.

## Interface contract (initial)
Example JSON event:
```json
{
  "schema_version": 1,
  "event": "LEFT_PUNCH",
  "confidence": 0.87,
  "timestamp_ms": 123456,
  "source": "webcam"
}
```
This is illustrative. Implement robust schema validation, rate limiting, reconnection, logging and graceful handling of invalid data. Use a monotonic clock and avoid trusting remote/unvalidated input.

## Unreal modules/systems
- `PlayerTrackingSubsystem`: receives and validates tracking events.
- `CombatSubsystem`: manages combat rules, hit/miss/block state and cooldowns.
- `BoxerAIController`: drives opponent behavior.
- `OpponentPersonalityComponent`: stores bounded state and traits.
- `DialogueSubsystem`: context, speech recognition integration and response pipeline.
- `AudioDirector`: audio mixing, ambience, music and event-based sound.
- `SessionSubsystem`: rounds, session state and pause.
- `CalibrationWidget` and `HUD`: user-facing setup and feedback.

## Communication
Start with a local-only communication path. Add authentication or access control if services are exposed beyond the local machine. Keep secrets in environment/configuration mechanisms outside version control.

## Latency and reliability
Define measurement points and target budgets during implementation. Track end-to-end latency and degrade gracefully if voice, tracking or AI services fail. Combat should not freeze when dialogue generation is slow.
