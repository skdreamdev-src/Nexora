# 09 — Motion Tracking

## Initial hardware
- USB webcam.
- Microphone.
- PC with target GPU/CPU.
- Well-lit, unobstructed space.

## Pipeline
1. Camera capture.
2. Pose/hand landmarks.
3. Calibration and coordinate normalization.
4. Filtering and smoothing.
5. Gesture/action recognition.
6. Confidence and cooldown checks.
7. Event transport to Unreal Engine.
8. Debug display and logs.

## Initial actions
- Left punch.
- Right punch.
- Guard.
- Simple left/right torso movement (experimental).

## Important limitations
A single webcam can be occluded, have poor lighting, and misinterpret movements. It is not a guaranteed substitute for dedicated tracking. Camera placement, distance and user clothing may affect recognition. Do not advertise validated punch force, health or biomechanical metrics.

## Calibration
- Show camera preview.
- Check lighting and user visibility.
- Record neutral stance.
- Establish hand/torso zones.
- Set sensitivity and cooldown.
- Provide a calibration success indicator and repeat option.

## Debugging
Display landmarks, recognized event, confidence, event timestamp, latency, camera status and calibration status. Provide keyboard/gamepad testing to isolate game logic from tracking.
