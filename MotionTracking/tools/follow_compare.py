"""Compares the gloves the game drew with where the player's hands truly were (Scripts/run_follow_test.ps1).

The test player's true joint positions (truth.json) are turned into the glove positions the game
should draw (the same mapping as FNexoraPlayerArms::MapArm); each logged game frame is matched with
the moment of the film it belongs to. Reported: how closely the drawn gloves follow (correlation of
their left/right and up/down movement, median distance) and how far behind they are (the time shift
that fits best: picture taken -> glove drawn).
"""
import argparse
import csv
import json
import math
import re
import sys

import numpy as np

# Keep in step with NexoraPlayerArms.cpp.
SHOULDER = np.array([22.0, 18.0, -33.0])
UPPER, FORE, WRIST = 31.0, 27.0, 11.0
MAX_YAW, MAX_UP, MAX_DOWN = 36.0, 22.0, 25.0
NEAREST, SPREAD = 50.0, 8.0


def soft(a, lim):
    knee = 0.7 * lim
    m = abs(a)
    return a if m <= knee else math.copysign(knee + (lim - knee) * math.tanh((m - knee) / (lim - knee)), a)


def keep_in_view(p, side):
    x, y, z = max(p[0], 12.0), p[1], p[2]
    d = min(92.0, max(NEAREST, math.sqrt(x * x + y * y + z * z)))
    yaw = math.radians(soft(math.degrees(math.atan2(y, x)), MAX_YAW))
    pitch = math.degrees(math.atan2(z, math.hypot(x, y)))
    pitch = math.radians(soft(pitch, MAX_UP if pitch >= 0 else MAX_DOWN))
    out = np.array([math.cos(pitch) * math.cos(yaw), math.cos(pitch) * math.sin(yaw), math.sin(pitch)]) * d
    k = min(1.0, max(0.0, (out[0] - 52.0) / 22.0))
    out[1] += (-1 if side == "l" else 1) * SPREAD * (1 - k * k * (3 - 2 * k))
    return out


def unit(v):
    return v / max(1e-9, np.linalg.norm(v))


def expected(frame, side):
    s, e, w = (np.array(frame[f"{k}_{side}"]) for k in ("shoulder", "elbow", "wrist"))

    def to_game(v):  # x right, y up, z to the camera -> X ahead, Y right, Z up
        return np.array([v[2], v[0], v[1]])

    sh = SHOULDER * np.array([1, -1 if side == "l" else 1, 1])
    return keep_in_view(sh + to_game(unit(e - s)) * UPPER + to_game(unit(w - e)) * (FORE + WRIST), side)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--truth", required=True)
    ap.add_argument("--pose-log", required=True)
    ap.add_argument("--tracker-log", required=True)
    ap.add_argument("--name", default="")
    a = ap.parse_args()
    truth = json.load(open(a.truth, encoding="utf-8"))
    frames, fps = truth["frames"], truth["fps"]
    exp = {s: np.array([expected(f, s) for f in frames]) for s in "lr"}
    start = int(re.search(r"VIDEO start t=(\d+)", open(a.tracker_log, encoding="utf-8", errors="replace").read()).group(1))
    rows = []
    for r in csv.reader(open(a.pose_log, encoding="ascii")):
        try:
            rows.append([float(x) for x in r])
        except ValueError:
            pass
    rows = [r for r in rows if len(r) == 14]
    log = np.array(rows)
    if len(log) < 100:
        print(f"FOLLOW_REPORT {a.name} FAIL: only {len(log)} frames logged")
        return 1
    # columns: now, seq, sender_ms, age_ms, liveL, Lx,Ly,Lz, lat_ms, liveR, Rx,Ry,Rz, fps
    film_ms = log[:, 2] + log[:, 3] - start  # where the film is when this game frame was drawn
    total = len(frames) * 1000.0 / fps
    live = (log[:, 4] > 0.99) & (log[:, 9] > 0.99)
    drawn = {"l": log[:, 5:8], "r": log[:, 10:13]}

    def at(side, ms):
        i = np.mod(ms, total) * fps / 1000.0
        i0 = np.clip(i.astype(int), 0, len(frames) - 1)
        i1 = np.minimum(i0 + 1, len(frames) - 1)
        k = (i - i0)[:, None]
        return exp[side][i0] * (1 - k) + exp[side][i1] * k

    best = None
    for shift in range(0, 420, 10):
        err = np.median(np.concatenate([np.linalg.norm(drawn[s][live] - at(s, film_ms[live] - shift), axis=1) for s in "lr"]))
        if best is None or err < best[0]:
            best = (err, shift)
    err, shift = best
    corr = {}
    for axis, name in ((1, "sideways"), (2, "up_down"), (0, "reach")):
        corr[name] = float(np.mean([np.corrcoef(drawn[s][live, axis], at(s, film_ms[live] - shift)[:, axis])[0, 1] for s in "lr"]))
    ok = corr["sideways"] > 0.75 and corr["up_down"] > 0.75 and corr["reach"] > 0.6 and shift <= 250 and live.mean() > 0.8
    print(
        f"FOLLOW_REPORT {a.name} {'PASS' if ok else 'FAIL'} frames={len(log)} live={live.mean():.2f} delay_ms={shift} glove_error_cm={err:.1f} "
        f"correlation sideways={corr['sideways']:.2f} up_down={corr['up_down']:.2f} reach={corr['reach']:.2f}"
    )
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
