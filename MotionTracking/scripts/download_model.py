"""Download the MediaPipe Pose Landmarker model into MotionTracking/models/ and verify it.

Usage (from MotionTracking/):
    .venv\\Scripts\\python scripts\\download_model.py            # lite (default, used by config)
    .venv\\Scripts\\python scripts\\download_model.py --variant full

Source: Google MediaPipe model storage, *versioned* URLs (".../float16/1/...")
so the bytes cannot change under us; the SHA-256 and size below were recorded
on 2026-11-30 and are cross-checked against the Hugging Face mirror
(litert-community/MediaPipe-PoseLandmarker-Lite) which lists the same hash.

License: Apache-2.0, per the "Model Card BlazePose GHUM 3D" (Google, 2021) as
referenced by the model card at
https://huggingface.co/litert-community/MediaPipe-PoseLandmarker-Lite .
Google's own MediaPipe Pose Landmarker documentation page does not state a
model license; re-check before shipping.

The tests never need this file.
"""

from __future__ import annotations

import argparse
import hashlib
import sys
import urllib.request
from dataclasses import dataclass
from pathlib import Path

MODELS_DIR = Path(__file__).resolve().parent.parent / "models"


@dataclass(frozen=True)
class ModelAsset:
    filename: str
    url: str
    sha256: str
    size: int


MODELS = {
    "lite": ModelAsset(
        "pose_landmarker_lite.task",
        "https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task",
        "59929e1d1ee95287735ddd833b19cf4ac46d29bc7afddbbf6753c459690d574a",
        5_777_746,
    ),
    "full": ModelAsset(
        "pose_landmarker_full.task",
        "https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_full/float16/1/pose_landmarker_full.task",
        "5134a3aad27a58b93da0088d431f366da362b44e3ccfbe3462b3827a839011b1",
        9_398_198,
    ),
}


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def download(asset: ModelAsset, dest_dir: Path, force: bool = False) -> Path:
    dest_dir.mkdir(parents=True, exist_ok=True)
    target = dest_dir / asset.filename
    if target.is_file() and not force:
        if sha256_of(target) == asset.sha256:
            print(f"{target} already present and verified.")
            return target
        print(f"{target} exists but its hash does not match; re-downloading.")
    part = target.with_suffix(target.suffix + ".part")
    print(f"Downloading {asset.url}")
    req = urllib.request.Request(asset.url, headers={"User-Agent": "nexora-tracking-model-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=60) as resp, part.open("wb") as out:
        total = 0
        while chunk := resp.read(1 << 16):
            out.write(chunk)
            total += len(chunk)
            if total > asset.size * 2:
                raise RuntimeError("download larger than expected; aborting")
    digest = sha256_of(part)
    size = part.stat().st_size
    if digest != asset.sha256 or size != asset.size:
        part.unlink(missing_ok=True)
        raise RuntimeError(
            f"verification failed for {asset.filename}: sha256 {digest} (expected {asset.sha256}), "
            f"size {size} (expected {asset.size})"
        )
    part.replace(target)
    print(f"Saved {target} ({size} bytes, sha256 {digest}) - verified.")
    return target


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--variant", choices=sorted(MODELS), default="lite")
    ap.add_argument("--dest", type=Path, default=MODELS_DIR)
    ap.add_argument("--force", action="store_true", help="re-download even if a verified file exists")
    args = ap.parse_args(argv)
    try:
        download(MODELS[args.variant], args.dest, args.force)
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
