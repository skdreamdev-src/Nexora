"""Command line interface: ``python -m nexora_tracking {run,synthetic,listen}``."""

from __future__ import annotations

import argparse
import logging
import sys
from collections.abc import Sequence
from pathlib import Path

from .config import Config, ConfigError, load_config, resolve_project_path
from .protocol import EventType, TrackingMessage

log = logging.getLogger("nexora_tracking")


def _common(p: argparse.ArgumentParser) -> None:
    p.add_argument("--log-level", default="INFO", choices=["DEBUG", "INFO", "WARNING", "ERROR"])


def _transport_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("--host", default=None, help="receiver host (default from config: 127.0.0.1)")
    p.add_argument("--port", type=int, default=None, help="receiver UDP port (default from config: 47777)")
    p.add_argument("--config", type=Path, default=None, help="config file (.toml/.json); default config/default.toml")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="python -m nexora_tracking",
        description="Nexora webcam motion tracking service (Tracking Event Protocol v1 over UDP).",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    run = sub.add_parser("run", help="live webcam tracking")
    _common(run)
    _transport_args(run)
    run.add_argument("--camera", type=int, default=None, help="camera index (default from config: 0)")
    run.add_argument("--preview", action="store_true", help="show mirrored debug preview window")
    run.add_argument("--model", type=Path, default=None, help="PoseLandmarker .task model path")
    run.add_argument("--calibrated", action="store_true", help="the older calibrated detector (events only; arms are not followed)")
    run.add_argument("--video", type=Path, default=None, help="a video file or a folder of pictures instead of the camera (tests)")
    run.add_argument("--video-fps", type=float, default=0.0, help="with --video: pictures per second (default: the file's own, or 30)")
    run.add_argument("--video-once", action="store_true", help="with --video: stop at the end instead of looping")
    run.add_argument("--save-calibration", type=Path, default=None, help="write the calibration JSON here")
    run.add_argument("--duration", type=float, default=None, help="exit cleanly after N seconds (smoke tests)")

    syn = sub.add_parser("synthetic", help="stream events from synthetic landmarks through the real classifier")
    _common(syn)
    _transport_args(syn)
    syn.add_argument("--scenario", default="demo", choices=["demo", "punches", "guard", "dodge", "stress"])
    syn.add_argument("--loop", action="store_true", help="repeat the scenario until Ctrl+C")
    syn.add_argument("--iterations", type=int, default=None, help="with --loop: stop after N iterations")
    syn.add_argument("--fast", action="store_true", help="simulated clock: run as fast as possible (no real-time pacing)")
    syn.add_argument("--seed", type=int, default=0, help="noise seed")
    syn.add_argument("--quiet", action="store_true", help="only print the summary")

    lis = sub.add_parser("listen", help="debug receiver: print and validate incoming datagrams")
    _common(lis)
    lis.add_argument("--host", default="127.0.0.1")
    lis.add_argument("--port", type=int, default=47777)
    lis.add_argument("--count", type=int, default=None, help="exit after N datagrams")
    lis.add_argument("--duration", type=float, default=None, help="exit after N seconds")
    lis.add_argument("--no-heartbeats", action="store_true", help="do not print accepted heartbeats")
    return parser


def _load(args: argparse.Namespace) -> Config:
    cfg = load_config(args.config)
    return cfg.with_transport(args.host, args.port)


def _print_message(msg: TrackingMessage) -> None:
    if msg.event is EventType.HEARTBEAT:
        return
    lat = "" if msg.capture_latency_ms is None else f" latency={msg.capture_latency_ms}ms"
    print(f"sent seq={msg.seq:<5} t={msg.timestamp_ms:<7} {msg.event.value:<17} conf={msg.confidence:.3f}{lat}", flush=True)


def cmd_synthetic(args: argparse.Namespace) -> int:
    from .runner import run_synthetic
    from .synthetic import SCENARIOS
    from .clock import MonotonicClock
    from .transport import UdpSender

    cfg = _load(args)
    if args.fast and args.loop and args.iterations is None:
        print("--fast --loop needs --iterations N", file=sys.stderr)
        return 2
    clock = MonotonicClock()
    sender = UdpSender(cfg.transport.host, cfg.transport.port, clock)
    factory = SCENARIOS[args.scenario]
    sc = factory(args.seed)
    print(
        f"Synthetic scenario '{sc.name}': {sc.description} (~{sc.duration_ms / 1000:.0f} s"
        f"{', looping' if args.loop else ''}) -> udp://{sender.address[0]}:{sender.address[1]}",
        flush=True,
    )
    try:
        result = run_synthetic(
            factory,
            cfg,
            sender,
            realtime=not args.fast,
            loop=args.loop,
            max_iterations=args.iterations,
            seed=args.seed,
            on_message=None if args.quiet else _print_message,
            clock=None if args.fast else clock,
        )
    except KeyboardInterrupt:
        print("stopped", flush=True)
        return 0
    finally:
        sender.close()
    st = result.stats
    assert st is not None
    print(
        f"done: session={result.session_id} sent={st.sent} heartbeats={st.heartbeats} "
        f"send_failed={st.send_failed} dropped_low_conf={st.dropped_low_confidence} "
        f"dropped_rate={st.dropped_rate_limit} by_event={st.by_event}",
        flush=True,
    )
    return 0


def cmd_run(args: argparse.Namespace) -> int:
    cfg = _load(args)
    if not args.calibrated:
        from .live_capture import run_live_follow

        models = [args.model] if args.model is not None else [resolve_project_path(m) for m in (cfg.camera.model_path, cfg.camera.fallback_model_path)]
        return run_live_follow(
            cfg,
            camera_index=args.camera,
            models=models,
            video=args.video,
            video_fps=args.video_fps,
            video_once=args.video_once,
            preview=args.preview,
            duration_s=args.duration,
        )
    from .capture import run_live

    model = args.model if args.model is not None else resolve_project_path(cfg.camera.model_path)
    return run_live(
        cfg,
        camera_index=args.camera if args.camera is not None else max(0, cfg.camera.index),
        preview=args.preview,
        model_path=model,
        save_calibration=args.save_calibration,
        duration_s=args.duration,
    )


def cmd_listen(args: argparse.Namespace) -> int:
    from .listener import run_listener

    stats = run_listener(
        args.host, args.port, count=args.count, duration_s=args.duration, show_heartbeats=not args.no_heartbeats
    )
    return 0 if stats.rejected == 0 else 1


def main(argv: Sequence[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    logging.basicConfig(
        level=getattr(logging, args.log_level),
        format="%(asctime)s %(levelname)-7s %(name)s: %(message)s",
    )
    try:
        if args.command == "run":
            return cmd_run(args)
        if args.command == "synthetic":
            return cmd_synthetic(args)
        if args.command == "listen":
            return cmd_listen(args)
    except ConfigError as exc:
        log.error("Configuration error: %s", exc)
        return 2
    except OSError as exc:
        log.error("%s", exc)
        return 2
    return 2  # pragma: no cover
