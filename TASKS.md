# Tasks

Phases follow `Documentation/Design/05_Development_Roadmap.md` / the master prompt (A–L).

## Phase A — environment inspection
- [x] Detect UE, toolchain, Blender, Python, hardware, devices
- [x] Record constraints in PROJECT_STATUS.md

## Phase B — project structure
- [x] Folder layout, design docs, asset manifest
- [x] Tracking protocol spec
- [x] Git repo, ignore/LFS rules, GitHub auto-sync
- [ ] Build/test scripts (`Scripts/build_editor.ps1`, `Scripts/run_tests.ps1`)

## Phase C — minimal playable baseline
- [x] UE project skeleton (NexoraCore, NexoraBoxing)
- [ ] Compile editor target successfully
- [ ] Game mode, generated gym/ring test level (editor Python), launch smoke test
- [ ] Headless automation smoke test

## Phase D — motion tracking (standalone)
- [x] Protocol, transport, filters, calibration, classifier, synthetic data, CLI, tests (290 passing)
- [x] Heartbeat state fields + receiver-rule validator updates (protocol amendment)
- [ ] Re-tune thresholds with real webcam footage (needs a camera)
- [ ] Confirm pose model licence

## Phase E — tracking → Unreal
- [ ] `UPlayerTrackingSubsystem` UDP receiver per protocol (validation, rate limit, seq, heartbeat)
- [ ] Debug overlay; keyboard fallback

## Phases F–L
- [ ] Combat system & opponent animation (F)
- [ ] Voice pipeline: STT, dialogue routing, LLM provider abstraction, TTS, fallbacks (G)
- [ ] AI personality & bounded combat influence (H)
- [ ] Audio director & mix (I)
- [ ] UI, settings, accessibility (J)
- [ ] Profiling, packaging, docs (K)
- [ ] Additional games via the hub (L)
