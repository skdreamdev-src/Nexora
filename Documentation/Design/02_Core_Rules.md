# 02 — Core Rules

## Rule 1: Models and visuals
- Models must be unique, realistic, high-quality and visually coherent.
- Prefer excellent free online assets wherever the asset license and usage conditions permit.
- Audit licenses, attribution, redistribution and commercial-use permissions; record source and license in an asset manifest.
- Avoid low-quality, generic, repetitive or placeholder-looking assets in the final game.
- When a suitable free model cannot be found, use ChatGPT-generated concept/reference imagery and create original Blender assets, using scripted/procedural workflows when feasible.
- Each boxer should have distinctive appearance, physique, facial features, outfit, silhouette, movement and personality.
- Environments, ring, lighting, props, materials and effects must support the same visual direction.
- Generated concept images are references, not automatically production-ready geometry or textures.

## Rule 2: Claude Code implementation
- Claude Code is the primary agent for end-to-end coding and project implementation.
- Claude Code should build and integrate code, Blueprint systems, project configuration, asset pipelines, testing, documentation and optimization.
- The user should not be required to manually design UI, characters, environments or visual assets.
- Claude Code should automate Blender through scripts for original assets where practical.
- ChatGPT-generated concepts may guide original modeling and art.
- Keep the implementation modular, maintainable, documented, version-controlled and runnable.
- Claude Code must not claim completion for components it has not implemented or validated. Provide clear blockers and manual prerequisites.

## Rule 3: Audio
- Audio should be immersive, polished and believable.
- Background music must fit the boxing atmosphere and be controllable.
- Ring ambience should sound realistic.
- Footsteps, punches, blocks, impacts, breathing and movement should be varied and natural.
- Opponent voice must sound expressive and credible; dialogue should not sound robotic.
- Audio components must be mixed coherently: music, ambience, speech, action sounds and UI sounds.
- Sound mix and events should respond to fight state, opponent emotional state and gameplay events.
- Avoid repetitive, low-quality or harsh audio.
- Provide audio settings for volume, mute, subtitles and microphone input; avoid unexpectedly loud playback.

## Quality requirements
- Realistic graphics, materials, lighting and animation.
- Responsive AI and dialogue with latency budgets defined and tested.
- Stable performance on a documented target PC.
- Modular architecture and automated testing where possible.
- Accessibility options and user calibration.
- Safety-conscious gameplay: no actual contact with opponent or unsafe room setup required; clear play-space guidance.
