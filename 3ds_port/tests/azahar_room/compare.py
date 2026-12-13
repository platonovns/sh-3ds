"""Compare paired Azahar screenshots from one test card at identical positions."""

import json
import sys
from pathlib import Path
import numpy as np
from PIL import Image


def metrics(x, y):
    a = np.asarray(Image.open(x).convert("RGB"), dtype=np.float32)[:240]
    b = np.asarray(Image.open(y).convert("RGB"), dtype=np.float32)[:240]
    assert a.shape == b.shape == (240, 400, 3), (a.shape, b.shape)
    if max(a.mean(), b.mean()) < 2:
        return None
    d = np.abs(a - b)
    peak = d.max(axis=2)
    return {
        k: round(float(v), 3)
        for k, v in (
            ("ref", a.mean()),
            ("test", b.mean()),
            ("mae", d.mean()),
            ("rmse", np.sqrt(np.mean(d * d))),
            ("p95", np.percentile(peak, 95)),
            ("p99", np.percentile(peak, 99)),
            ("gt8_pct", 100 * np.mean(peak > 8)),
            ("gt32_pct", 100 * np.mean(peak > 32)),
            ("gt64_pct", 100 * np.mean(peak > 64)),
        )
    }


def compare(a, b):
    manifests = [json.loads((x / "results.json").read_text()) for x in (a, b)]
    assert manifests[0]["card"] == manifests[1]["card"], "Card mismatch"
    assert manifests[0]["emu"] == manifests[1]["emu"], "Emulator mismatch"
    tracks = []
    for folder in (a, b):
        track = [json.loads(s) for s in (folder / "telemetry.jsonl").read_text().splitlines()]
        tracks.append({r["shot"]: r for r in track if "shot" in r})
    for name, p in tracks[0].items():
        q = tracks[1].get(name)
        if q is None:
            continue
        if any(
            p[k] != q[k] for k in ("player_x", "player_z", "player_yaw", "map", "room", "toggle")
        ):
            continue
        diff = metrics(a / (name + ".png"), b / (name + ".png"))
        if diff is not None:
            print(name, p["poll"], q["poll"], diff)


if __name__ == "__main__":
    compare(*(Path(x) for x in sys.argv[1:]))
