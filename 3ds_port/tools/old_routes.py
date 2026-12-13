"""Compare moving Old AB gameplay segments without matching on renderer outputs."""
import argparse
import csv
import hashlib
import math
import json
from collections import defaultdict
from pathlib import Path
from statistics import mean


def load(directory, suffix, sound, moving=True, receipts=False, cutscenes=False, movies=False, new=False, profile=None):
    records, seen = [], {}
    for p in sorted(directory.rglob(f"*{suffix}*.txt")):
        data = p.read_bytes()
        header, marker, tail = data.decode("utf-8-sig").replace("\r", "").partition("csv_begin\n")
        meta = dict(line.split("=", 1) for line in header.splitlines() if "=" in line)
        if not meta.get("build", "").endswith(suffix) or meta.get("trial") != "route":
            continue
        if not marker or meta.get("new") not in ("0","1") or int(meta["model_rc"], 16):
            raise ValueError(f"{p}: missing table or invalid model")
        if int(meta["new"]) != int(new):
            continue
        body, _, footer = tail.partition("csv_end\n")
        expected = "complete=1"
        if "session_schema" in meta:
            expected += "\nsession_complete=1"
        if footer.strip() != expected or meta.get("schema") != "OLD_AB_1":
            raise ValueError(f"{p}: incomplete or incompatible report")
        digest = hashlib.sha256(data).digest()
        sid = meta.get("session_id", digest)
        if receipts:
            receipt = json.loads(p.with_suffix(".txt.json").read_bytes())
            if (receipt.get("sha256") != digest.hex() or receipt.get("session_id") != sid
                    or receipt.get("size") != len(data) or receipt.get("build") != meta["build"]):
                raise ValueError(f"{p}: invalid receipt")
        if sid in seen:
            if digest != seen[sid]:
                raise ValueError(f"{p}: different content for same session")
            continue
        seen[sid] = digest
        hz = int(meta["tick_hz"])
        rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(body.splitlines())]
        if (hz <= 0 or len(rows) != int(meta["frames"]) or not rows
                or len(rows) != min(720, int(meta["route_total"]))
                or any(r["frame"] != i or r["ticks"] <= 0 for i, r in enumerate(rows))):
            raise ValueError(f"{p}: invalid timing or frame sequence")
        if movies:
            # One record may recur across several uploads. Label it by
            # route and recency, never count it as a new playthrough.
            for i in range(4):
                record = meta.get(f"movie_{i}")
                if not record:
                    continue
                m = {k:int(v) for k,v in (part.split(":",1) for part in record.split(","))}
                fps = round(m["shown"]*1000000/m["play_us"],2) if m["play_us"] else "-"
                records.append((p.name,i,m["id"],m["result"],m["error"],m["old"],m["limit"],
                                m["shown"],m["dropped"],m["underflows"],fps,m["decode_us"],m["present_us"]))
            continue
        for prev, r in zip(rows, rows[1:]):
            if (not r["keep"] or r["spu_mode"] != sound or prev["spu_mode"] != sound
                    or bool(r["cutscene"]) != cutscenes or (not cutscenes and r["player"])
                    or r["state"] != 11 or prev["state"] != 11
                    or r["pause"] or r["paused"] & 3):
                continue
            if profile is not None and (r.get("mix_profile")!=profile or prev.get("mix_profile")!=profile):
                continue
            if moving and all(prev[k] == r[k] for k in ("x", "z", "yaw")):
                continue
            r["ms"] = r["ticks"] * 1000 / hz
            for key in ("commands", "spu", "main_lock", "npc", "io", "resolve", "world", "ot"):
                r[key] *= 1000 / hz
            for key in ("hero_draw", "npc_draw", "npc_logic", "xa_worker"):
                if key in r:
                    r[key] *= 1000 / hz
            if "wait" in r:
                r["vblank_ms"] = r["wait"] * 1000 / hz
                r["nonwait_ms"] = r["ms"] - r["vblank_ms"]
            # Counters are cumulative, sampled asynchronously. Always
            # subtract adjacent rows BEFORE selecting motion or pose cells.
            for k in ("rendered", "remote_frames", "group_frames", "octet_frames", "drops", "starves"):
                if k in r:
                    r["d_"+k] = (r[k] - prev[k]) & 0xffffffff
            records.append(r)
    if not records:
        if movies:
            return []
        kind = "cutscenes" if cutscenes else "gameplay"
        raise ValueError(f"No matching {kind} for {suffix} with spu_mode={sound}")
    return records


