"""Check Azahar side-by-side runs from run.py --stereo (Pillow, NumPy)."""
import argparse
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image


def pair(path):
    # Azahar scales the side-by-side screenshot to 800x960 at 2x.
    # Each native 400x240 top screen has two rows per displayed pixel.
    with Image.open(path) as image:
        if image.size != (800, 960):
            raise ValueError(f"{path}: use 2x side-by-side screenshots")
        top = np.asarray(image.convert("RGB"), dtype=np.float32)[:480:2]
    return np.hsplit(top, 2)


def match(left, right):
    # Reject low contrast, repeated patterns, occluded or ambiguous patches.
    # An unambiguous off-axis match is a diagnostic, not a stereo feature.
    lp = left.mean(axis=2)
    rp = right.mean(axis=2)
    offsets = []
    for y in range(8, 224, 16):
        for x in range(16, 368, 16):
            ref = lp[y:y+16, x:x+16]
            if ref.std() < 4:
                continue
            patch = rp[y-2:y+18, x-10:x+26]
            candidates = np.lib.stride_tricks.sliding_window_view(patch, (16, 16))
            cost = np.abs(candidates-ref).mean(axis=(-2, -1))
            dy, dx = np.unravel_index(cost.argmin(), cost.shape)
            if cost[dy, dx] < 0.8 * np.partition(cost.ravel(), 1)[1]:
                offsets.append((int(dx)-10, int(dy)-2))
    return offsets


def check(folder, captions=False, runner=False, depth=0):
    meta = json.loads((folder/"results.json").read_text())
    rows = [json.loads(r) for r in (folder/"telemetry.jsonl").read_text().splitlines()]
    requested = meta["stereo"]
    if requested is None:
        raise ValueError("Missing --stereo")
    world = [r for r in rows if r["game_state"] == 11 and r["game_step"] >= 2]
    enabled = bool(requested and world[0]["game3ds_is_new"])
    status = {"run": folder.name, "build": meta["build"], "slider": requested,
              "new": world[0]["game3ds_is_new"], "scenario": meta["scenario"]}
    errors = []
    if not meta["completed"]:
        errors.append("harness did not complete")
    if enabled and not any(r.get("stereo_pair") and r.get("stereo_output") and
                           abs(r["stereo_strength"]-requested/100) < .01 for r in world):
        errors.append("no stereo output at requested strength")
    if not enabled and any(r.get("stereo_pair") or r.get("depth_generation") for r in rows):
        errors.append("unexpected stereo work")
    changes, offsets = [], []
    title_shifts = []
    if runner:
        # Only use this with the save-load route, where the model is isolated.
        shifts = []
        for f in sorted(folder.glob("*state-10.png")):
            l, r = pair(f)
            if min(l.std(), r.std()) > 2:
                shifts.extend(-x for x,y in match(l, r) if not y)
            if not enabled and np.any(l != r):
                errors.append(f"mono loading eyes differ in {f.name}")
        status["runner_matches"] = len(shifts)
        if enabled:
            near = [x for x in shifts if x > 0]
            if len(near) < 10 or len(set(near)) < 2:
                errors.append("insufficient runner depth evidence")
            elif near:
                status["runner_px"] = np.percentile(near, [5, 50, 95]).round(2).tolist()
    for f in sorted(folder.glob("*state-11.png")) + [folder/"game.png"]:
        l, r = pair(f)
        if max(l.std(), r.std()) < 2:
            continue  # full fade
        if min(l.std(), r.std()) < 1:
            errors.append(f"blank eye in {f.name}")
        if captions:
            # Bright, neutral strokes in the lower band of the English dialogue.
            a,b = [eye[144:216].min(axis=2) > 190 for eye in (l,r)]
            if a.sum() >= 65:
                score,shift = max((np.count_nonzero(a & np.roll(b,d,axis=1)),d)
                                  for d in range(-12,13))
                if score > .85*a.sum():
                    title_shifts.append(shift)
        changes.append(float((l != r).any(axis=2).mean()))
        if enabled:
            offsets.extend(match(l, r))
    if captions:
        status["caption_px"] = title_shifts
        expected = depth*requested/50 if enabled else 0
        if not title_shifts or any(abs(x-expected) > (1 if expected else 0) for x in title_shifts):
            errors.append("missing or misplaced subtitle plane")
    if not changes:
        errors.append("no visible world")
    elif not enabled and max(changes):
        errors.append("mono eyes differ")
    status.update(images=len(changes), changed_pct=round(100*max(changes, default=0), 2))
    if enabled:
        dx = [x for x,y in offsets if not y]
        if len(dx) < 20 or len(set(dx)) < 3 or len(dx) < len(offsets)*.8:
            errors.append("insufficient horizontal disparity evidence")
        if dx:
            status.update(matches=len(offsets), horizontal_pct=round(100*len(dx)/len(offsets), 2),
                          dx_percentiles=np.percentile(dx, [5, 50, 95]).round(2).tolist())
    raw = next(folder.glob("AB_*.txt")).read_text()
    frames = csv.DictReader(raw.split("csv_begin")[1].split("csv_end")[0].strip().splitlines())
    data = [v for v in frames if v["state"] == "11"][30:]
    hz = int(next(v.split("=")[1] for v in raw.splitlines() if v.startswith("tick_hz=")))
    elapsed = np.array([int(v["ticks"]) for v in data]) * (1000/hz)
    status.update(frames=len(data), fps=round(float(1000/elapsed.mean()), 2),
                  ms_p95=round(float(np.percentile(elapsed, 95)), 2),
                  cutscene=sum(int(v["cutscene"]) == 1 for v in data),
                  enemies=max(int(v["enemies"]) for v in data),
                  flash=max(int(v["flash"]) for v in data),
                  command_pct=max(int(v["cmdpermille"]) for v in data)/10,
                  starves=max(int(v["starves"]) for v in data),
                  drops=max(int(v["drops"]) for v in data))
    status["errors"] = errors
    return status


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    parser.add_argument("--captions", action="store_true", help="expect visible English dialogue")
    parser.add_argument("--runner", action="store_true", help="expect the animated save-load screen")
    parser.add_argument("--depth",type=int,choices=range(-3,6),default=0)
    args = parser.parse_args()
    reports = [check(folder, args.captions, args.runner, args.depth) for folder in args.folders]
    for result in reports:
        print(json.dumps(result))
    raise SystemExit(int(any(r["errors"] for r in reports)))
