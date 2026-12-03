"""Typed configuration loaded from ``config/default.toml`` (or a ``.json`` file).

Every threshold used by calibration, smoothing and classification lives here.
The dataclass defaults are the documented defaults and are kept identical to
``config/default.toml`` (a test enforces this). Unknown keys are rejected so a
typo in a config file fails loudly instead of being silently ignored.

Units: distances are in **shoulder widths** (sw) of the calibrated player,
velocities in sw per second, times in milliseconds, angles in degrees.
"""

from __future__ import annotations

import dataclasses
import json
import tomllib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, TypeVar

PACKAGE_ROOT = Path(__file__).resolve().parent
PROJECT_ROOT = PACKAGE_ROOT.parent.parent  # MotionTracking/
DEFAULT_CONFIG_PATH = PROJECT_ROOT / "config" / "default.toml"


class ConfigError(ValueError):
    pass


@dataclass(frozen=True, slots=True)
class TransportConfig:
    host: str = "127.0.0.1"
    port: int = 47777
    heartbeat_interval_ms: int = 500
    max_messages_per_second: int = 60


@dataclass(frozen=True, slots=True)
class EventsConfig:
    min_confidence: float = 0.6


@dataclass(frozen=True, slots=True)
class CameraConfig:
    index: int = -1
    width: int = 640
    height: int = 480
    fps: int = 30
    backend: str = "auto"
    mirrored_input: bool = False
    reconnect_interval_ms: int = 2000
    frame_timeout_ms: int = 500
    model_path: str = "models/pose_landmarker_full.task"
    fallback_model_path: str = "models/pose_landmarker_lite.task"
    slow_pose_ms: float = 85.0
    min_pose_detection_confidence: float = 0.5
    min_pose_presence_confidence: float = 0.5
    min_tracking_confidence: float = 0.5


@dataclass(frozen=True, slots=True)
class SmoothingConfig:
    min_cutoff_hz: float = 1.5
    beta: float = 0.6
    d_cutoff_hz: float = 4.0
    max_speed: float = 40.0
    max_outlier_frames: int = 2


@dataclass(frozen=True, slots=True)
class CalibrationConfig:
    duration_ms: int = 2000
    min_frames: int = 20
    min_valid_ratio: float = 0.8
    min_visibility: float = 0.6
    min_brightness: float = 40.0
    max_brightness: float = 220.0
    min_shoulder_width_frac: float = 0.08
    max_shoulder_width_frac: float = 0.6
    max_torso_motion: float = 0.15
    max_wrist_motion: float = 0.3
    max_guard_elbow_angle_deg: float = 140.0
    min_wrist_height: float = -0.9
    retry_delay_ms: int = 1500


@dataclass(frozen=True, slots=True)
class TrackingConfig:
    lost_visibility: float = 0.5
    restore_visibility: float = 0.65
    lost_after_ms: int = 300
    restore_after_ms: int = 300
    max_gap_ms: int = 250


@dataclass(frozen=True, slots=True)
class PunchConfig:
    cooldown_ms: int = 250
    min_visibility: float = 0.5
    velocity_window_ms: int = 70
    start_velocity: float = 1.5
    end_velocity: float = 0.5
    min_velocity: float = 2.0
    full_velocity: float = 6.0
    elbow_open_min_deg: float = 15.0
    elbow_open_full_deg: float = 60.0
    displacement_min: float = 0.25
    displacement_full: float = 0.8
    min_forward_displacement: float = 0.2
    weight_velocity: float = 0.4
    weight_elbow: float = 0.3
    weight_displacement: float = 0.3
    min_stroke_ms: int = 50
    max_stroke_ms: int = 450
    early_trigger_confidence: float = 0.8


@dataclass(frozen=True, slots=True)
class GuardConfig:
    hold_ms: int = 200
    release_ms: int = 100
    zone_center_offset_y: float = -0.1
    zone_radius_x: float = 0.6
    zone_radius_y: float = 0.4
    exit_scale: float = 1.25
    max_forward: float = 0.45
    min_visibility: float = 0.5


@dataclass(frozen=True, slots=True)
class DodgeConfig:
    enabled: bool = True
    threshold: float = 0.35
    full_shift: float = 0.5
    rearm_threshold: float = 0.2
    cooldown_ms: int = 600
    baseline_tau_ms: int = 1500
    min_visibility: float = 0.5