def group(rows, cell):
    groups = defaultdict(list)
    for r in rows:
        key = tuple(r[k] for k in ("map", "room", "enemies", "flash", "width", "cap"))
        if cell:
            key += (r["x"] // cell, r["z"] // cell, r["yaw"] // 512)
        groups[key].append(r)
    return groups


def audio_stats(groups, weights):
    """Ratios of weighted totals. An unsupported counter is not zero."""
    def weighted(key):
        if any(key not in groups[k][0] for k in weights):
            return None
        return sum(mean(r[key] for r in groups[k]) * w for k, w in weights.items())

    rendered = weighted("d_rendered")
    if not rendered:
        return ["-"] * 4
    stats = [round(512 * weighted("spu") / rendered, 3)]
    for name in ("remote_frames", "group_frames", "octet_frames"):
        count = weighted("d_" + name)
        stats.append("-" if count is None else round(100 * count / rendered, 1))
    return stats


AUDIO_LABELS = " | spu_ms_512 remote_pct group_pct octet_pct"


GEOMETRY_LABELS = " | vblank_ms nonwait_ms fast_vertices fast_lights"
GEOMETRY_FIELDS = ("ot", "vblank_ms", "nonwait_ms", "vertices", "lights")


ACTOR_LABELS = " | hero_draw_ms npc_draw_ms npc_logic_ms bone_batches bone_vertices bone_normals xa_worker_ms"
ACTOR_FIELDS = ("hero_draw", "npc_draw", "npc_logic", "bone_batches", "bone_vertices", "bone_normals", "xa_worker")


def geometry_stats(groups, weights, fields=GEOMETRY_FIELDS):
    """Use the same pose weights for OT, pacing and fast-path counters."""
    total = sum(weights.values())
    result = []
    for field in fields:
        if not total or any(field not in groups[k][0] for k in weights):
            result.append("-")
        else:
            result.append(round(sum(mean(r[field] for r in groups[k]) * weight
                                    for k, weight in weights.items()) / total, 2))
    return result


CADENCE_LABELS = " | raw_short raw_long raw_nowait_p95_ms raw_sim_ratio"


def cadence_stats(rows):
    """Report unweighted frame counts outside the nearest 60 Hz refresh band."""
    target = 1000 / rows[0]["cap"] if rows[0]["cap"] else None
    margin = 500 / 60
    active = sorted(r["nonwait_ms"] for r in rows if "nonwait_ms" in r)
    p95 = round(active[math.ceil(.95 * len(active))-1], 2) if len(active) == len(rows) else "-"
    ratio = "-"
    if all("sim" in r for r in rows):
        ratio = round(sum(r["sim"] for r in rows) / 4.096 / sum(r["ms"] for r in rows), 4)
    if target is None:
        return ["-", "-", p95, ratio]
    return [sum(r["ms"] < target-margin for r in rows),
            sum(r["ms"] > target+margin for r in rows), p95, ratio]


def summary(records, audio=False, geometry=False, cadence=False, actors=False):
    """Retained gameplay (including idle), split by display and flashlight mode."""
    groups = defaultdict(list)
    for r in records:
        groups[tuple(r[k] for k in ("map", "room", "flash", "width", "cap"))].append(r)
    print("map room lamp width cap | n fps mean_ms p95_ms max_ms | over_33_pct avg_enemies "
          "draws inputs models env_pct | world_ms ot_ms commands_ms resolve_ms spu_ms | io_ge_1 io_sum_ms" +
          (AUDIO_LABELS + " starves drops" if audio else "") + (GEOMETRY_LABELS if geometry else "") +
          (CADENCE_LABELS if cadence else "") + (ACTOR_LABELS if actors else ""))
    for key, rows in sorted(groups.items()):
        n = len(rows)
        stats = []
        if audio:
            stats = audio_stats(groups, {key: n})
            stats.extend(sum(r["d_"+k] for r in rows) if "d_"+k in rows[0] else "-"
                         for k in ("starves", "drops"))
        if geometry:
            stats.extend(geometry_stats(groups, {key: n})[1:])  # OT is already shown above
        if cadence:
            stats.extend(cadence_stats(rows))
        if actors:
            stats.extend(geometry_stats(groups, {key: n}, ACTOR_FIELDS))
        t = sorted(r["ms"] for r in rows)
        print(*key, n, round(1000/mean(t), 2), round(mean(t), 2),
              round(t[math.ceil(.95*n)-1], 2), round(t[-1], 2),
              round(100*sum(v > 1000/30 for v in t)/n, 1),
              *(round(mean(r[k] for r in rows), 2) for k in ("enemies", "draws", "inputs", "models")),
              round(100*sum(bool(r["env"]) for r in rows)/n, 1),
              *(round(mean(r[k] for r in rows), 2) for k in ("world", "ot", "commands", "resolve", "spu")),
              sum(r["io"] >= 1 for r in rows), round(sum(r["io"] for r in rows), 2), *stats)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("baseline")
    parser.add_argument("candidate", nargs="?", help="omit for a single-build room summary including idle")
    parser.add_argument("--new", action="store_true", help="Read New 3DS sessions only")
    parser.add_argument("--profile", type=int, choices=(0,1,2), help="0 full, 1 exact fast, 2 lite")
    parser.add_argument("--receipts", action="store_true", help="verify each HTTP .txt.json receipt")
    parser.add_argument("--sound", nargs=2, type=int, default=(0, 0), choices=(0, 1, 2))
    parser.add_argument("--audio", action="store_true", help="include elapsed SPU time per 512 stereo frames and mixer coverage")
    parser.add_argument("--cadence", action="store_true", help="raw counts outside half a refresh of target, p95 without VBlank wait, simulation to wall time")
    parser.add_argument("--actors", action="store_true", help="character drawing, AI/animation callback and XA elapsed time; counts include padded lanes")
    parser.add_argument("--geometry", action="store_true", help="show OT, elapsed time outside VBlank wait and fast geometry counters")
    parser.add_argument("--include-idle", action="store_true", help="also compare gameplay when player coordinates and yaw are unchanged")
    parser.add_argument("--cell", type=int, default=16384, help="Q12 cell width, 0 disables pose filter")
    scenes = parser.add_mutually_exclusive_group()
    scenes.add_argument("--movies", action="store_true", help="last four movie records per session, newest first")
    scenes.add_argument("--cutscenes", action="store_true", help="scripted scenes including locked player states")
    args = parser.parse_args()
    if args.movies:
        print("route recent id result error old limit shown dropped underflows fps decode_us present_us")
        for suffix in (args.baseline,args.candidate):
            if suffix:
                for row in load(args.directory,suffix,0,receipts=args.receipts,new=args.new,profile=args.profile,movies=True):
                    print(*row)
        return
    if args.cell < 0:
        parser.error("cell must be nonnegative")
    if not args.candidate:
        summary(load(args.directory, args.baseline, args.sound[0], moving=False, receipts=args.receipts,new=args.new,profile=args.profile, cutscenes=args.cutscenes),
                audio=args.audio, geometry=args.geometry, cadence=args.cadence, actors=args.actors)
        return
    a, b = [load(args.directory, name, mode, moving=not (args.include_idle or args.cutscenes), receipts=args.receipts,new=args.new,profile=args.profile, cutscenes=args.cutscenes) for name, mode in
            zip((args.baseline, args.candidate), args.sound)]
    coarse = [group(rows, 0) for rows in (a, b)]
    detailed = [group(rows, args.cell) for rows in (a, b)]
    weights = {k: min(len(detailed[0][k]), len(detailed[1][k]))
               for k in detailed[0].keys() & detailed[1].keys()}
    if not weights:
        parser.error("No overlapping gameplay groups")
    print("map room enemies flash width cap | side n FPS mean_ms p95_ms" +
          (CADENCE_LABELS if args.cadence else "") +
          " | weight matched_ms draws commands_ms npc_ms spu_ms lock_ms" +
          (AUDIO_LABELS if args.audio else "") + (" ot_ms" + GEOMETRY_LABELS if args.geometry else "") +
          (ACTOR_LABELS if args.actors else ""))
    for key in sorted(coarse[0].keys() & coarse[1].keys()):
        w = {k: v for k, v in weights.items() if k[:6] == key}
        total = sum(w.values())
        for label, raw, selected in zip("AB", coarse, detailed):
            t = sorted(r["ms"] for r in raw[key])
            adjusted = [round(sum(mean(r[f] for r in selected[k]) * v for k, v in w.items()) / total, 2)
                        for f in ("ms", "draws", "commands", "npc", "spu", "main_lock")] if total else []
            if args.audio and total:
                adjusted.extend(audio_stats(selected, w))
            if args.geometry and total:
                adjusted.extend(geometry_stats(selected, w))
            if args.actors and total:
                adjusted.extend(geometry_stats(selected, w, ACTOR_FIELDS))
            print(*key, label, len(t), round(1000/mean(t), 2), round(mean(t), 2),
                  round(t[math.ceil(.95*len(t))-1], 2),
                  *(cadence_stats(raw[key]) if args.cadence else []), total, *adjusted)


if __name__ == "__main__":
    main()
