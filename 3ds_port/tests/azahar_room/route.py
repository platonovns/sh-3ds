"""Compare observed movement and sound counters on the 24/4 > 24/6 route."""

from pathlib import Path
import sys, json, statistics, math
from itertools import groupby
from compare import metrics


def report(p):
    m = json.loads((p / "results.json").read_text())
    samples = [
        r for r in map(json.loads, (p / "telemetry.jsonl").read_text().splitlines()) if "poll" in r
    ]
    groups = []
    for k, g in groupby(samples, key=lambda r: r["room"]):
        rows = list(g)
        a, b = rows[0], rows[-1]
        groups.append(
            [
                k,
                len(rows),
                b["room_flags"],
                b["rendered"] - a["rendered"],
                b["nonzero"] - a["nonzero"],
                a["starved"],
                b["starved"],
                min(x["flash"] for x in rows),
            ]
        )
    print(
        p.name,
        "room/sample_count/flags/PCM_frames/active_samples/starves_start/starves_end/flash_min",
        groups,
    )
    if "pcm" in m:
        audio = m["pcm"]
        print(
            "consecutive blocks, peak, rms, silent_samples",
            audio["longest"],
            audio["peak"],
            round(math.sqrt(audio["energy"]), 1),
            audio["zero"],
        )
    if "masks" in m:
        print(
            "masks checked",
            len(m["masks"]),
            "multi-bit words",
            sum(u[k]["multi_bit"] for u in m["masks"] for k in ("slot0", "slot1")),
        )
    return m


def paired(p, q):
    a, b = report(p), report(q)
    assert a["emu"] == b["emu"] and a["card"] == b["card"]
    for sample, file in [
        ("crossed", "crossed.png"),
        ("returned", "returned.png"),
        ("final", "game.png"),
    ]:
        r, s = a[sample], b[sample]
        delta = tuple(abs(r[k] - s[k]) for k in ("player_x", "player_z", "player_yaw"))
        camera = tuple(abs(i - j) for i, j in zip(r["camera"], s["camera"]))
        print(sample, "delta", delta, "camera_delta", camera, metrics(p / file, q / file))


if __name__ == "__main__":
    paired(*map(Path, sys.argv[1:]))
