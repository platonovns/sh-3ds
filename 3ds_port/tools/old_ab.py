"""Validate a physical Old AB capture. Timers are inclusive. No synthetic FPS."""
import csv, hashlib, math, sys
from pathlib import Path
from statistics import mean

data = Path(sys.argv[1]).read_bytes()
head, tail = data.decode("utf-8-sig").replace("\r","").split("csv_begin\n")
body, footer = tail.split("csv_end\n")
if "session_schema=1\n" in head:
    if not footer.endswith("session_complete=1\n"):
        sys.exit("Incomplete network envelope")
    footer=footer.removesuffix("session_complete=1\n")
meta = dict(line.split("=",1) for line in head.splitlines() if "=" in line)
rows = [{k:int(v) for k,v in row.items()} for row in csv.DictReader(body.splitlines())]
if meta.get("trial")=="route":
    hz=int(meta["tick_hz"])
    if (meta["schema"]!="OLD_AB_1" or footer.strip()!="complete=1" or hz<=0
            or not 0<len(rows)<=720 or len(rows)!=int(meta["frames"])
            or len(rows)!=min(720,int(meta["route_total"]))):
        sys.exit("Incomplete route")
    print(meta["build"], "frames retained/observed", len(rows),meta["route_total"],
          "syscore budget/worker",meta.get("syscore_after"),meta.get("syscore_created"))
    print("audio variants",meta.get("audio_variants","unknown"))
    if "item_pages_bytes" in meta:
        print("Item atlas since preload",meta["item_pages_bytes"],"bytes",
              meta["item_pages_hits"],"requests", "preload ms %.2f" % (int(meta["item_pages_ticks"])*1000/hz))
    if "bg_dep_files" in meta:
        # Counters start when dependencies are loaded. They can span
        # several route windows or repeated visits to the same map.
        dep={k:int(meta["bg_dep_"+k]) for k in ("files","bytes","hits","sectors","skipped","ticks")}
        if min(dep.values())<0 or dep["bytes"]>768*1024 or dep["files"]>24:
            sys.exit("Invalid background dependency counters")
        print("BG dependencies since preload",dep["files"],"files",dep["bytes"],"bytes",
              dep["hits"],"requests",dep["sectors"],"sectors",dep["skipped"],"skipped",
              "preload ms %.2f" % (dep["ticks"]*1000/hz))
    stalls=sorted((r for r in rows[1:] if r["io"]*1000>=hz),key=lambda r:-r["io"])
    if stalls:
        print("Raw I/O >=1 ms in retained window (all states)",len(stalls),
              "worst by I/O (frame, map, room, last new file or -, reads, I/O ms, resource ms, lower LCD ms, frame ms)")
        for r in stalls[:8]:
            # GP_IO also includes the other BIN transports. Never blame
            # stage4_fs's previous file when no resource read took place.
            count=(r["reads"]-rows[r["frame"]-1]["reads"])&0xffffffff
            print(" ",r["frame"],r["map"],r["room"],r["file"] if count else "-",count,
                  *(round(r[k]*1000/hz,2) for k in ("io","resource","lower","ticks")))
    groups={}
    excluded={}
    for i,r in enumerate(rows):
        if r["frame"]!=i or not r["ticks"]:sys.exit(f"Invalid frame {i}")
        last=rows[max(0,i-1)]
        for k in ("remote","expired","slow","starves","drops","quarter","rendered"):
            r["d_"+k]=(r[k]-last[k])&0xffffffff
        for k in ("remote_frames","full_blocks","stretch","contention","expanded","deferred","fallback","eighth","changing","group_frames","octet_frames"):
            r["d_"+k]=(r.get(k,0)-last.get(k,0))&0xffffffff
        why=("startup" if not i else "game over" if r["player"]==13 else
             "transition" if r["state"]!=11 or last["state"]!=11 else
             "event" if r["cutscene"] or r["player"] else
             "paused" if r["pause"] or r["paused"]&3 else None)
        if why:
            excluded[why]=excluded.get(why,0)+1
            continue
        moved=any(last[k]!=r[k] for k in ("x","z","yaw"))
        key=(r["map"],r["room"],r["spu_mode"],r["mode"],r["requested_active"],"motion" if moved else "idle")
        groups.setdefault(key,[]).append(r)
    print("excluded",excluded)
    def report(key,g):
        t=sorted(r["ticks"]*1000/hz for r in g)
        print(key,"n",len(g),"fps %.2f mean/p95/worst ms %.2f %.2f %.2f" % (
            1000/mean(t),mean(t),t[math.ceil(.95*len(t))-1],t[-1]))
        print("  inclusive ms", {k:round(mean(r[k] for r in g)*1000/hz,2)
            for k in ("update","world","npc","ot","texture","commands","idle","io","spu","main_lock","lower","resolve","fb_wait")})
        print("  mean",{k:round(mean(r[k] for r in g),1) for k in
            ("draws","models","hits","submitted","native_faces","enemies")})
        if "expanded" in g[0]:
            print("  feedback retained/full/fallback/cropped pixels",
                  *(sum(r[k] for r in g) for k in ("d_deferred","d_expanded","d_fallback","crop_pixels")))
        if "joined" in g[0]:
            print("  GPU events per frame",{k:round(mean(r[k] for r in g),3)
                  for k in ("joined","blocked","empty","parts","fences","avoided") if k in g[0]})
        if "tex_kind" in g[0]:
            from collections import Counter
            keys=Counter((r["tex_kind"],r["tex_page"],r["tex_clut"],r["tex_bounds"])
                         for r in g if r["tex_kind"])
            for (kind,page,clut,packed),count in keys.most_common(4):
                bounds=tuple((packed>>s)&255 for s in (0,8,16,24)) if kind<4 else None
                print("  last texture event",count,"frames",hex(page),hex(clut),"kind",kind,"tiles",bounds)
        rendered=sum(r["d_rendered"] for r in g)
        if rendered and "octet_frames" in g[0]:
            print("  octet Room PCM %.1f%%"%(100*sum(r["d_octet_frames"] for r in g)/rendered))
        if rendered and "group_frames" in g[0]:
            print("  grouped Room PCM %.1f%%"%(100*sum(r["d_group_frames"] for r in g)/rendered))
        if rendered and "remote_frames" in g[0]:
            print("  syscore PCM share %.1f%%"%(100*sum(r["d_remote_frames"] for r in g)/rendered))
        print("  totals",{k:s for k in ("d_full_blocks","d_stretch","d_contention","builds","cap_alloc","cap_empty","cap_frame","cap_models","cap_faces",
             "evicted","recycled","material","special","env","d_remote","d_quarter","d_eighth","d_changing","d_slow","d_expired","d_drops","d_starves")
             if (s:=sum(r[k] for r in g))})
    gameplay=[r for g in groups.values() for r in g]
    if gameplay:report("gameplay",gameplay)
    for k,g in groups.items():report(k,g)
    for r in sorted(gameplay,key=lambda r:r["ticks"],reverse=True)[:5]:
        print("slow",r["frame"],"ms %.1f"%(r["ticks"]*1000/hz),
            {k:r[k] for k in ("map","room","x","z","file","reads","draws","builds","capacity","enemies")})
    sys.exit(0)
