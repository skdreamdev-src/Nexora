from __future__ import annotations

import dataclasses
from pathlib import Path

import numpy as np
import pytest

from conftest import run_frames, run_scenario, with_section
from nexora_tracking.calibration import Calibration, CalibrationFailure, Calibrator, normalize_frame
from nexora_tracking.config import Config
from nexora_tracking.landmarks import LM
from nexora_tracking.protocol import EventType
from nexora_tracking.synthetic import (
    ArmsDown,
    BodyModel,
    CameraModel,
    Dodge,
    Occlusion,
    Scenario,
    generate_frames,
)


def calibrate(sc: Scenario, cfg: Config | None = None) -> Calibration:
    cfg = cfg or Config()
    cal = Calibrator(cfg.calibration, cfg.guard)
    for f in generate_frames(sc):
        res = cal.add(f)
        if res is not None:
            return res
    raise AssertionError("calibration window never completed")


def neutral(**kw: object) -> Scenario:
    return Scenario("cal", 2600, **kw)  # type: ignore[arg-type]


def test_successful_calibration_geometry(neutral_calibration: Calibration) -> None:
    c = neutral_calibration
    assert c.success and c.failure_reason is None and c.warnings == ()
    cam, body = CameraModel(), BodyModel()
    expected_frac = 2 * body.shoulder_half_width * cam.focal_px / cam.distance_m / cam.width
    assert c.shoulder_width_frac == pytest.approx(expected_frac, rel=0.03)
    # Player-centric axes: +x = player's right, +y = up, +z = toward camera.
    assert c.left_wrist_guard[0] < -0.1 < 0.1 < c.right_wrist_guard[0]
    assert c.left_wrist_guard[2] > 0.3 and c.right_wrist_guard[2] > 0.3  # fists in front of the body
    assert c.face[1] > 0.4 and abs(c.face[0]) < 0.05  # face above the shoulder midpoint
    assert 40 < c.left_elbow_angle_deg < 90 and 40 < c.right_elbow_angle_deg < 90
    assert c.frames_valid == c.frames_total >= 60
    assert c.mean_brightness == pytest.approx(120.0)


def test_normalisation_origin_scale_and_axes(neutral_calibration: Calibration) -> None:
    raw = next(iter(generate_frames(Scenario("n", 100, seed=3))))
    nf = normalize_frame(raw, neutral_calibration)
    assert nf is not None
    mid = 0.5 * (nf.points[LM.LEFT_SHOULDER] + nf.points[LM.RIGHT_SHOULDER])
    assert np.allclose(mid, 0.0, atol=1e-9)
    assert nf.points[LM.LEFT_SHOULDER][0] == pytest.approx(-0.5, abs=0.03)  # player's left = -x
    assert nf.points[LM.RIGHT_SHOULDER][0] == pytest.approx(0.5, abs=0.03)
    assert nf.points[LM.NOSE][1] > 0.4  # up is +y
    assert np.linalg.norm(nf.torso_offset[:2]) < 0.05  # z is deliberately noisy in synthetic data


def test_torso_offset_sign_follows_players_side(neutral_calibration: Calibration) -> None:
    for direction, sign in (("right", 1.0), ("left", -1.0)):
        sc = Scenario("d", 1000, (Dodge(direction, 0, move_ms=200, hold_ms=600),), seed=2)  # type: ignore[arg-type]
        frames = list(generate_frames(sc))
        nf = normalize_frame(frames[15], neutral_calibration)  # ~500 ms: holding the dodge
        assert nf is not None
        assert sign * nf.torso_offset[0] > 0.4


def test_synthetic_frames_are_unmirrored_like_a_real_webcam() -> None:
    raw = next(iter(generate_frames(Scenario("n", 100))))
    lm = raw.landmarks
    assert lm is not None
    # MediaPipe LEFT_* = player's left, which is on the image's RIGHT when unmirrored.
    assert lm[LM.LEFT_SHOULDER, 0] > lm[LM.RIGHT_SHOULDER, 0]
    assert lm[LM.LEFT_WRIST, 0] > lm[LM.RIGHT_WRIST, 0]