@dataclass(frozen=True, slots=True)
class LiveConfig:
    upper_arm_sw: float = 0.55
    forearm_sw: float = 0.5
    world_depth_weight: float = 0.15
    smooth_cutoff_hz: float = 2.5
    smooth_beta: float = 2.0
    person_visibility: float = 0.5
    arm_visibility: float = 0.35
    arm_hold_ms: int = 500
    found_after_ms: int = 250
    lost_after_ms: int = 600
    dark_level: float = 28.0
    too_close: float = 0.6
    too_far: float = 0.07
    punch_window_ms: int = 320
    punch_reach: float = 0.66
    punch_rise: float = 0.18
    punch_bent: float = 0.74
    punch_lead: float = 0.04
    punch_rearm: float = 0.14
    punch_cooldown_ms: int = 260
    max_arm_speed: float = 14.0
    cross_lock_ms: int = 220
    hook_travel: float = 0.4
    hook_speed: float = 2.4
    guard_x: float = 0.8
    guard_up: float = 0.75
    guard_down: float = 0.6
    guard_hold_ms: int = 120
    guard_release_ms: int = 450
    slip_shift: float = 0.38
    slip_rearm: float = 0.2
    slip_cooldown_ms: int = 600


@dataclass(frozen=True, slots=True)
class Config:
    transport: TransportConfig = field(default_factory=TransportConfig)
    events: EventsConfig = field(default_factory=EventsConfig)
    camera: CameraConfig = field(default_factory=CameraConfig)
    smoothing: SmoothingConfig = field(default_factory=SmoothingConfig)
    calibration: CalibrationConfig = field(default_factory=CalibrationConfig)
    tracking: TrackingConfig = field(default_factory=TrackingConfig)
    punch: PunchConfig = field(default_factory=PunchConfig)
    guard: GuardConfig = field(default_factory=GuardConfig)
    dodge: DodgeConfig = field(default_factory=DodgeConfig)
    live: LiveConfig = field(default_factory=LiveConfig)

    def validate(self) -> Config:
        _check(0 < self.transport.port < 65536, "transport.port must be 1..65535")
        _check(self.transport.heartbeat_interval_ms > 0, "transport.heartbeat_interval_ms must be > 0")
        _check(self.transport.max_messages_per_second > 0, "transport.max_messages_per_second must be > 0")
        _check(0.0 <= self.events.min_confidence <= 1.0, "events.min_confidence must be in [0,1]")
        _check(self.camera.backend in {"auto", "dshow", "msmf", "any"}, "camera.backend must be auto|dshow|msmf|any")
        _check(self.smoothing.min_cutoff_hz > 0 and self.smoothing.d_cutoff_hz > 0, "smoothing cutoffs must be > 0")
        _check(self.smoothing.beta >= 0, "smoothing.beta must be >= 0")
        c = self.calibration
        _check(c.duration_ms > 0 and c.min_frames > 0, "calibration duration/min_frames must be > 0")
        _check(0 < c.min_valid_ratio <= 1, "calibration.min_valid_ratio must be in (0,1]")
        _check(c.min_brightness < c.max_brightness, "calibration brightness range is empty")
        _check(c.min_shoulder_width_frac < c.max_shoulder_width_frac, "calibration shoulder range is empty")
        t = self.tracking
        _check(t.lost_visibility <= t.restore_visibility, "tracking.lost_visibility must be <= restore_visibility")
        p = self.punch
        _check(p.cooldown_ms >= 0, "punch.cooldown_ms must be >= 0")
        _check(p.end_velocity < p.start_velocity, "punch.end_velocity must be < start_velocity")
        _check(p.min_velocity < p.full_velocity, "punch.min_velocity must be < full_velocity")
        _check(p.elbow_open_min_deg < p.elbow_open_full_deg, "punch elbow range is empty")
        _check(p.displacement_min < p.displacement_full, "punch displacement range is empty")
        w = p.weight_velocity + p.weight_elbow + p.weight_displacement
        _check(abs(w - 1.0) < 1e-6, f"punch weights must sum to 1.0 (got {w})")
        _check(p.min_stroke_ms < p.max_stroke_ms, "punch.min_stroke_ms must be < max_stroke_ms")
        g = self.guard
        _check(g.zone_radius_x > 0 and g.zone_radius_y > 0, "guard zone radii must be > 0")
        _check(g.exit_scale >= 1.0, "guard.exit_scale must be >= 1 (hysteresis)")
        d = self.dodge
        _check(d.rearm_threshold < d.threshold, "dodge.rearm_threshold must be < threshold")
        _check(d.full_shift > 0, "dodge.full_shift must be > 0")
        _check(d.cooldown_ms >= 0, "dodge.cooldown_ms must be >= 0")
        v = self.live
        _check(0 < v.upper_arm_sw < 1.1 and 0 < v.forearm_sw < 1.1, "live arm proportions must be in (0, 1.1)")
        _check(0 <= v.world_depth_weight <= 1, "live.world_depth_weight must be in [0,1]")
        _check(v.slip_rearm < v.slip_shift, "live.slip_rearm must be < slip_shift")
        _check(v.too_far < v.too_close, "live.too_far must be < too_close")
        _check(self.camera.index >= -1, "camera.index must be -1 (automatic) or a camera number")
        return self

    def with_transport(self, host: str | None = None, port: int | None = None) -> Config:
        t = dataclasses.replace(
            self.transport,
            host=self.transport.host if host is None else host,
            port=self.transport.port if port is None else port,
        )
        return dataclasses.replace(self, transport=t).validate()


