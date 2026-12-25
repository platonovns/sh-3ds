"""Run one local Windows Azahar smoke test on a fresh isolated Old or New 3DS profile."""

import argparse
import array
import json
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import wave
from collections import Counter
from pathlib import Path

from room import POSES, digest, setup, syms


def run():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--package", type=Path, help="Run this 3DSX using matching ELF symbols")
    p.add_argument("--elf", type=Path, required=True, help="Trusted unstripped 3DS game ELF")
    p.add_argument(
        "--azahar", type=Path, required=True, help="Trusted Windows distribution directory"
    )
    p.add_argument(
        "--assets", type=Path, required=True, help="Owner directory containing sh1.bin and sh1.cue"
    )
    p.add_argument("--card", type=Path, required=True, help="Owner USA 128 KiB card, read only")
    p.add_argument("--block", type=int, required=True, help="Source block, 1..15")
    p.add_argument("--slot", type=int, required=True, help="Source slot in that block, 1..11")
    p.add_argument(
        "--output", type=Path, required=True, help="Parent directory for new result directories"
    )
    p.add_argument("--label", default="room")
    p.add_argument("--scenario", default="24-4e", choices=["23-11", "saved", *POSES])
    p.add_argument("--stereo", type=int, choices=range(101), help="Side by side, slider percent")
    p.add_argument("--new", action="store_true", help="Use New 3DS hardware in Azahar")
    p.add_argument("--no-subtitles",action="store_true")
    p.add_argument("--text-preview", action="store_true", help="Exercise Options and both preview profiles")
    p.add_argument("--text-style", action="store_true", help="Set far depth, soft outline and border on dialogue")
    p.add_argument("--camera", type=int, choices=range(4), default=0)
    p.add_argument("--fps", type=int, choices=(0, 30, 60), help="Set and verify the in-game cap in route mode 10")
    p.add_argument("--mode", type=int, default=8, choices=range(11))
    p.add_argument("--timeout", type=int, default=180, help="Overall timeout in seconds")
    p.add_argument(
        "--runtime", type=int, default=42, help="Seconds after gameplay begins, modes other than 8"
    )
    p.add_argument("--mask", action="store_true", help="Sample both 512x240 mask slots for ABI 408")
    group = p.add_mutually_exclusive_group()
    group.add_argument("--camera-run",action="store_true",help="Tilt down, run, then release on New 3DS")
    group.add_argument("--reticle-menu",action="store_true",help="Set Reticle to Always in New 3DS USA pause")
    group.add_argument("--street5", action="store_true", help="Follow the measured 24/5 route")
    group.add_argument("--walk", action="store_true")
    group.add_argument("--cross", action="store_true", help="Walk out of 24/4 into 24/6 and back")
    group.add_argument(
        "--items", action="store_true", help="Toggle flashlight twice and open inventory"
    )
    group.add_argument(
        "--map", action="store_true", help="Toggle flashlight twice and open the map"
    )
    group.add_argument("--carousel", action="store_true", help="Hold right then tap left in inventory (runtime >= 15)")
    group.add_argument("--cycle-spu",action="store_true",help="Cycle SPU menu Full, Exact, Lite, Off, Off+XA, Full. Use runtime >= 43")
    group.add_argument("--cycle-fps",action="store_true",help="Change 60 to unlocked using Start menu. Use runtime >= 14")
    group.add_argument("--cycle-cameras",action="store_true",help="Exercise New 3DS USA pause profiles from Original, runtime >= 35")
    group.add_argument("--map-chords", action="store_true",help="Exercise map controls and pause")
    p.add_argument("--new-game", action="store_true", help="Select Start instead of loading the derived save")
    p.add_argument("--exact-fast", action="store_true", help="Select Exact fast before the cafe-door trigger")
    a = p.parse_args()
    if (a.camera_run or a.reticle_menu) and (not a.new or not a.camera or a.runtime<14):
        p.error("camera tests require --new, --camera 1..3 and runtime >= 14")
    if a.cycle_cameras and (not a.new or a.camera or a.runtime<35):
        p.error("Use --new --runtime 35 and start in Original")
    if a.exact_fast and (not a.new or a.scenario != "cafe-door" or a.new_game):
        p.error("--exact-fast requires --new --scenario cafe-door")
    if not a.new and (a.cycle_fps or a.cycle_spu or a.fps==0):
        p.error("Unlocked and --cycle-* require --new")
    if (a.new or a.map_chords) and (a.mode!=10 or a.fps is None):
        p.error("Use --mode 10 --fps 60 (or 0, 30)")
    if a.carousel:
        if a.runtime < 15:
            p.error("Use --runtime 15 or more")
        a.items = True
    if a.cycle_spu and a.runtime<43:
        p.error("Use --runtime 43 or more")
    if a.cycle_fps and (a.runtime<14 or a.fps!=60):
        p.error("Use --runtime 14 or more and --fps 60")
    if sys.platform != "win32":
        p.error("This harness expects a Windows Azahar distribution")
    if not re.fullmatch(r"[A-Za-z0-9_-]+", a.label):
        p.error("Use a filename-safe label")
    if a.scenario in ("cafe-talk", "cafe-door", "hospital-talk", "lisa-story") and (a.mode!=10 or a.fps is None):
        p.error("Cutscenes require --mode 10 and --fps 0, 30 or 60")
    if a.fps is not None and a.mode != 10:
        p.error("--fps requires a route report (mode 10)")
    if a.street5 and (a.scenario!="24-5crowd" or a.mode!=10 or a.runtime<20):
        p.error("street5 requires 24-5crowd, mode 10 and runtime >= 20")
    if a.mode == 8 and (a.cross or a.walk or a.items or a.map or a.scenario not in POSES or POSES[a.scenario][:2] != (24, 4)):
        p.error("Mode 8 waits for idle 24/4. Use a fixed mode for input or another room")
    if (a.walk or a.cross) and (a.scenario not in POSES or POSES[a.scenario][:2] != (24, 4)):
        p.error("Movement destinations require 24/4")
    if a.timeout < 1 or a.runtime < 1:
        p.error("Timeout and runtime must both be positive")
    if not a.elf.is_file():
        p.error("ELF missing")
    required = ("game_state", "game_step", "g_SavegamePtr", "player_state", "input_polls")
    symbols = syms(a.elf)
    if any(key not in symbols for key in required):
        p.error("Missing test symbols. Supply an unstripped SH-3DS game ELF")
    if a.mode == 8 and not {"room_flags", "ab_status", "ab_n"} <= symbols.keys():
        p.error("The supplied game has no native room test symbols")

    # Refuse to attach to an existing emulator, even if it is not our own.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as test:
        test.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        try:
            test.bind(("0.0.0.0", 45987))
        except OSError:
            p.error("Azahar RPC port 45987 is in use")
    out = a.output.resolve() / (time.strftime("%Y%m%d-%H%M%S") + "-" + a.label)
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="profile-", dir=out) as temp:
        app = Path(temp)
        sd = setup(app, a)
        run_profile(a, app, sd, out, symbols)


