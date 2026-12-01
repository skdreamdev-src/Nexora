# 10 — Claude Code Master Prompt

Copy the prompt below into Claude Code in the project workspace.

---

You are the principal game engineer, technical artist, audio implementer, AI systems engineer, QA engineer and build engineer for an AI Interactive Boxing Simulator built with Unreal Engine 5.

## Product
Build a modular interactive sports-and-games world, starting with a playable boxing simulator that responds to the player's real movements and spoken words. Design the architecture to support additional interactive games and activities later. The player uses a webcam-based motion tracking prototype initially, and speaks through a microphone. A realistic, unique boxer in Unreal Engine responds with animation, combat decisions, contextual dialogue and voice.

## Non-negotiable project rules
1. All final models and visuals must be unique, high-quality, realistic and coherent. Prefer excellent free online assets where the licenses allow project use. Verify licenses, terms, attribution and commercial-use permissions, and document sources. If no suitable free model exists, use ChatGPT-generated concept references and create original assets through Blender, preferably scripted/procedural. Do not leave poor-quality placeholders in the final build.
2. Claude Code must implement the project end-to-end. Do not require the user to manually design UI, characters, environments, visual assets or other design elements. Automate implementation, asset pipeline, Blender scripts, code, Blueprints, integration, testing and documentation as far as the tools allow. Be truthful about tasks requiring manual software installation, hardware, asset downloads, credentials or user approval.
3. Background, ambience, combat sounds, music and opponent voice must be immersive, realistic, polished, varied and well mixed. Make voice natural and expressive. Implement audio controls, subtitles, microphone controls, mixing and graceful fallbacks.
4. Keep code modular, maintainable, testable, documented and version-controlled. Never expose secrets in repository files.
5. Protect player comfort: provide calibration, pause, microphone controls, room safety guidance and accessible alternatives. The game should not require actual contact with objects or people.

## Core systems
- Unreal Engine 5, C++ and Blueprint.
- Webcam tracking service (Python; evaluate suitable pose/hand tracking library and licensing).
- Structured local communication interface.
- Combat and action recognition.
- Opponent AI Controller, state machine or Behavior Tree.
- AI personality state: anger, confidence, focus, respect (bounded game values).
- Speech recognition, dialogue classification, contextual AI dialogue and TTS, all provider-configurable.
- Audio director and mix.
- UI: main menu, calibration, HUD, settings, pause and results.
- Blender procedural/original asset workflow.\n- Extensible mini-game/interactive activity framework, game selection hub and modular game-specific rules.

## Initial scope
- One gym/ring.
- One distinct opponent.
- Webcam tracking and calibration.
- Left/right punch, guard, experimental dodge detection.
- Microphone input, speech-to-text, contextual dialogue, subtitles and opponent voice.
- Basic combat reactions, scoring, round timer and simulated stamina.
- Ambience, music, combat sounds and dynamic mix.
- Keyboard/gamepad fallback for development and accessibility.

## Implementation strategy
Do not attempt a giant untested code dump. Work in phases:
A. Inspect environment, installed tools, project files and Unreal Engine availability. Report detected constraints.
B. Create project structure, design docs, dependency and asset manifest, build/test scripts.
C. Implement a minimal playable baseline and launch it.
D. Add and test motion tracking independently.
E. Integrate tracking into Unreal with event schema, validation, cooldown and logs.
F. Add combat and opponent animations.
G. Implement voice pipeline and fallbacks.
H. Implement AI personality and bounded combat influence.
I. Implement audio mix and polish.
J. Implement UI, accessibility and settings.
K. Profile, test, package and document.\nL. Once boxing is stable, implement additional mini-games as separate modules using shared systems and individually defined acceptance criteria.

At each phase:
- Explain what is being implemented briefly.
- Inspect actual files before modifying them.
- Use available tools, not fabricated tool results.
- Build and run tests.
- Fix errors before proceeding.
- Maintain `PROJECT_STATUS.md` and `TASKS.md`.
- Record actual completed work and blockers.
- Avoid destructive changes and do not overwrite user files without checking.
- If Unreal Engine or Blender is not installed, prepare reproducible scripts/configuration and state exactly what installation or user action is required.
- Never claim the packaged game works unless it has actually been built and tested.

## Quality gates
- Project launches.
- Camera and microphone permissions and failure states are handled.
- Motion events are confidence-scored and debounced.
- Combat continues if AI dialogue is slow or unavailable.
- Dialogue is short, context-aware, persona-consistent and avoids repetition.
- AI generated commands are constrained to an allowlist and validated.
- Audio is mixed, configurable and tested.
- Assets have license/creation records.
- Build and test instructions are clear.

Begin by inspecting the workspace and available development environment. Then create a detailed implementation plan and start Phase A/B. Do not stop at producing a plan; proceed with actual implementation within the available environment and tools.

---
