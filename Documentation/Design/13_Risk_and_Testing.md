# 13 — Risks and Testing

## Risks
- Camera tracking can be inaccurate due to lighting, occlusion, distance, angle or movement ambiguity.
- Free asset licenses can vary and may not allow the desired use.
- Voice/LLM/TTS services can add cost, latency, network dependency or privacy concerns.
- Unreal and external Python service integration can fail or require environment setup.
- High-quality character assets may require retargeting or animation cleanup.
- Audio quality depends on source material, mix, voice provider and performance.
- AI-generated dialogue or action suggestions may be inappropriate or unreliable.
- Performance constraints may vary by target hardware.

## Mitigations
- Isolate tracking, dialogue and voice providers behind interfaces.
- Use local scripted fallback behavior.
- Keep gameplay independent of slow AI requests.
- Use clear privacy controls and microphone status.
- Log tracking confidence and provide calibration.
- Keep a manifest of licenses and source assets.
- Validate generated AI output and constrain game actions.
- Test on documented hardware.

## Testing matrix
- Camera unavailable, reconnect, poor lighting and occlusion.
- Calibration retry.
- False punch detection and missed punch.
- Left/right event and guard detection.
- Tracking service disconnect during gameplay.
- Speech recognition low confidence, silence and noise.
- LLM unavailable, slow or malformed output.
- TTS unavailable.
- Microphone mute and subtitles.
- Audio mixing and clipping.
- Pause/resume, round transitions and session end.
- Performance profiling and packaged build.
- Asset license manifest audit.

## Release gate
Do not label the project complete until the build, controls, test results, known limitations, dependency setup and asset/license records are documented.