def run_profile(a, APP, SD, out, sy):
    sys.path.insert(0, str(APP / "scripting"))
    from AzaharRPC import AzaharRPC

    elf = APP / ("game.3dsx" if a.package else "game.elf")
    if a.package:
        tag = rb"SH1-[A-Za-z0-9_.-]+-src-[a-f0-9]{11}"
        package_data = a.package.read_bytes()
        match = re.search(tag, package_data)
        if not package_data.startswith(b"3DSX") or not match or match[0] not in a.elf.read_bytes():
            raise ValueError("The package must match the ELF build ID")
    shutil.copyfile(a.package or a.elf, elf)
    if a.fps is not None:
        # Match the game's defaults apart from pacing. SD belongs to this
        # run's temporary profile and is discarded together with the app.
        (SD / "native_settings.cfg").write_bytes(
            (f"SH3DS9\nmode=2\nfps={a.fps}\noverlay=0\nstyle=0\nbrightness=4\n"
             "card=1\nhp=1\nammo=2\nauto_lcd=1\nmap_invert=0\nmap_enabled=1\n").encode()
        )
    if a.no_subtitles:
        cfg=SD / "native_settings.cfg"
        cfg.write_bytes(cfg.read_bytes().replace(b"SH3DS9",b"SH3DS11")+b"subtitles=0\n")
    if a.text_style:
        cfg=SD / "native_settings.cfg"
        cfg.write_bytes(cfg.read_bytes().replace(b"SH3DS9",b"SH3DS12")+b"subtitles=1\ntext=3,0,0\ntext=1,1,2\n")
    (SD / "room_bench.txt").write_bytes(f"{a.mode}\n".encode())
    (SD / "camera.cfg").write_bytes(f"SHCAM2\nmode={a.camera}\nsensitivity=2\nrun=0\n".encode())
    (SD / "stage7_input.txt").write_bytes(b"STAGE7_LIVE_PAD\n")
    # Azahar HLE checks file presence only. Never copy the marker to hardware.
    (SD.parent / "dspfirm.cdc").write_bytes(
        b"AZAHAR HLE NONEXECUTABLE TEST PLACEHOLDER".ljust(4096, b"\0")
    )
    (SD / "azahar_intro_skip.txt").write_bytes(b"SKIP\n")
    meta = dict(
        label=a.label,
        scenario=a.scenario,
        stereo=a.stereo,
        new_game=a.new_game,
        package=bool(a.package),
        exact_fast=a.exact_fast,
        mode=a.mode,
        fps_requested=a.fps,
        sha256=digest(elf),
        card=digest(SD / "memcard.mcr"),
        emu=digest(APP / "azahar.exe"),
    )
    hit = re.search(rb"SH1-[A-Za-z0-9_.-]+-src-[a-f0-9]{11}", elf.read_bytes())
    meta["build"] = hit[0].decode() if hit else "unknown"
    print(out, meta, flush=True)
    cfg = subprocess.STARTUPINFO()
    cfg.dwFlags = subprocess.STARTF_USESHOWWINDOW
    cfg.wShowWindow = 0
    c = AzaharRPC(address="127.0.0.1", timeout=0.3, retries=1)
    proc = subprocess.Popen(
        [str(APP / "azahar.exe"), str(elf)],
        cwd=APP,
        startupinfo=cfg,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    start = time.monotonic()

    def raw(key, n=None, offset=0):
        addr, size = sy[key]
        return c.read_memory(addr + offset, n or size)

    def word(k):
        return int.from_bytes(raw(k), "little", signed=True)

    def state():
        r = {
            k: word(k)
            for k in (
                "frames",
                "game_state",
                "game_step",
                "player_state",
                "current_map",
                "current_room",
                "player_x",
                "player_z",
                "player_yaw",
                "input_title_age",
                "g_MainMenu_SelectedEntry",
                "ab_n",
                "ab_status",
                "started",
                "rendered",
                "starved",
                "nonzero",
                "peak",
                "input_polls",
                "stage7_input_enabled",
                "game3ds_is_new",
                "camera_mode",
                "game_subtitles",
                "game_text_preview",
                "alt_active",
                "alt_pitch",
                "game_reticle",
                "control_mode",
                "run_mode",
                "camera_invert",
                "stereo_pair",
                "stereo_output",
                "depth_generation",
                "control_disabled",
                "old_geometry",
                "old_light",
                "old_scaled",
                "old_native_pixels",
                "old_page_pixels",
            )
            if k in sy
        }
        for k in (
            "g_Inventory_SelectedItemIdx",
            "g_Inventory_ScrollTransitionTimer",
            "g_Inventory_SelectionBordersDraw",
            "game3ds_inventory_steps",
            "logical_frames",
            "ab_mode",
            "ab_trial",
            "room_audio_choice",
            "mix_profile", "xa_core", "spu_test_mode",
            "fps_limit",
            "start_pauses",
            "start_resumes",
            "paused",
            "simulation_tick",
            "g_Cutscene_Timer",
            "spu_core",
            "room_index_count",
            "room_active",
            "room_config",
            "room_flags",
            "room_ready",
            "room_count",
            "room_frame_faces",
            "old_room_feedback",
            "room_length",
            "room_drawing",
            "room_vbo_end",
            "room_vbo_clean",
            "stage7_move_active",
            "pad_held",
            "player_health",
        ):
            if k in sy and sy[k][1] <= 4:
                r[k] = word(k)
        for k in (
            "room_depth",
            "old_full_count",
            "old_partial_count",
            "old_crop_verified",
            "old_fallback_count",
        ):
            if k in sy and sy[k][1] <= 4:
                r[k] = word(k)
        if sy.get("g_WorldEnvWork", (0, 0))[1] >= 44:
            env = raw("g_WorldEnvWork", 44)
            r["lighting"] = list(env[:4])
            r["fog"] = list(env[12:32])
            r["tint"] = list(env[40:43])
        if "room_stats" in sy:
            keys = "models hits accepted vertices faces queued submitted batches special material indices capacity env builds planes packets build_ticks issue_ticks cap_alloc cap_empty cap_frame cap_models cap_faces evicted recycled view_hits view_faces".split()
            data = raw("room_stats")
            r["stats"] = dict(zip(keys, struct.unpack("<%dI" % (len(data) // 4), data)))
            if "room_params" in sy and sy["room_params"][1] == 144:
                r["params"] = struct.unpack("<36f", raw("room_params"))
        # The 3DS build expands the character pool. The original PSX 0x239d
        # offset is not the offset in Game3ds_CpuRecorderView for this ABI.
        if sy.get("g_SysWork", (0, 0))[1] == 38584:
            r["flash"] = raw("g_SysWork", 1, 0x92ED)[0]
        if sy.get("vwViewPointInfo", (0, 0))[1] == 132:
            r["camera"] = struct.unpack("<3i3h", raw("vwViewPointInfo", 18, 0x70))
        ptr = word("g_SavegamePtr")
        if 0x100000 <= ptr < 0x08000000:
            data = c.read_memory(ptr + 164, 12)
            r.update(map=data[0], room=data[1], toggle=data[8])
            if a.scenario == "midwich" and data[0] == 8:
                r["npc0"] = raw("g_SysWork", 1, 0x1a0)[0]
                r["fire"] = word("D_800C4414") & 1
                r["intro_done"] = bool(c.read_memory(ptr + 0x178, 1)[0] & 4)
        return r

    def shot(name):
        try:
            c.timeout = 1.5
            c.save_screenshot(out / (name + ".png"), 2 if a.stereo is not None else 1)
        except Exception as e:
            print("screenshot failed", str(e), flush=True)
        finally:
            c.timeout = 0.3

    def mask(r):
        if sy.get("renderer", (0, 0))[1] != 408:
            return
        ptr, gen, valid = struct.unpack("<IIB", raw("renderer", 9, 396))
        if ptr < 0x14000000 or ptr >= 0x40000000:
            return
        tag = f"stp-{r['poll']:04d}"
        data = c.read_memory(ptr, 512 * 496 * 4)
        after = word("input_polls")
        if not data:
            return
        (out / (tag + ".bin")).write_bytes(data)
        stat = {
            "ptr": hex(ptr),
            "generation": gen,
            "valid": valid,
            "mode": r.get("room_flags"),
            "depth": r.get("room_depth"),
            "before": r["input_polls"],
            "after": after,
            "ab": r.get("ab_n"),
            "ab_after": word("ab_n"),
        }
        for i in range(2):
            words = Counter(array.array("I", data[i * 524288 : i * 524288 + 491520]))
            stat["slot" + str(i)] = {
                "top": words.most_common(5),
                "distinct": len(words),
                "multi_bit": sum(v for k, v in words.items() if k.bit_count() > 1),
            }
        (out / (tag + ".json")).write_text(json.dumps(stat, indent=2))
        meta.setdefault("masks", []).append(stat)

    def audio():
        # Capture a bounded sequence of PCM16 blocks actually submitted to NDSP.
        # Sequence checks around each read exclude concurrently overwritten slots.
        if not word("started"):
            return
        ptr = word("pcm")
        if ptr <= 0:
            return
        blocks = {}
        until = time.monotonic() + 1.1
        while time.monotonic() < until:
            m = raw("buffers", 96)
            pcm = c.read_memory(ptr, 8192)
            n = raw("buffers", 96)
            for channel in range(4):
                offset = channel * 24
                seq = int.from_bytes(m[offset + 18 : offset + 20], "little")
                if not seq or m[offset + 18 : offset + 20] != n[offset + 18 : offset + 20]:
                    continue
                if int.from_bytes(m[offset : offset + 4], "little") != ptr + channel * 2048:
                    continue
                blocks.setdefault(seq, pcm[channel * 2048 : channel * 2048 + 2048])
            time.sleep(0.005)
        groups = []
        for index in sorted(blocks):
            if not groups or groups[-1][-1] + 1 != index:
                groups.append([])
            groups[-1].append(index)
        if not groups:
            return
        best = max(groups, key=len)
        samples = b"".join(blocks[i] for i in best)
        data = array.array("h", samples)
        meta["pcm"] = {
            "count": len(blocks),
            "longest": len(best),
            "peak": max(map(abs, data)),
            "energy": sum(x * x for x in data) / len(data),
            "zero": data.count(0),
            "samples": len(data),
        }
        with wave.open(str(out / "pcm.wav"), "wb") as w:
            w.setparams((2, 2, 44100, 0, "NONE", "not compressed"))
            w.writeframes(samples)

    def pad(seq):
        f = SD / "stage7_pad.txt"
        if f.exists():
            return False
        tmp = SD / "pending.txt"
        tmp.write_text(
            seq if isinstance(seq, str) else "".join(f"{key} {duration}\n" for key, duration in seq)
        )
        tmp.replace(f)
        return True

    last_state = None
    last_shot = -20
    last_log = -20
    last_pad = -20
    game = None
    good = 0
    rows = []
    selected = False
    go = False
    next_shot = 0
    captures = set()
    try:
        while proc.poll() is None and (now := time.monotonic() - start) < a.timeout:
            try:
                if not selected:
                    procs = c.process_list()
                    if not procs:
                        raise RuntimeError("No Azahar process yet")
                    if len(procs) != 1:
                        raise RuntimeError("Expected exactly one Azahar applet")
                    c.set_process(next(iter(procs)))
                    selected = True
                    print("Azahar RPC connected", flush=True)
                r = state()
                if not (0 <= r["game_state"] <= 35):
                    raise RuntimeError("invalid state")
                r.update(t=round(now, 3))
                rows.append(r)
                good += 1
            except Exception as e:
                if now - last_log >= 4:
                    print("waiting", round(now, 2), str(e), flush=True)
                    last_log = now
                time.sleep(0.2)
                continue
            if a.stereo is not None:
                for field in ("stereo_strength", "stereo_screen"):
                    if field in sy:
                        r[field] = struct.unpack("<f", raw(field))[0]
            gs = r["game_state"]
            if gs != last_state or now - last_log > (20 if gs == 6 else 4):
                print(
                    {
                        k: r[k]
                        for k in (
                            "t",
                            "game_state",
                            "game_step",
                            "map",
                            "room",
                            "flash",
                            "input_polls",
                            "ab_n",
                            "started",
                            "starved",
                            "room_config",
                            "room_flags",
                            "stereo_strength",
                            "stereo_screen",
                            "stereo_pair",
                            "room_active",
                            "room_count",
                            "player_x",
                            "player_z",
                        )
                        if k in r
                    },
                    flush=True,
                )
                last_log = now
                try:
                    r.update(emu=c.perf_stats())
                except Exception:
                    pass
            interval = {7: .65, 9: 1.5, 10: .55, 20: .55, 11: 2}.get(gs, 7) if a.stereo is not None else 7
            if gs != last_state or (gs != 6 and now - last_shot > interval and a.mode != 8):
                shot(f"{len(rows):04d}-state-{gs}")
                last_shot = now
            last_state = gs
            if game is not None and (a.items or a.map):
                if not go and now - game > 2:
                    go = pad(
                        [(1024, 7), (0, 18)] if a.carousel else
                        [(1, 8), (0, 128), (1, 8), (0, 75), (4 if a.map else 1024, 7), (0, 30)]
                    )
                # The inventory transition can consume a queued cancel button.
                # Wait until we actually observe the destination state.
                if gs == (15 if a.map else 14):
                    entered = meta.setdefault("menu_entered", now)
                    if a.carousel and now - entered >= 1.8 and "started_wheel" not in meta:
                        if pad([(16, 90), (0, 30), (32, 6), (0, 36)]):
                            meta["started_wheel"] = now
                    if now - entered >= (8 if a.carousel else 5) and now - meta.get("menu_cancel", 0) > 4:
                        if pad([(4 if a.map else 1, 8), (0, 28)]):
                            meta["menu_cancel"] = now
                if now - game >= meta.get("item_next", 1):
                    item = meta.get("item_next", 1)
                    meta["item_next"] = item + 1
                    shot(f'items-{item:02d}-sys-{r["player_state"]}-light-{r.get("flash")}')
            if a.text_preview and gs==18:
                # Navigate with the emulated controller and allow time for fades.
                polls=r["input_polls"]
                if "options_at" not in meta:
                    meta["options_at"]=polls
                phase=meta.get("preview_phase",0)
                if not phase and r["game_step"]==1 and polls-meta["options_at"]>220:
                    buttons=[64,2,64,64,64,2]
                elif phase==1 and r.get("game_text_preview")==1:
                    buttons=[16]
                elif phase==2 and r.get("game_text_preview")==2:
                    buttons=([128,32,32] if a.new else [])+[128,16,128,16,16]
                elif phase==3 and r.get("game_text_preview")==2:
                    buttons=[1]
                elif phase==4 and not r.get("game_text_preview"):
                    buttons=[]
                else:
                    buttons=None
                if buttons is not None and polls>meta.get("preview_next",0):
                    shot("preview-%d"%phase)
                    if not buttons:
                        meta["final"]=r
                        break
                    steps=[pair for key in buttons for pair in [(key,5),(0,17)]]
                    if pad(steps):
                        meta["preview_next"]=polls+22*len(buttons)+40
                        meta["preview_phase"]=phase+1
            if gs == 7 and r.get("input_title_age", 0) > 80 and now - last_pad > 1:
                if a.text_preview:
                    # The pending title fade can be longer than a second.
                    # Don't confirm Exit as soon as Options appears.
                    if now < meta.get("preview_wait",0):
                        continue
                    key = 128 if r.get("g_MainMenu_SelectedEntry") != 3 else 2
                elif a.new_game:
                    key = 128 if r.get("g_MainMenu_SelectedEntry") != 2 else 2
                else:
                    key = 64 if r.get("g_MainMenu_SelectedEntry") != 0 else 2
                if pad([(key, 6), (0, 14)]):
                    last_pad = now
                    if a.text_preview and key==2:
                        meta["preview_wait"]=now+5
            if gs == 8 and now - last_pad > 0.4:
                if pad([(2, 6), (0, 16)]):
                    last_pad = now
            scripted=a.new_game or a.scenario in ("cafe-talk", "cafe-door", "hospital-talk", "lisa-story","nowhere")
            if gs == 11 and (r["player_state"] == 0 or (scripted and r["player_state"]==10)) and r["game_step"] >= 2:
                if game is None:
                    game = now
                    firstpoll = r["input_polls"]
                    meta["first_poll"] = firstpoll
                    print("gameplay", r.get("map"), r.get("room"), flush=True)
                    (out / "entry.json").write_text(json.dumps(r, indent=2))
                r["poll"] = r["input_polls"] - firstpoll
                if a.mask and r.get("room_flags", 0) == 7:
                    segment = r["poll"] // 107
                    if segment not in meta.get("mask_done", []) and r["poll"] > 15:
                        try:
                            mask(r)
                            meta.setdefault("mask_done", []).append(segment)
                        except Exception as e:
                            meta["mask_failure"] = str(e)
                            a.mask = False
                if a.mode == 8 and 0 < r.get("ab_n", 0) < 288 and not r.get("ab_status"):
                    index = r["ab_n"] - 1
                    audio_trial = r.get("ab_trial") == 5
                    width = 36 if audio_trial else 18
                    mode = r.get("ab_mode", r["room_flags"])
                    slots = (12, 20, 29) if audio_trial else ((6, 11, 15) if mode in (0, 7) else (11,))
                    candidates = [s for s in slots if s <= index % width]
                    if candidates and (index // width, candidates[-1]) not in captures:
                        captures.add((index // width, candidates[-1]))
                        r["shot"] = f"ab-{index:03d}-mode-{mode}"
                        shot(r["shot"])
                        r["ab_after"] = word("ab_n")
                        if "camera" in r:
                            r["camera_after"] = struct.unpack(
                                "<3i3h", raw("vwViewPointInfo", 18, 0x70)
                            )
                        (out / "last.json").write_text(json.dumps(r, indent=2))
                elif now - game >= next_shot:
                    r["shot"] = "idle-" + str(next_shot)
                    shot(r["shot"])
                    next_shot += 2 if a.scenario=="lisa-story" else 3 if a.mode != 8 else 10
                    if "camera" in r:
                        r["camera_after"] = struct.unpack("<3i3h", raw("vwViewPointInfo", 18, 0x70))
                    (out / "last.json").write_text(json.dumps(r, indent=2))
                if now - game > 6 and a.mode != 8 and "audio_tried" not in meta:
                    meta["audio_tried"] = True
                    try:
                        audio()
                    except Exception as e:
                        meta["audio_failure"] = str(e)
                if (a.scenario=="cafe-door" and not go and r.get("ab_trial")==6
                    and r.get("ab_n",0)>12 and now-game>2 and r["player_state"]==0):
                    if a.exact_fast and "mix_requested" not in meta:
                        # From Resume, up ten rows wraps to Sound. Right
                        # selects Exact fast in the fresh test profile.
                        if pad([(8,9),(0,10)]+[(64,4),(0,5)]*10+[(16,5),(0,16),(1,3),(0,14)]):
                            meta["mix_requested"] = now
                    elif not a.exact_fast or r.get("mix_profile")==1:
                        go = pad([(2, 8), (0, 20)])
                if a.map_chords and not go and now-game>3:
                    mod=4 if a.new else 8
                    cmds=[(mod,4),(mod|64,4),(0,6),(mod|32,4),(0,6),(mod|16,4),(0,6)]
                    go=pad(cmds+[(8,5),(0,100),(1,5),(0,12)])
                if a.map_chords and go and now-game>5 and "checked_menu" not in meta:
                    shot("map-menu")
                    meta["checked_menu"]=True
                if a.cycle_cameras:
                    # USA has 23 rows. From Resume go up eight to Camera.
                    # Switch to TPS and edit inversion. Return to
                    # Original, then reselect TPS without editing anything.
                    steps=meta.setdefault("profile_steps",[])
                    if len(steps)<3 and now-game>3 and (not steps or now-steps[-1]>9):
                        key=32 if len(steps)==1 else 16
                        moves=[(64,4),(0,5)]*8+[(key,4),(0,7)]
                        if not steps:
                            moves+=[(128,4),(0,5),(128,4),(0,5),(16,4),(0,7)]
                        # Merge consecutive releases to fit the 32-row pad buffer.
                        moves[-1]=(0,49)
                        if pad([(8,9),(0,12)]+moves+[(1,4),(0,20)]):
                            steps.append(now)
                    if len(steps)>meta.get("profile_shots",0) and now-steps[-1]>2:
                        shot("profile-%d"%len(steps))
                        meta["profile_shots"]=len(steps)
                if a.cycle_spu or a.cycle_fps:
                    elapsed=now-game
                    steps=meta.setdefault("presses",[])
                    if len(steps)<(5 if a.cycle_spu else 1) and elapsed>3 and (not steps or elapsed>steps[-1]+7.5):
                        moves=[(64,4),(0,5)]*10 if a.cycle_spu else [(128,4),(0,5)]*2
                        if pad([(8,9),(0,10)]+moves+[(16,5),(0,76),(1,3),(0,14)]):
                            steps.append(elapsed)
                    if len(steps)>meta.get("menu_shots",0) and elapsed>steps[-1]+1.25:
                        shot("menu-%d"%len(steps))
                        meta["menu_shots"]=len(steps)
                if a.camera_run and not go and now-game>3:
                    go=pad([(1<<27,18),(0,14),(64|2048,430),(0,40)])
                if a.reticle_menu and not go and now-game>3:
                    go=pad([(8,9),(0,12)]+[(64,4),(0,5)]*9+[(16,5),(0,105),(1,4),(0,20)])
                if a.street5 and not go and now - game > 3:
                    go = pad("MOVE -105895 48109 831 780\n")
                if a.walk and not go and now - game > 8:
                    go = pad("MOVE -390967 -314347 3627 720\n")
                if a.cross and a.new and a.camera and not meta.get("tilted") and now-game>3:
                    meta["tilted"]=pad([(1<<27,18),(0,15)])
                if a.cross and not go and now - game > 8:
                    go = pad("MOVE -446464 -317995 1024 900\n")
                if a.cross and go and r.get("room") == 6 and "crossed" not in meta:
                    meta["crossed"] = r
                    shot("crossed")
                if (
                    a.cross
                    and "crossed" in meta
                    and "back" not in meta
                    and now - meta["crossed"]["t"] > 3
                ):
                    if pad("MOVE -395861 -317995 3786 900\n"):
                        meta["back"] = now
                if a.cross and "back" in meta and "returned" not in meta and r.get("room") == 4:
                    meta["returned"] = r
                    shot("returned")
                if a.mode == 8 and r.get("ab_status") == 1 and list(SD.glob("AB_*.txt")):
                    shot("game")
                    meta["final"] = r
                    break
                if a.mode == 10 and now - game > a.runtime:
                    if not list(SD.glob("AB_*.txt")):
                        if scripted and (r.get("ab_trial")!=6 or not r.get("ab_n")):
                            shot("game")
                            meta["final"]=r
                            meta["route_not_armed"]=True
                            break
                        if now - meta.get("requested", 0) > 4 and pad([(768, 10), (0, 10)]):
                            meta["requested"] = now
                        time.sleep(0.12)
                        continue
                if a.mode != 8 and now - game > a.runtime:
                    shot("game")
                    meta["final"] = r
                    break
            time.sleep(0.12)
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=10)
        meta.update(samples=good, duration=time.monotonic() - start)
        reports = sorted(SD.glob("AB_*.txt"),key=lambda path:path.stat().st_mtime_ns)
        if (SD/"fmv_last.txt").is_file():shutil.copyfile(SD/"fmv_last.txt",out/"fmv_last.txt")
        if (SD/"native_settings.cfg").is_file():shutil.copyfile(SD/"native_settings.cfg",out/"native_settings.cfg")
        for f in reports:
            shutil.copyfile(f, out / f.name)
        log = APP / "user/log/azahar_log.txt"
        if log.is_file():
            shutil.copyfile(log, out / log.name)
        ok = "final" in meta and meta["final"].get("game3ds_is_new") == int(a.new)
        if a.cycle_cameras and ok:
            states=[(r["camera_mode"],r["camera_invert"],r["run_mode"]) for r in rows
                    if r.get("game_state")==11 and r.get("alt_active")==r["camera_mode"]]
            i=0
            for entry in [(0,0,0),(1,1,0),(0,0,0),(1,1,0)]:
                if entry not in states[i:]:
                    ok=False
                    break
                i=states.index(entry,i)+1
            ok=ok and meta["final"].get("start_resumes")==3 and (SD/"controls.dat").is_file()
        elif "camera_mode" in sy:
            ok = ok and meta["final"].get("camera_mode") == (a.camera if a.new else 0)
            if a.camera and a.new and not a.new_game:
                ok = ok and any(r.get("alt_active") == 1 for r in rows)
        ok = ok and meta["final"].get("started") == 1
        if a.text_preview:
            cfg=(out/"native_settings.cfg").read_text().splitlines()
            ok=ok and meta.get("preview_phase")==4 and "text=3,0,0" in cfg and ("text=1,1,2" if a.new else "text=3,1,2") in cfg
        elif a.mode in (8, 10):
            ok = (
                ok
                and len(reports) == 1
                and reports[0].read_bytes().rstrip().endswith(b"complete=1")
            )
        if ok and a.fps is not None and not a.text_preview:
            import csv
            lines = reports[-1].read_text().splitlines()
            frames = csv.DictReader(lines[lines.index("csv_begin")+1:lines.index("csv_end")])
            caps = sorted({int(row["cap"]) for row in frames if row["state"] == "11"})
            meta["caps_observed"] = caps
            ok = 0 in caps if a.cycle_fps else caps == [a.fps]
            if a.scenario in ("cafe-talk", "cafe-door", "hospital-talk", "lisa-story"):
                target_map, target_room = map(str, POSES[a.scenario][:2])
                csv_rows=csv.DictReader(lines[lines.index("csv_begin")+1:lines.index("csv_end")])
                meta["cutscene_frames"]=sum(r["map"]==target_map and r["room"]==target_room and
                    r["state"]=="11" and r["cutscene"]=="1" for r in csv_rows)
                ok = ok and meta["cutscene_frames"]>=10
        if a.camera_run or (a.cross and a.new and a.camera):
            held=[r for r in rows if r.get("game_state")==11 and r.get("alt_pitch",0)<0 and r.get("alt_active")]
            if held and "final" in meta:
                meta["tilt_range"]=[min(r["alt_pitch"] for r in held),meta["final"]["alt_pitch"]]
                meta["run_span"]=max(max(r[k] for r in held)-min(r[k] for r in held) for k in ("player_x","player_z"))
                meta["run_rooms"]=sorted({r["current_room"] for r in held})
            ok=ok and bool(held) and meta["run_span"]>4096 and meta["tilt_range"][0]==meta["tilt_range"][1]
        if a.reticle_menu:
            ok=ok and meta["final"].get("game_reticle")==1 and "reticle=1" in (out/"native_settings.cfg").read_text().splitlines()
        if a.street5:
            ok = ok and any(r.get("room")==5 and r.get("player_x",-310716)>-260716 for r in rows)
        if a.cross:
            ok = ok and "crossed" in meta and "returned" in meta
        if a.items or a.map:
            expected = 15 if a.map else 14
            ok = ok and any(r["game_state"] == expected for r in rows)
            if a.carousel:
                menu = [r for r in rows if r["game_state"] == 14]
                changes = [r.get("g_Inventory_SelectedItemIdx") for r in menu]
                meta["distinct_items"] = len(set(changes))
                ok = ok and "started_wheel" in meta and meta["distinct_items"] >= 3
                ok = ok and menu[-1].get("g_Inventory_ScrollTransitionTimer") == 0
                ok = ok and meta["final"]["game_state"] == 11
            else:
                ok = ok and any(r.get("flash") == 0 and "poll" in r for r in rows)
                ok = ok and meta["final"].get("flash") == 1
        if a.map_chords and ok:
            cfg=(out/"native_settings.cfg").read_text().splitlines()
            ok=all(k in cfg for k in ("brightness=5","map_invert=1","map_enabled=0"))
            ok=ok and meta["final"].get("start_pauses")==meta["final"].get("start_resumes")==1
        if a.new and ok and not a.text_preview:
            # The rolling CSV only keeps the last 720 frames. Include live
            # RPC observations for profile switches before that interval.
            values=list(csv.DictReader(lines[lines.index("csv_begin")+1:lines.index("csv_end")]))
            modes={(int(v["mix_profile"]),int(v["spu_mode"])) for v in values}
            modes.update((z["mix_profile"],z["spu_test_mode"]) for z in rows
                         if z.get("room_flags")==7 and "mix_profile" in z and not z.get("paused",0)&1)
            final=meta["final"]
            meta["profiles"]=sorted(modes)
            ok=ok and "new=1" in lines and "spu_core_affinity=2" in lines and "xa_core_affinity=3" in lines
            ok=ok and any(int(v["submitted"]) for v in values) and any(int(v["rendered"]) for v in values)
            if a.exact_fast:
                ok = ok and (1, 0) in modes and final.get("mix_profile") == 1
            if a.cycle_spu:
                ok=ok and {(0,0),(1,0),(2,0),(2,1),(2,2)} <= modes and final.get("start_resumes")==5
            if a.cycle_fps:
                ok=ok and "fps=0" in (out/"native_settings.cfg").read_text().splitlines()
        if a.scenario == "midwich":
            arena = [r for r in rows if r.get("map") == 8 and r["game_state"] == 11]
            meta["intro"] = any(r.get("fire") and not r["intro_done"] for r in arena)
            meta["fight"] = any(r.get("npc0") == 14 and r["intro_done"]
                                and r["player_state"] == 0 for r in arena)
            ok = ok and meta["intro"] and meta["fight"]
        meta["completed"] = bool(ok)
        (out / "results.json").write_text(json.dumps(meta, indent=2))
        (out / "telemetry.jsonl").write_text("".join(json.dumps(r) + "\n" for r in rows))
        print("Completed" if ok else "Incomplete", out, flush=True)
    if not ok:
        raise SystemExit(1)


if __name__ == "__main__":
    run()
