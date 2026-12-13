"""Summarize one continuous LCD interval. Frame indices refer to the CSV."""
import argparse
import csv
import math
from statistics import mean

p = argparse.ArgumentParser()
p.add_argument("trace")
p.add_argument("--start", type=int, default=0)
p.add_argument("--end", type=int, help="exclusive")
a = p.parse_args()
with open(a.trace, encoding="utf-8-sig", newline="") as f:
    meta = f.readline().strip()
    hz = int(dict(t.split("=") for t in meta.split() if "=" in t)["hz"])
    rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(f)
            if int(row["frame"]) >= a.start and (a.end is None or int(row["frame"]) < a.end)]
if not rows or any(b["frame"] != a["frame"]+1 for a,b in zip(rows, rows[1:])):
    p.error("empty or discontinuous interval")
def values(k):
    return [r[k] for r in rows]

ms = sorted(1000*t/hz for t in values("ticks"))
def percentile(p):
    return ms[math.ceil(p*len(ms))-1]

print(meta)
print(f'frames={len(ms)} first={rows[0]["frame"]} last={rows[-1]["frame"]}')
print(f'fps={1000/mean(ms):.3f} mean_ms={mean(ms):.3f} p95_ms={percentile(.95):.3f} p99_ms={percentile(.99):.3f} worst_ms={max(ms):.3f}')
for k in ("texture","commands","wait","lower"):
    print(f'{k}_ms={mean(values(k))*1000/hz:.4f}')
for k in ("primitives","draws","vertices","lights"):
    print(f'{k}_per_frame={mean(values(k)):.2f}')
for k in ("sim","raw"):
    print(f'{k}_to_wall={sum(values(k))/4.096/sum(ms):.4f}')
print(f'heap_max={max(values("heap"))} linear_min={min(values("linear"))} cmd_peak_permille={max(values("cmdpermille"))}')
print(f'read_delta={rows[-1]["reads"]-rows[0]["reads"]}')
