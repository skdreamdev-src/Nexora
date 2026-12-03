r"""Prepares the live recordings of capture_moves.ps1 for make_guide_video.py.

    MotionTracking\.venv\Scripts\python Documentation\Video\prepare_moves.py

1. Finds, for every recorded camera picture, which moment of the test film it shows (film.json).
2. Measures how far the game's picture is behind the camera's picture (the small figure in the
   game's lower right against the player's movement). The capture uses one clock for both windows;
   a difference other than the game's real delay would mean that the two files did not start
   together, and is reported.
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

import cv2
import numpy as np

HERE = Path(__file__).resolve().parent
FILM = Path(os.environ["TEMP"]) / "nexora_test_player" / "frames"
SIZE = (80, 60)
FIGURE = (1128, 560, 132, 84)  # x, y, w, h of the figure inside its frame in the game


def small(path: Path, flip: bool) -> np.ndarray:
    im = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
    if flip:
        im = im[:, ::-1]
    return cv2.resize(im, SIZE, interpolation=cv2.INTER_AREA).astype(np.float32)[6:]  # without the text line


def main() -> int:
    film = np.stack([small(p, True) for p in sorted(FILM.glob("*.jpg"))]).reshape(-1, SIZE[0] * (SIZE[1] - 6))
    n = len(film)
    f2 = (film ** 2).sum(1)
    ok = True
    for d in sorted((HERE / "Work").glob("move_*")):
        cams = sorted((d / "cam").glob("*.jpg"))
        games = sorted((d / "game").glob("*.jpg"))
        if not cams or not games:
            continue
        idx, prev = [], None
        for p in cams:
            x = small(p, False).reshape(-1)
            cost = np.sqrt(np.maximum(f2 - 2 * film @ x + (x @ x), 0) / x.size)
            if prev is not None:  # the film runs on by about one picture
                step = (np.arange(n) - prev + n // 2) % n - n // 2
                cost = cost + 0.04 * np.minimum(np.abs(step - 1), 60)
            prev = int(np.argmin(cost))
            idx.append(prev)
        (d / "film.json").write_text(json.dumps([round(i / 30.0, 3) for i in idx]))
        # Movement in the camera picture and in the game's small figure.
        m = min(len(cams), len(games))
        x, y, w, h = FIGURE
        cm, gm, pc, pg = [], [], None, None
        for a, b in zip(cams[:m], games[:m]):
            c = small(a, False)
            g = cv2.imread(str(b), cv2.IMREAD_GRAYSCALE)[y:y + h, x:x + w].astype(np.float32)
            g = (g > 120).astype(np.float32)
            cm.append(0.0 if pc is None else float(np.abs(c - pc).mean()))
            gm.append(0.0 if pg is None else float(np.abs(g - pg).mean()))
            pc, pg = c, g
        cm, gm = np.array(cm), np.array(gm)
        cm, gm = (cm - cm.mean()) / (cm.std() + 1e-6), (gm - gm.mean()) / (gm.std() + 1e-6)
        ker = np.ones(5) / 5
        cm, gm = np.convolve(cm, ker, "same"), np.convolve(gm, ker, "same")
        best = max(range(-20, 21), key=lambda k: float((cm[20:m - 20] * gm[20 + k:m - 20 + k]).mean()))
        corr = float((cm[20:m - 20] * gm[20 + best:m - 20 + best]).mean())
        good = -2 <= best <= 6
        ok = ok and (good or d.name == "move_menus")
        print(f"{d.name}: {m} frames, film {idx[0] / 30:.1f} s ... {idx[-1] / 30:.1f} s, game behind camera {best} frames ({best * 33} ms), correlation {corr:.2f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
