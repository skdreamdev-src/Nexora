# 05 — Development Roadmap

## Phase 0: project bootstrap
- Select Unreal Engine version and target PC.
- Create repository and project.
- Claude Code creates baseline folder structure, build scripts and documentation.
- Confirm game launches and automated smoke test.

**Acceptance:** project opens/builds and launches; repository instructions and dependency list exist.

## Phase 1: gym scene and boxer
- Build a basic ring and training gym.
- Add a high-quality opponent character and animation set from vetted free assets where possible.
- Use original Blender assets if required.
- Set camera and lighting.

**Acceptance:** scene runs, character is visible, idle animation plays, asset licenses recorded.

## Phase 2: webcam tracking
- Tracking service captures camera.
- Detect pose/hand landmarks and display calibration preview.
- Add neutral stance calibration and confidence output.
- Recognize initial left/right punch events and guard.
- Add optional simple dodge detection.

**Acceptance:** events are reliable enough under documented lighting and camera placement; false-positive/false-negative logs and manual fallback.

## Phase 3: Unreal integration
- Implement event protocol.
- Receive events in Unreal.
- Add debug overlay, validation and cooldown.
- Connect actions to animations and opponent reaction.

**Acceptance:** tracking events visibly affect gameplay; disconnect/reconnect handled.

## Phase 4: combat system
- Combat state machine.
- Attack, defense, dodge, hit/miss/block and cooldown logic.
- Simulated stamina and score.
- Round/session flow.

**Acceptance:** reproducible combat scenarios and test coverage for key state transitions.

## Phase 5: voice pipeline
- Microphone permission and input selection.
- Speech recognition and confidence.
- Dialogue routing.
- Contextual opponent response.
- Subtitles and TTS.
- Microphone mute, volume and fallback.

**Acceptance:** player can speak, receive context-appropriate response, and voice failures do not interrupt combat.

## Phase 6: opponent AI and personality
- Personality profiles.
- Bounded emotional/game state.
- Dialogue context and memory limited to current session.
- AI combat decisions, reaction variety and cooldowns.
- Testing for repeated/contradictory behavior.

**Acceptance:** opponent responses and behavior vary sensibly and remain game-appropriate.

## Phase 7: audio polish
- Ambience, music, voice, footsteps, punch/block effects and UI audio.
- Variation, mix ducking and spatialization where appropriate.
- Settings and accessibility.

**Acceptance:** audio mix tested at multiple volume settings; repetitive audio minimized.

## Phase 8: UI and polish
- Menu, calibration, HUD, settings, session results.
- Visual polish, lighting, animation blending and performance.
- Accessibility and user comfort.

**Acceptance:** end-to-end session playable without developer console.

## Phase 9: optimization and release readiness
- Profiling and target performance.
- Automated and manual regression tests.
- Asset/license manifest.
- Build packaging and documentation.
- Known issues and support guide.

**Acceptance:** packaged build, documented dependencies, tested launch and honest release checklist.

## Expansion phase: additional interactive games
After the boxing prototype is stable, add games one at a time as modular experiences. Each should have its own design brief, input mapping, rules, feedback, assets, audio, tests and acceptance criteria. Reuse shared systems only where it improves consistency; avoid tightly coupling mini-games to boxing logic. Maintain a game selection hub and session flow when multiple activities are implemented.