if (meta["schema"]!="OLD_AB_1" or footer.strip()!="complete=1" or
        len(rows)!=288 or int(meta["frames"])!=len(rows)):
    sys.exit("Incomplete session")
if meta.get("trial")=="room_syscore":
    hz=int(meta["tick_hz"])
    if (hz<=0 or int(meta["new"]) or int(meta["model_rc"],16) or not int(meta["audio_started"])
            or int(meta["window"])!=36 or int(meta["warm"])!=12):
        sys.exit("Wrong audio, model or sampling profile")
    print("session choice",meta.get("session_audio_choice","unavailable"))
    print(meta["build"], "APT before/after, worker",meta.get("syscore_before"),
          meta.get("syscore_after"),meta["syscore_created"])
    for i,r in enumerate(rows):
        if (r["frame"]!=i or r["window"]!=i//36 or r["mode"]!=int("01322310"[i//36])
                or r["keep"]!=int(i%36>=12) or r["requested_active"]!=7
                or (r["map"],r["room"],r["state"])!=(24,4,11) or r["cutscene"] or r["paused"]):
            sys.exit(f"Changed profile or room at frame {i}")
    keep=[r for r in rows if r["keep"]]
    for k in ("x","z","yaw","enemies","flash","width","cap","pad"):
        print(k,sorted({r[k] for r in keep})[:6],end=" ")
    print()
    for mode in range(4):
        g=[r for r in keep if r["mode"]==mode]
        def delta(k):
            return sum(r[k]-rows[r["frame"]-1][k] for r in g)
        times=sorted(r["ticks"]*1000/hz for r in g)
        blocks=delta("rendered")/512
        print("ABCD"[mode],"FPS %.2f mean/p95/worst ms %.2f %.2f %.2f" %
            (1000/mean(times),mean(times),times[math.ceil(.95*len(g))-1],times[-1]),
            "remote/blocks",delta("remote"),blocks,"expired",delta("expired"),
            "slow",delta("slow"),"lite",delta("lite_blocks"),"Room",delta("room_blocks"))
        print("  ms/frame", {k:round(mean(r[k] for r in g)*1000/hz,2)
             for k in ("main_lock","update","world","npc","ot","commands","spu","lower","fb_wait")},
             "draws",round(mean(r["draws"] for r in g)))
        if "octet_frames" in g[0]:print("  octet Room frames",delta("octet_frames"))
        if "group_frames" in g[0]:print("  grouped Room frames",delta("group_frames"))
        if "eighth" in g[0]:print("  bass / changing voice blocks",delta("eighth"),delta("changing"))
        if "quarter" in g[0]:print("  quarter voice blocks",delta("quarter"))
        if any(r["player"]==13 for r in g):print("  INVALID comparison includes game over")
        if mode>=2 and not delta("remote"):print("  INACTIVE helper, no offload comparison")
        if not blocks or not delta("lite_blocks") or not sum(r["submitted"] for r in g):
            print("  INACTIVE audio or geometry")
    print("whole run (including warmup)", {k:rows[-1][k]-rows[0][k] for k in
          ("remote","slow","expired","starves","drops")}, "disabled",rows[-1]["disabled"])
    sys.exit(0)
