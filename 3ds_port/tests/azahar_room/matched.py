"""Compare gameplay costs at similar loads in two Azahar AB reports."""
import argparse
import csv
from collections import defaultdict
from pathlib import Path
from statistics import mean


def grouped(path):
    data = path.read_text().split("csv_begin\n", 1)[1].split("csv_end", 1)[0]
    rows = csv.DictReader(data.splitlines())
    next(rows, None)  # ring boundary, consistent with the delta-based report
    groups = defaultdict(list)
    for row in rows:
        r = {k: int(v) for k, v in row.items()}
        if not r["keep"] or r["player"] or r["state"] != 11 or r["cutscene"]:
            continue
        key = (r["mode"], r["map"], r["room"], r["width"], r["flash"],
               r["enemies"], r["draws"], r["x"] // 8192, r["z"] // 8192)
        groups[key].append(r["ticks"] / 268111.856)
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    a, b = grouped(args.baseline), grouped(args.candidate)
    weights = {k: min(len(a[k]), len(b[k])) for k in a.keys() & b.keys()}
    overlap = sum(weights.values())
    if not overlap:
        parser.error("No common gameplay groups")
    print("shared weight", overlap, "groups", len(weights))
    for label, groups in (("baseline", a), ("candidate", b)):
        raw = [v for group in groups.values() for v in group]
        adjusted = sum(mean(groups[k]) * w for k, w in weights.items()) / overlap
        print(label, len(raw), "raw ms", round(mean(raw), 3),
              "matched ms", round(adjusted, 3))


if __name__ == "__main__":
    main()
