"""Pair screenshots only when AB frame and camera metadata meet explicit criteria."""

import csv, json, statistics, sys
from pathlib import Path
from itertools import product
from compare import metrics


def load(p):
    s = next(p.glob("AB_*.txt")).read_text().splitlines()
    assert s[-1] == "complete=1"
    i = next(i for i, v in enumerate(s) if v.startswith("frame,window,"))
    rows = [
        {k: int(v) for k, v in entry.items()} for entry in csv.DictReader(s[i : s.index("csv_end")])
    ]
    manifest = json.loads((p / "results.json").read_text())
    shots = {}
    for row in map(json.loads, (p / "telemetry.jsonl").read_text().splitlines()):
        if not row.get("shot", "").startswith("ab-"):
            continue
        f = row["ab_n"] - 1
        if f < 0 or f >= len(rows) or row["ab_after"] >= len(rows):
            continue
        if any(s["mode"] != rows[f]["mode"] or s["requested_active"] != row["room_flags"] for s in rows[f : row["ab_after"]]):
            continue
        if not (p / (row["shot"] + ".png")).is_file():
            continue
        shots[f] = (p / (row["shot"] + ".png"), row["ab_after"] - row["ab_n"])
    return manifest, rows, shots


def cam(row):
    return tuple(row[k] for k in ("cx", "cy", "cz", "rx", "ry", "rz"))


def same(a, b):
    return all(a[k] == b[k] for k in ("map", "room", "x", "z", "yaw", "flash", "enemies"))


def main(a, b, base=0, test=7):
    m1, t1, s1 = load(a)
    m2, t2, s2 = load(b)
    assert m1["card"] == m2["card"] and m1["emu"] == m2["emu"]
    matched = [(r, s) for r, s in zip(t1, t2) if same(r, s) and r["mode"] == s["mode"]]
    if a != b:
        print(
            "same frame/mode/player",
            len(matched),
            "same camera",
            sum(cam(r) == cam(s) for r, s in matched),
        )
        if matched:
            print(
                "camera median absolute deltas",
                [
                    statistics.median(abs(cam(r)[i] - cam(s)[i]) for r, s in matched)
                    for i in range(6)
                ],
            )
    pairs = []
    for i, j in product(s1, s2):
        x, y = t1[i], t2[j]
        if x["mode"] != base or y["mode"] != test or not same(x, y):
            continue
        diff = tuple(abs(q - r) for q, r in zip(cam(x), cam(y)))
        pairs.append((sum(diff[:3]) + sum(diff[3:]) * 70, diff, i, j))
    for d, delta, i, j in sorted(pairs)[:4]:
        print(i, j, delta, "RPC progress", s1[i][1], s2[j][1], metrics(s1[i][0], s2[j][0]))


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]), *map(int, sys.argv[3:]))
