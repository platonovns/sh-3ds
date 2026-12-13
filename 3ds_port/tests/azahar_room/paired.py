"""Closest stationarity pairs. Camera and player are both measured before capture."""

from pathlib import Path
from itertools import product
import sys, json, csv
from compare import metrics


def load(p, mode):
    m = json.loads((p / "results.json").read_text())
    windows = None
    if m["mode"] == 8:
        raw = next(p.glob("AB_*.txt")).read_text().splitlines()
        start = next(i for i, s in enumerate(raw) if s.startswith("frame,window,"))
        windows = [int(row["mode"]) for row in csv.DictReader(raw[start : raw.index("csv_end")])]
    shots = []
    for r in map(json.loads, (p / "telemetry.jsonl").read_text().splitlines()):
        if "shot" not in r or "camera" not in r or r.get("poll", 0) < 30:
            continue
        if windows is not None:
            if not r["shot"].startswith("ab-"):
                continue
            begin, end = r["ab_n"] - 1, r["ab_after"]
            if begin < 0 or end >= len(windows) or set(windows[begin:end]) != {windows[begin]}:
                continue
            if mode >= 0 and windows[begin] != mode:
                continue
        elif mode >= 0 and r["room_flags"] != mode:
            continue
        if not (p / (r["shot"] + ".png")).exists():
            continue
        shots.append(r)
    return m, shots


def pose(r):
    return [r[k] for k in ("player_x", "player_z", "player_yaw")] + r["camera"]


def compare(a, b, x=-1, y=-1):
    m, l = load(a, x)
    n, r = load(b, y)
    assert m["emu"] == n["emu"] and m["card"] == n["card"]
    pairs = []
    for p, q in product(l, r):
        if any(p[k] != q[k] for k in ("map", "room", "flash", "toggle")):
            continue
        delta = tuple(abs(x - y) for x, y in zip(pose(p), pose(q)))
        # Rank nearby XY-views, resolving ties by smaller yaw delta.
        score = sum(w * d for w, d in zip((1, 1, 16, 1, 1, 1, 40, 40, 40), delta))
        pairs.append(
            (
                score,
                delta,
                p["shot"],
                q["shot"],
                p["camera"] == p.get("camera_after"),
                q["camera"] == q.get("camera_after"),
            )
        )
    for score, d, s, t, a0, b0 in sorted(pairs)[:4]:
        print(s, t, d, "stable", a0, b0, metrics(a / (s + ".png"), b / (t + ".png")))


if __name__ == "__main__":
    compare(Path(sys.argv[1]), Path(sys.argv[2]), *map(int, sys.argv[3:]))