if meta.get("trial")=="room_native":
    from statistics import median
    modes=(0,1,3,2,6,4,5,7,7,5,4,6,2,3,1,0)
    hz=int(meta["tick_hz"])
    print(meta["build"], "sha256",hashlib.sha256(data).hexdigest())
    print("depth order",meta.get("room_depth","unknown"),"mixer",meta.get("room_lite_mixer","unknown"))
    if (meta["model_rc"]!="00000000" or int(meta["new"]) or not int(meta["audio_started"])
            or int(meta["window"])!=18 or int(meta["warm"])!=6 or hz<=0):
        sys.exit("Wrong profile, audio or sampling parameters")
    deltas=("deferred","expanded","fallback","lite_blocks","lite_voices","rendered","starves","drops")
    fb="fb_gx" in rows[0]
    if fb:deltas+=("room_blocks",)
    for i,r in enumerate(rows):
        if (r["frame"]!=i or r["window"]!=i//18 or r["mode"]!=modes[i//18] or
            r["keep"]!=int(i%18>=6) or r["requested_active"]!=r["mode"]):
            sys.exit(f"Invalid frame or profile switch at {i}")
        for k in deltas:
            r["delta_"+k]=(r[k]-rows[i-1][k])&0xffffffff
    keep=[r for r in rows if r["keep"]]
    if any((r["map"],r["room"],r["state"])!=(24,4,11) or r["pause"] or r["cutscene"] or
           r["paused"] or r["overflow"] or r["ticks"]<=0 for r in keep):
        sys.exit("Wrong scene, pause, muted audio or invalid interval")
    for k in ("width","cap","x","z","yaw","enemies","flash","cx","cy","cz","rx","ry","rz"):
        values={r[k] for r in keep}
        if len(values)>1: print("WARNING", k,"moved",min(values),max(values))
    times=[]
    for mode in range(8):
        g=[r for r in keep if r["mode"]==mode]
        ms=sorted(1000*r["ticks"]/hz for r in g)
        times.append(mean(ms))
        def avg(k):
            return mean(r[k] for r in g)
        def delta(k):
            return sum(r["delta_"+k] for r in g)
        print("ABCDEFGH"[mode], mode, "mean/median/p95 ms",
              *[round(v,3) for v in (mean(ms),median(ms),ms[math.ceil(.95*len(ms))-1])],
              "windows",*[round(mean(r["ticks"]*1000/hz for r in g if r["window"]==w),3)
                          for w,m in enumerate(modes) if m==mode])
        print("  ms",*(f"{k}={avg(k)*1000/hz:.3f}" for k in
            ("world","projection","light","mesh","cache_ticks","issue_ticks","ot","commands","resolve",
             "texture","idle","wait","spu","xa_worker","main_lock")))
        print("  avg",*(f"{k}={avg(k):.1f}" for k in
            ("models","hits","accepted","native_vertices","native_faces","submitted","batches","special",
             "material","indices","capacity","env","builds","vertices","lights","draws","rb_calls","begin_us","queue_us")))
        print("  total",*(f"{k}={delta(k)}" for k in deltas),"min_linear",min(r["linear"] for r in g))
        if fb:print("  reader",*(f"{k}={avg(k)*1000/hz:.3f}" for k in ("fb_gx","fb_wait","fb_cache","fb_check")), "crop pixels",avg("crop_pixels"))
        if mode&1 and not avg("submitted"):print("  INACTIVE geometry")
        if mode&2 and not delta("deferred"):print("  INACTIVE deferred capture")
        if mode&4 and not delta("lite_voices"):print("  INACTIVE reduced-rate voices")
        if any(r["queued"]!=r["submitted"] or r["queued"]!=r["packets"] for r in g):
            print("  WARNING unmatched geometry references")
        if any(r["submitted"] for r in g) and not mode&1:
            sys.exit("Native draw in control profile")
        if delta("rendered"):print("  SPU ms/block",round(sum(r["spu"] for r in g)*512000/hz/delta("rendered"),3))
    for bit,name in ((1,"geometry"),(2,"deferred"),(4,"audio")):
        print(name,"mean paired ms saved",round(mean(times[m]-times[m|bit] for m in range(8) if not m&bit),3))
    print("A to H ms saved",round(times[0]-times[7],3),"speed ratio",round(times[0]/times[7],3))
    sys.exit(0)
