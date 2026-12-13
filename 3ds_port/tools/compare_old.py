import csv, subprocess, sys, hashlib, math, statistics as st
from pathlib import Path
for f in sorted(Path(sys.argv[1]).glob("OLD_AB*.txt"),key=lambda f:f.stat().st_mtime):
 a=subprocess.run([sys.executable,str(Path(__file__).with_name("old_ab.py")),str(f)],check=True,capture_output=True,text=True)
 h,b=f.read_text().split("csv_begin\n")
 meta=dict(s.split("=",1) for s in h.splitlines() if "=" in s)
 rows=[{k:int(v) for k,v in r.items()} for r in csv.DictReader(b.split("csv_end")[0].splitlines())]
 t=1000/int(meta["tick_hz"])
 print(meta["session_id"],meta["build"],hashlib.sha256(f.read_bytes()).hexdigest())
 print(*[s for s in a.stdout.splitlines() if "CHANGED" in s or s.startswith(("map ","room ","lights ACTIVE","vertices ACTIVE","lights NOT"))][:12])
 fields="ticks world projection light mesh ot commands texture resolve update idle wait spu main_lock xa_pcm xa_worker io".split()
 counts="inputs faces vertices lights primitives draws".split()
 print("mode fps p95",*fields,*counts,"starves drops")
 for m in sorted(set(r["mode"] for r in rows)):
  g=[r for r in rows if r["keep"] and r["mode"]==m]
  def avg(k):return st.mean(r[k] for r in g)
  print(m,round(1000/(avg("ticks")*t),2),round(sorted(r["ticks"] for r in g)[math.ceil(.95*len(g))-1]*t,2),*[round(avg(k)*t,2) for k in fields],*[round(avg(k)) if k in g[0] else "-" for k in counts],*[sum(r[k]-rows[r["frame"]-1][k] for r in g) for k in ("starves","drops")])