def _check(cond: bool, msg: str) -> None:
    if not cond:
        raise ConfigError(msg)


T = TypeVar("T")


def _build_section(cls: type[T], name: str, raw: Any) -> T:
    if not isinstance(raw, dict):
        raise ConfigError(f"[{name}] must be a table")
    fields = {f.name: f for f in dataclasses.fields(cls)}  # type: ignore[arg-type]
    unknown = set(raw) - set(fields)
    if unknown:
        raise ConfigError(f"unknown key(s) in [{name}]: {', '.join(sorted(unknown))}")
    kwargs: dict[str, Any] = {}
    for key, value in raw.items():
        default = fields[key].default
        kwargs[key] = _coerce(f"{name}.{key}", default, value)
    return cls(**kwargs)


def _coerce(path: str, default: Any, value: Any) -> Any:
    if isinstance(default, bool):
        if not isinstance(value, bool):
            raise ConfigError(f"{path} must be a boolean")
        return value
    if isinstance(default, int):
        if isinstance(value, bool) or not isinstance(value, int):
            raise ConfigError(f"{path} must be an integer")
        return value
    if isinstance(default, float):
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            raise ConfigError(f"{path} must be a number")
        return float(value)
    if isinstance(default, str):
        if not isinstance(value, str):
            raise ConfigError(f"{path} must be a string")
        return value
    raise ConfigError(f"{path}: unsupported type")  # pragma: no cover


def config_from_dict(raw: dict[str, Any]) -> Config:
    sections = {f.name: f for f in dataclasses.fields(Config)}
    unknown = set(raw) - set(sections)
    if unknown:
        raise ConfigError(f"unknown config section(s): {', '.join(sorted(unknown))}")
    kwargs: dict[str, Any] = {}
    for name, value in raw.items():
        section_cls = type(sections[name].default_factory())  # type: ignore[misc]
        kwargs[name] = _build_section(section_cls, name, value)
    return Config(**kwargs).validate()


def load_config(path: str | Path | None = None) -> Config:
    """Load a ``.toml`` or ``.json`` config; ``None`` loads ``config/default.toml``."""
    p = Path(path) if path is not None else DEFAULT_CONFIG_PATH
    if not p.is_file():
        raise ConfigError(f"config file not found: {p}")
    if p.suffix.lower() == ".json":
        raw = json.loads(p.read_text(encoding="utf-8"))
    elif p.suffix.lower() == ".toml":
        with p.open("rb") as fh:
            raw = tomllib.load(fh)
    else:
        raise ConfigError(f"unsupported config format {p.suffix!r} (use .toml or .json)")
    if not isinstance(raw, dict):
        raise ConfigError("config root must be a table/object")
    return config_from_dict(raw)


def resolve_project_path(path: str) -> Path:
    """Resolve a config path relative to the MotionTracking/ folder."""
    p = Path(path)
    return p if p.is_absolute() else PROJECT_ROOT / p
