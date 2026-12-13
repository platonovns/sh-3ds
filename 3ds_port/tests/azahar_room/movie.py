"""Azahar 3DS movie smoke test using only a disposable profile and a stock game ELF."""
import argparse
import json
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from room import digest, setup, syms


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("elf", "azahar", "assets", "card", "output"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--new", action="store_true", help="Use a disposable New 3DS profile")
    parser.add_argument("--label", default="fmv")
    parser.add_argument("--block", type=int, default=2)
    parser.add_argument("--slot", type=int, default=9)
    parser.add_argument("--intro", action="store_true", help="Play the long title sequence instead of New Game")
    parser.add_argument("--timeout", type=int)
    args = parser.parse_args()
    args.scenario = "saved"
    if not re.fullmatch(r"[A-Za-z0-9_-]+", args.label):
        parser.error("Use a filename-safe label")
    if sys.platform != "win32":
        parser.error("Windows Azahar distribution required")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        try:
            probe.bind(("0.0.0.0",45987))
        except OSError:
            parser.error("Azahar RPC already in use")
    sy = syms(args.elf)
    out = args.output.resolve() / (time.strftime("%Y%m%d-%H%M%S") + "-" + args.label)
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="profile-", dir=out) as tmp:
        app = Path(tmp)
        sd = setup(app, args)
        elf = app / "game.elf"
        shutil.copyfile(args.elf, elf)
        (sd / "native_settings.cfg").write_bytes(
            b"SH3DS9\nmode=2\nfps=30\noverlay=0\nstyle=0\nbrightness=4\n"
            b"card=1\nhp=1\nammo=2\nauto_lcd=1\nmap_invert=0\nmap_enabled=1\n")
        (sd / "room_bench.txt").write_bytes(b"10\n")
        (sd / "stage7_input.txt").write_bytes(b"STAGE7_LIVE_PAD\n")
        # HLE checks only for existence in the isolated emulator profile.
        (sd.parent / "dspfirm.cdc").write_bytes(b"AZAHAR HLE NONEXECUTABLE TEST PLACEHOLDER".ljust(4096, b"\0"))
        if not args.intro:
            (sd / "azahar_intro_skip.txt").write_bytes(b"SKIP\n")
        target = 2053 if args.intro else 2055
        game_state = 6 if args.intro else 9
        timeout = args.timeout or (330 if args.intro else 110)
        hit = re.search(rb"SH1-[A-Za-z0-9_.-]+-src-[a-f0-9]{11}",elf.read_bytes())
        meta = dict(build=hit[0].decode() if hit else "unknown",target=target,
                    elf=digest(elf),emu=digest(app/"azahar.exe"),card=digest(sd/"memcard.mcr"))
        print(out,meta,flush=True)
        sys.path.insert(0,str(app/"scripting"))
        from AzaharRPC import AzaharRPC
        rpc = AzaharRPC(address="127.0.0.1",timeout=0.3,retries=1)
        def word(key):
            addr,size = sy[key]
            return int.from_bytes(rpc.read_memory(addr,size),"little",signed=True)
        def pad(key):
            dest = sd/"stage7_pad.txt"
            if dest.exists():
                return False
            temp = sd/"pending.txt"
            temp.write_text(f"{key} 6\n0 14\n")
            temp.replace(dest)
            return True
        cfg = subprocess.STARTUPINFO()
        cfg.dwFlags = subprocess.STARTF_USESHOWWINDOW
        cfg.wShowWindow = 0
        proc = subprocess.Popen([str(app/"azahar.exe"),str(elf)],cwd=app,startupinfo=cfg,
                                stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        start = time.monotonic()
        connected = False
        previous = None
        last_pad = -5
        rows = []
        ok = False
        path = sd/"fmv_last.txt"
        try:
            while proc.poll() is None and (now:=time.monotonic()-start)<timeout:
                time.sleep(0.15)
                try:
                    if not connected:
                        procs=rpc.process_list()
                        if len(procs)!=1:
                            continue
                        rpc.set_process(next(iter(procs)))
                        connected=True
                    row={key:word(key) for key in ("game_state","game_step","game3ds_is_new","started",
                         "rendered","starved","input_title_age","g_MainMenu_SelectedEntry","input_polls") if key in sy}
                except Exception as exc:
                    meta["last_rpc_error"]=str(exc)
                    continue
                row["t"]=round(now,3)
                rows.append(row)
                state=row["game_state"]
                if state!=previous:
                    print(row,flush=True)
                    previous=state
                if state==game_state:
                    meta.setdefault("state_enter",now)
                if state==7 and not args.intro and row.get("input_title_age",0)>80 and now-last_pad>1:
                    if pad(2 if row["g_MainMenu_SelectedEntry"]==2 else 128):
                        last_pad=now
                if path.exists() and state!=game_state:
                    data=path.read_text().splitlines()
                    report={k:int(v) for k,v in (s.split("=",1) for s in data if "=" in s)
                            if re.fullmatch(r"-?\d+",v)}
                    if not {"shown","limit","underflows","clock_samples","result","error","file","rate","dropped"}<=report.keys():
                        continue
                    shutil.copyfile(path,out/path.name)
                    meta["report"]=report
                    if "state_enter" in meta:
                        meta["state_wall_s"]=round(now-meta["state_enter"],3)
                    if report["clock_samples"]:
                        meta["shown_per_audio_second"]=round(report["shown"]*report["rate"]/report["clock_samples"],3)
                    if report.get("playback_us"):
                        meta["shown_per_guest_second"]=round(report["shown"]*1e6/report["playback_us"],3)
                    ok=(report["file"]==target and report["result"]==0 and report["error"]==0
                        and row["game3ds_is_new"]==int(args.new) and row["started"]==1 and report["shown"]>0
                        and report["clock_samples"]==report["limit"]*2520)
                    break
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)
            meta.update(completed=ok,run_wall_s=round(time.monotonic()-start,3))
            for src in (app/"user/log/azahar_log.txt",path):
                if src.is_file():shutil.copyfile(src,out/src.name)
            (out/"results.json").write_text(json.dumps(meta,indent=2))
            (out/"telemetry.jsonl").write_text("".join(json.dumps(r)+"\n" for r in rows))
            print(meta,flush=True)
        if not ok:
            raise SystemExit(1)


if __name__=="__main__":
    run()
