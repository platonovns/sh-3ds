"""Read a local room_native AB report, keeping emulated timings separate."""

import csv, json, statistics, sys
from pathlib import Path
from collections import Counter


def report(path):
    raw = path.read_text().splitlines()
    assert raw[-1] == "complete=1" and "csv_end" in raw
    fields = dict(v.split("=", 1) for v in raw if "=" in v)
    start = next(i for i, s in enumerate(raw) if s.startswith("frame,window,"))
    rows = [
        {k: int(v) for k, v in entry.items()}
        for entry in csv.DictReader(raw[start : raw.index("csv_end")])
    ]
    assert len(rows) == int(fields["frames"]) and all(r["frame"] == i for i, r in enumerate(rows))
    print(path, fields["build"], "total", len(rows))
    print(
        "const?",
        {
            k: Counter(r[k] for r in rows).most_common(3)
            for k in (
                "map",
                "room",
                "flash",
                "enemies",
                "x",
                "z",
                "yaw",
                "cx",
                "cy",
                "cz",
                "pad",
                "paused",
                "starves",
                "drops",
            )
        },
    )
    print("modes in order", [r["mode"] for r in rows[:: int(fields["window"])]])
    print("audio rendered", rows[0]["rendered"], rows[-1]["rendered"])
    countkeys = (
        "inputs faces primitives draws submitted batches models accepted native_vertices native_faces hits material planes packets rb_calls rb_pixels rb_failed lite_blocks lite_voices"
    ).split()
    timekeys = (
        "ticks world ot resolve commands spu projection light cache_ticks issue_ticks"
    ).split()
    for mode in sorted(set(r["mode"] for r in rows)):
        subset = [r for r in rows if r["mode"] == mode and r["keep"] == 1]

        def mean(k):
            return statistics.mean([r[k] for r in subset])

        values = {k: round(mean(k), 1) for k in countkeys if k in rows[0] and mean(k)}
        timings = {
            k: round(1000 * mean(k) / int(fields["tick_hz"]), 2) for k in timekeys if k in rows[0]
        }
        print(mode, len(subset), values, "emulated_ms", timings)


if __name__ == "__main__":
    for value in sys.argv[1:]:
        p = Path(value)
        if p.is_file():
            report(p)
        else:
            for f in p.glob("AB_*.txt"):
                report(f)