if meta.get("trial")=="width_audio":
    print(meta["build"], "sha256",hashlib.sha256(data).hexdigest())
    hz=int(meta["tick_hz"])
    keep=[]
    for i,r in enumerate(rows):
        mode=int("01322310"[i//36])
        if (r["frame"]!=i or r["window"]!=i//36 or r["keep"]!=int(i%36>=12)
                or r["mode"]!=mode):sys.exit(f"Invalid frame {i}")
        if not r["keep"]:continue
        if r["width"]!=(320 if mode&1 else 400) or r["paused"]!=(4 if mode&2 else 0):
            sys.exit(f"Unexpected width or pause flag at {i}")
        if r["state"]!=11 or r["pause"] or r["cutscene"] or not r["ticks"]:
            sys.exit(f"Interrupted gameplay at {i}")
        if mode&2 and (r["spu"] or r["xa_worker"] or r["xa_pcm"] or r["rendered"]!=rows[i-1]["rendered"]):
            sys.exit(f"Audio work in suspended window at {i}")
        keep.append(r)
    for k in ("map","room","cap","x","z","yaw","enemies","flash","cx","cy","cz","rx","ry","rz"):
        values={r[k] for r in keep}
        print(k,min(values),max(values),"CHANGED" if len(values)>1 else "")
    if meta["audio_started"]!="1":sys.exit("Audio unavailable")
    for w in range(8):
        g=[r for r in keep if r["window"]==w]
        print(w,"ABCD"[g[0]["mode"]],round(mean(r["ticks"] for r in g)*1000/hz,3),"ms")
    times=[]
    for mode in range(4):
        g=[r for r in keep if r["mode"]==mode]
        ms=sorted(r["ticks"]*1000/hz for r in g)
        times.append(mean(ms))
        if mode<2 and not sum(r["spu"] for r in g):sys.exit("Missing SPU timing")
        print("ABCD"[mode],"fps",round(1000/mean(ms),2),"mean/p95/p99",mean(ms),ms[math.ceil(.95*len(g))-1],max(ms))
        for k in ("inputs","faces","vertices","lights","primitives","draws"):
            print(k,round(mean(r[k] for r in g),2))
        for k in ("projection","light","mesh","world","ot","commands","texture","resolve","idle","wait","spu","main_lock","xa_pcm","xa_worker"):
            print(k,round(mean(r[k] for r in g)*1000/hz,3))
        print("sim/wall",mean(r["sim"] for r in g)/4.096/mean(ms))
    a,b,c,d=times
    print("ms saved by 320 with audio / suspended",a-b,c-d)
    print("ms saved by worker suspension at 400 / 320",a-c,b-d)
    print("interaction ms",(a-b)-(c-d))
    sys.exit(0)
span=meta.get("trial")=="spu_span"
mix=span or meta.get("trial")=="spu_mix"
wide=meta.get("trial")=="wide_resolve"
readback=wide or meta.get("trial")=="readback"
modes=(0,1,1,0) if mix or readback else (0,3,3,0)
for i,r in enumerate(rows):
    if (r["frame"]!=i or r["window"]!=i//72 or r["keep"]!=int(i%72>=12)
            or r["mode"]!=modes[i//72]):
        sys.exit(f"Invalid frame {i}")
hz=int(meta["tick_hz"])
print(meta["build"], "sha256",hashlib.sha256(data).hexdigest())
print("model_rc",meta["model_rc"],"new",meta["new"],"audio_started",meta["audio_started"])
keep=[r for r in rows if r["keep"]]
for k in ("map","room","cutscene","state","cap","x","z","yaw","enemies","player","flash","cx","cy","cz","rx","ry","rz"):
    if k not in keep[0]:continue
    vs={r[k] for r in keep}
    print(k, min(vs), max(vs), "CHANGED" if len(vs)>1 else "")
if any(r["pause"] or r["overflow"] or r["covered"]>r["ticks"] or not r["ticks"] for r in keep):
    sys.exit("Pause, timer overflow or invalid frame in measurement")
for i in range(4):
    window=[r for r in keep if r["window"]==i]
    print("ABBA"[i], i+1, "ms",round(mean(r["ticks"] for r in window)*1000/hz,3))
means=[]
for mode in modes[:2]:
    group=[r for r in keep if r["mode"]==mode]
    def avg(k):
        return mean(r[k] for r in group)
    durations=sorted(1000*r["ticks"]/hz for r in group)
    ms=mean(durations)
    means.append(ms)
    print("B" if mode else "A",f"fps={1000/ms:.3f} mean_ms={ms:.3f}",
        *(f"p{p}={durations[math.ceil(len(group)*p/100)-1]:.3f}" for p in (95,99)))
    print("inclusive ms/frame, DO NOT SUM")
    for k in ("update world map_tick player_tick npc projection light mesh ot texture decode flush "
              "submit commands present resolve idle wait lower resource io main_lock spu_lock spu xa_pcm xa_worker").split():
        print(k,round(avg(k)*1000/hz,4))
    print("outside outer scopes ms",round(ms-avg("covered")*1000/hz,4))
    print("begin_ms",avg("begin_us")/1000,"previous_queue_ms/frame",avg("queue_us")/1000,"queues/frame",avg("queues"))
    for k in ("vertices","lights","primitives","draws"):
        print(k,avg(k))
    for k in ("starves","drops","rendered","reads","uploads","misses"):
        print(k,sum(r[k]-rows[r["frame"]-1][k] for r in group))
    print("sim/wall",avg("sim")/4.096/ms,"raw/wall",avg("raw")/4.096/ms)
    if mix or readback:
        if meta["audio_started"]!="1" or not avg("spu") or any(
                r["state"]!=11 or r["paused"] or r["cutscene"] or r["width"]!=keep[0]["width"] for r in group):
            sys.exit("Invalid SPU comparison")
        if wide:
            sizes=sorted({(r["src_w"],r["src_h"],r["dst_w"],r["dst_h"]) for r in group if r["rb_calls"]})
            print("largest resolve dimensions by frame",sizes)
            print("calls, pixels, fast pixels per frame",avg("rb_calls"),avg("rb_pixels"),avg("rb_fast"))
            print("checked pixels including warm-up",sum(r["rb_checked"] for r in rows if r["mode"]==mode))
            if any(r["rb_failed"] for r in rows):sys.exit("Pixel mismatch: reference fallback")
            if any(r["rb_checked"] for r in group):sys.exit("Pixel check outside warm-up")
            if not mode and avg("rb_fast"):sys.exit("Scaled path in control")
            if mode and not avg("rb_fast"):print("Scaled path NOT OBSERVED")
            if mode and avg("rb_fast"):
                for w in (1,2):
                    if not any(r["rb_checked"] for r in rows if r["window"]==w):
                        sys.exit("Missing warm-up pixel check")
            continue
        if readback:
            pixels=[sum((r[k]-rows[r["frame"]-1][k])%2**32 for r in group)/len(group)
                    for k in ("native_pixels","page_pixels")]
            print("native/reused pixels per frame",*pixels)
            if not mode and sum(pixels):sys.exit("Unexpected fast readback in control")
            if mode and not sum(pixels):print("Fast readback NOT OBSERVED")
            continue
        hits=[sum((r[k]-rows[r["frame"]-1][k])%2**32 for r in group)
              for k in ("mix_direct","mix_silent")]
        print("direct/silent voice blocks",*hits)
        if span:
            counts=[sum((r[k]-rows[r["frame"]-1][k])%2**32 for r in group)
                    for k in ("mix_spans","mix_flat")]
            print("span/flat voice blocks",*counts)
            if not hits[0] or bool(counts[0])!=bool(mode) or counts[1]>counts[0]:
                sys.exit("Unexpected span mixer activity")
        elif bool(sum(hits))!=bool(mode):sys.exit("Unexpected mixer activity")
        samples=sum((r["rendered"]-rows[r["frame"]-1]["rendered"])%2**32 for r in group)
        if samples:print("SPU ms/512",avg("spu")*1000/hz*len(group)*512/samples)
        continue
    if mode==0 and (avg("vertices") or avg("lights")):
        sys.exit("Control path contaminated")
    if mode:
        for k in ("vertices","lights"):
            print(k,"ACTIVE" if avg(k)>0 else "NOT OBSERVED")
print("B minus A ms",round(means[1]-means[0],3))