@pytest.mark.parametrize(
    ("scenario", "reason"),
    [
        (neutral(brightness=20.0), CalibrationFailure.TOO_DARK),
        (neutral(brightness=245.0), CalibrationFailure.TOO_BRIGHT),
        (neutral(actions=(Occlusion(0, 3000, "arms"),)), CalibrationFailure.LOW_VISIBILITY),
        (neutral(actions=(Occlusion(0, 3000, "absent"),)), CalibrationFailure.LOW_VISIBILITY),
        (neutral(camera=CameraModel(distance_m=6.0)), CalibrationFailure.TOO_FAR),
        (
            neutral(actions=tuple(Dodge("left" if i % 2 else "right", 300 * i, 120, 0, 120) for i in range(9))),
            CalibrationFailure.TOO_MUCH_MOTION,
        ),
        (neutral(actions=(ArmsDown(0, 3000),)), CalibrationFailure.HANDS_NOT_IN_GUARD),
        (neutral(fps=5.0), CalibrationFailure.NOT_ENOUGH_FRAMES),
    ],
    ids=lambda v: v.value if isinstance(v, CalibrationFailure) else None,
)
def test_calibration_failures(scenario: Scenario, reason: CalibrationFailure) -> None:
    c = calibrate(scenario)
    assert not c.success
    assert c.failure_reason == reason.value
    assert c.message  # human readable


def test_too_close_detected() -> None:
    cfg = with_section(Config(), "calibration", max_shoulder_width_frac=0.15)
    c = calibrate(neutral(), cfg)
    assert c.failure_reason == CalibrationFailure.TOO_CLOSE.value


def test_warning_when_ready_stance_is_inside_guard_zone() -> None:
    body = BodyModel(ready_wrist=BodyModel().guard_wrist)
    c = calibrate(neutral(body=body))
    assert c.success
    assert any("guard zone" in w for w in c.warnings)


def test_missing_brightness_gives_warning_not_failure() -> None:
    frames = [dataclasses.replace(f, brightness=None) for f in generate_frames(neutral())]
    cfg = Config()
    cal = Calibrator(cfg.calibration, cfg.guard)
    res = None
    for f in frames:
        res = cal.add(f) or res
    assert res is not None and res.success
    assert any("brightness" in w.lower() for w in res.warnings)


def test_serialisation_round_trip(neutral_calibration: Calibration, tmp_path: Path) -> None:
    c = neutral_calibration
    assert Calibration.from_json(c.to_json()) == c
    p = tmp_path / "cal.json"
    c.save(p)
    assert Calibration.load(p) == c
    failed = calibrate(neutral(brightness=10.0))
    assert Calibration.from_json(failed.to_json()) == failed


def test_pipeline_retries_after_failed_calibration_then_announces_once() -> None:
    frames = list(generate_frames(Scenario("n", 9000, seed=4)))
    frames = [dataclasses.replace(f, brightness=15.0) if f.timestamp_ms < 2500 else f for f in frames]
    run = run_frames(frames)
    cal_events = run.events(EventType.CALIBRATED)
    assert len(cal_events) == 1
    assert cal_events[0].timestamp_ms > 2000 + Config().calibration.retry_delay_ms
    assert run.pipeline.calibration is not None and run.pipeline.calibration.success


def test_recalibrate_releases_guard_and_calibrates_again() -> None:
    from nexora_tracking.synthetic import Guard

    sc = Scenario("g", 5000, (Guard(3000, hold_ms=1800),), seed=5)
    run = run_scenario(sc)
    assert run.pipeline.classifier is not None and run.pipeline.classifier.guard.active
    out = run.pipeline.recalibrate()
    assert [d.event for d in out] == [EventType.GUARD_OFF]
    assert run.pipeline.calibration is None
    assert run.messages()[-1]["event"] == "GUARD_OFF"
