from __future__ import annotations

import numpy as np
import pytest

from nexora_tracking.config import SmoothingConfig
from nexora_tracking.filters import LandmarkSmoother, OneEuroFilter, OutlierGate
from nexora_tracking.landmarks import NormalizedFrame

DT = 33  # ms, ~30 fps


def _run(f: OneEuroFilter, xs: np.ndarray) -> np.ndarray:
    return np.array([f(np.array([x]), i * DT)[0] for i, x in enumerate(xs)])


def test_constant_signal_passes_unchanged() -> None:
    f = OneEuroFilter()
    out = _run(f, np.full(100, 0.37))
    assert np.allclose(out, 0.37)


def test_jitter_is_reduced_at_rest() -> None:
    rng = np.random.default_rng(0)
    noisy = 0.5 + rng.normal(0, 0.02, 600)
    out = _run(OneEuroFilter(min_cutoff_hz=1.5, beta=0.6, d_cutoff_hz=4.0), noisy)
    assert np.std(out[30:]) < 0.4 * np.std(noisy[30:])


def test_fast_movement_has_low_lag_and_beta_matters() -> None:
    # 1 shoulder width step: the adaptive filter should reach 90 % far faster
    # than a fixed low-cutoff filter (beta = 0).
    xs = np.concatenate([np.zeros(30), np.ones(30)])

    def settle_ms(beta: float) -> int:
        out = _run(OneEuroFilter(min_cutoff_hz=1.5, beta=beta, d_cutoff_hz=4.0), xs)
        idx = int(np.argmax(out[30:] >= 0.9))
        assert out[30 + idx] >= 0.9
        return idx * DT

    adaptive, fixed = settle_ms(0.6), settle_ms(0.0)
    assert adaptive <= 100
    assert fixed > 2 * adaptive


def test_fast_ramp_tracking_error_small() -> None:
    # A punch-like ramp at 10 sw/s.
    t = np.arange(40) * DT / 1000.0
    xs = np.clip((t - 0.5) * 10.0, 0, 3.0)
    out = _run(OneEuroFilter(), xs)
    ramp = (t > 0.6) & (t < 0.75)
    assert np.max(np.abs(out[ramp] - xs[ramp])) < 0.6
    assert abs(out[-1] - xs[-1]) < 0.05  # settles after the move


def test_duplicate_timestamp_returns_previous_estimate() -> None:
    f = OneEuroFilter()
    f(np.array([1.0]), 0)
    a = f(np.array([2.0]), 33)
    b = f(np.array([100.0]), 33)
    assert np.allclose(a, b)


def test_reset_passes_next_sample_through() -> None:
    f = OneEuroFilter()
    f(np.array([1.0]), 0)
    f.reset()
    assert np.allclose(f(np.array([5.0]), 10), 5.0)


def test_vector_shape_preserved_and_cutoff_shared_per_point() -> None:
    f = OneEuroFilter(speed_axis=-1)
    x0 = np.zeros((33, 3))
    f(x0, 0)
    x1 = x0.copy()
    x1[15] = [0.0, 0.0, 1.0]  # only one landmark moves
    out = f(x1, 33)
    assert out.shape == (33, 3)
    assert np.allclose(out[np.arange(33) != 15], 0.0)
    assert 0.0 < out[15, 2] < 1.0


def test_invalid_parameters_rejected() -> None:
    with pytest.raises(ValueError):
        OneEuroFilter(min_cutoff_hz=0)
    with pytest.raises(ValueError):
        OneEuroFilter(beta=-1)


def test_outlier_gate_holds_single_frame_spike() -> None:
    g = OutlierGate(max_speed=40.0, max_frames=2)
    p = np.zeros((33, 3))
    g(p, 0)
    spike = p.copy()
    spike[16] = [0.0, 0.0, 3.0]  # 3 sw in 33 ms = 90 sw/s: implausible
    out = g(spike, 33)
    assert np.allclose(out[16], 0.0)
    assert np.allclose(g(p, 66)[16], 0.0)


def test_outlier_gate_accepts_persistent_relocation() -> None:
    g = OutlierGate(max_speed=40.0, max_frames=2)
    p = np.zeros((33, 3))
    g(p, 0)
    moved = p + np.array([3.0, 0.0, 0.0])
    outs = [g(moved, 33 * (i + 1))[0, 0] for i in range(4)]
    assert outs[:2] == [0.0, 0.0]
    assert outs[2] == 3.0  # accepted after max_frames


def test_landmark_smoother_preserves_structure() -> None:
    sm = LandmarkSmoother(SmoothingConfig())
    rng = np.random.default_rng(1)
    for i in range(10):
        f = NormalizedFrame(i * DT, rng.normal(size=(33, 3)) * 0.01, np.ones(33), np.zeros(3))
        out = sm(f)
    assert out.points.shape == (33, 3) and out.torso_offset.shape == (3,)
    assert out.timestamp_ms == 9 * DT
