"""Build disposable Azahar inputs from an owner's USA disc, save and emulator."""

import hashlib
import shutil
import struct
from functools import reduce
from operator import xor

# Coordinates are Q19.12 positions and a rotation of 4096 units per turn.
POSES = {
    # MAP1_S02 point 41. Enter the lift through the original touch event.
    "midwich": (5, 2, 222003, -245760, 0),
    # MAP7_S00, point 5. Start inside the automatic elevator trigger.
    "nowhere": (39, 0, 234291, -569344, 3072),
    # map4_s01_MAP_POINTS[14] and old hardware session 000002456B70190E frame 495.
    "lisa-story": (26,3,235929,575488,1024),
    # Old hardware route 934ea7857ff. Test a dense outdoor fog view.
    "10-2": (10, 2, -559380, -136983, 1517),
    # Old 3DS route 317c578c41e. Final stationary pose, turnaround and approach.
    "33-18": (33, 18, -663188, -273633, 1827),
    "33-18turn": (33, 18, -650058, -247787, 954),
    "33-19": (33, 19, -587557, -239507, 2842),
    # Old 3DS route 9e4bb2d79e1. Reproduce the pose on a disposable save.
    "16-3": (16, 3, 402047, 412789, 995),
    "16-5": (16, 5, 81024, 73367, 4031),
    "16-1": (16, 1, 98076, 597254, 4075),
    "30-9": (30, 9, 81197, -414750, 1209),
    "3-23": (3, 23, -73711, -260694, 3179),
    "24-5crowd": (24, 5, -310716, 25460, 1537),
    "24-1slow": (24, 1, -503843, -215757, 3749),
    "24-6slow": (24, 6, -507951, -307445, 1903),
    "29-13": (29, 13, -375655, -285740, 3235),
    "29-4": (29, 4, 207723, -153483, 828),
    "15-3": (15, 3, 395740, 415942, 370),
    # HP1F03 DMS event from hardware route fa496485575.
    "hospital-talk": (15, 3, 391952, 415664, 1248),
    # Old hardware session 0000001A8E127F9E. Cafe uses the supplied save pose.
    "0-3": (0, 3, -24912, 630003, 2048),
    "1-36": (1, 36, None, None, None),
    "cafe-talk": (1, 36, None, None, None),
    "cafe-door": (1, 36, None, None, None),
    "24-4": (24, 4, -398523, -322865, 3950),
    "24-4b": (24, 4, -390967, -314347, 3627),
    "24-4e": (24, 4, -395861, -317995, 3786),
    "24-4combat": (24, 4, -398144, -308044, 3844),
    "24-4hw": (24, 4, -398144, -308044, 3844),
    "24-4be": (24, 4, -390967, -314347, 3627),
    "24-15": (24, 15, 597700, -64878, 3980),
}


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def syms(elf):
    """ELF32 little-endian symbol locations in an unstripped devkitARM build."""
    data = elf.read_bytes()
    if data[:6] != b"\x7fELF\1\1":
        raise ValueError("Expected an ELF32 little-endian executable")
    pos = struct.unpack_from("<I", data, 32)[0]
    n = struct.unpack_from("<H", data, 48)[0]
    sections = [struct.unpack_from("<10I", data, pos + i * 40) for i in range(n)]
    result = {}
    for section in sections:
        if section[1] != 2:
            continue
        strings = sections[section[6]][4]
        for offset in range(section[4], section[4] + section[5], section[9]):
            name, addr, size, *_ = struct.unpack_from("<IIIBBH", data, offset)
            if not addr or not name:
                continue
            start = strings + name
            symbol = data[start : data.index(0, start)].decode("ascii", "replace")
            result[symbol] = addr, size
    return result


def seal(data):
    value = reduce(xor, data[:-4])
    data[-4:] = bytes((value, value, 220, 220))
    return data


def card(source, block, slot, scenario):
    """Return one derived USA card in memory. Arguments use one-based numbering."""
    if not (1 <= block <= 15 and 1 <= slot <= 11):
        raise ValueError("Expected MC block 1..15 and slot 1..11")
    data = bytearray(source.read_bytes())
    entry = block * 128
    base = block * 8192
    if (
        len(data) != 131072
        or data[:2] != b"MC"
        or data[entry] != 0x51
        or data[entry + 10 : entry + 24] != b"BASLUS-00707SI"
        or data[base : base + 2] != b"SC"
    ):
        raise ValueError("Expected an allocated USA Silent Hill block in a raw 128 KiB card")
    idx = slot - 1
    meta = data[base + 516 + idx * 12 : base + 528 + idx * 12]
    rec = data[base + 896 + idx * 640 : base + 896 + (idx + 1) * 640]
    if rec != seal(rec.copy()) or rec[164] >= 45 or rec[165] >= 128:
        raise ValueError("Invalid slot checksum, map or room")
    source_room = tuple(rec[164:166])
    if scenario in ("1-36", "cafe-talk", "cafe-door"):
        if source_room != (1, 36):
            raise ValueError("Use a save in the cafe (map 1, room 36)")
    elif scenario == "midwich":
        if source_room != (5, 9) or rec[0x177] & 1 or rec[0x178] & 0x1e:
            raise ValueError("Use a pre-lift Otherworld school save at 5/9")
    elif scenario == "10-2":
        if source_room != (10, 37):
            raise ValueError("Use the earlier save at 10/37 for the fog route")
    elif scenario in ("29-4", "29-13"):
        if source_room != (29, 14):
            raise ValueError("Use a save in 29/14 for the sewer route")
    elif scenario.startswith("33-"):
        if source_room != (34, 19):
            raise ValueError("Use the first save in 34/19 for the 33/18 route")
    elif scenario.startswith("16-"):
        if source_room != (16, 1):
            raise ValueError("Use the earlier hospital save at 16/1 to keep its event flags")
    elif scenario not in ("saved", "0-3", "nowhere") and source_room != (23, 11):
        raise ValueError("Use a valid saved game at 23/11 before the Otherworld transition")
    if scenario in ("cafe-talk", "cafe-door"):
        def event(bit):
            return rec[0x168+bit//8] & (1 << (bit%8))
        if not (event(39) and event(40) and event(49)) or event(48):
            raise ValueError("Use the early cafe save after the first conversation")
        if scenario == "cafe-talk":
            rec[0x168+40//8] &= ~1
            rec[0x168+49//8] &= ~2
        else:
            # Door event on hardware route 934ea7857ff. B is pressed
            # after the rolling recorder starts on the disposable save.
            for bit in (35,36,38,41,42,43):
                rec[0x168+bit//8] |= 1 << (bit%8)
            for bit in (37,45,46,47,48,50,51,52):
                rec[0x168+bit//8] &= ~(1 << (bit%8))
            struct.pack_into("<ih", rec, 0x244, 4308, 3032)
            struct.pack_into("<i", rec, 0x24C, 1103443)
    elif scenario not in ("23-11", "1-36", "saved"):
        map_id, room, x, z, yaw = POSES[scenario]
        if scenario == "0-3":
            # Mirror GameBoot_SavegameInitialize and Game_SavegameResetPlayer
            # while retaining the selected slot's save metadata and difficulty.
            rec[:0xA4] = bytes(0xA4)
            rec[0:0xA0:4] = bytes([255]) * 40
            rec[0xA9:0xB0] = bytes((1, 0, 8, 2, 0, 0, 0))
            rec[0xB0:0x164] = bytes([255]) * (45 * 4)
            rec[0x164:0x260] = bytes(0x260 - 0x164)
            rec[0x168] = 1 << 1  # EventFlag_1 skips the opening cinematic.
            struct.pack_into("<i", rec, 0x240, 100 << 12)
            rec[0x260:0x27C] = bytes(3) + bytes([rec[0x263] & 0xF0]) + bytes(24)
        else:
            rec[172] = rec[172] | 2 if map_id in (15, 16) else rec[172] & ~2
        if scenario == "lisa-story":
            # test_block3_runtime.py profile and map4_s04_events_data.c event 3.
            # Only the disposable copy of 23/11 is altered.
            for bit in (132,134,146,164,165,166,176,179,181,182,195,196,197,198,210,211,224,237,238,294,295,296,297,306,337):
                rec[0x168+bit//8] |= 1 << (bit%8)
            for bit in (308,338):
                rec[0x168+bit//8] &= ~(1 << (bit%8))
        if scenario == "hospital-talk":
            # MAP3_S00 event 2 starts automatically after the FMV (196)
            # but before flag 197. Flag 198 hides the event's world object.
            if not (rec[0x168 + 196//8] & (1 << (196%8))):
                raise ValueError("Use a save after the Kaufmann FMV")
            for bit in (197, 198):
                rec[0x168 + bit//8] &= ~(1 << (bit%8))
        rec[164:166] = bytes([map_id, room])
        if scenario=="nowhere":
            for bit in (471,476):
                rec[0x168+bit//8] |= 1 << (bit%8)
            for bit in (472,473,475):
                rec[0x168+bit//8] &= ~(1 << (bit%8))
        struct.pack_into("<ih", rec, 0x244, x, yaw)
        struct.pack_into("<i", rec, 0x24C, z)
        if scenario in ("24-4e", "24-4be", "24-4hw"):
            struct.pack_into("<I", rec, 0xB0 + 4 * map_id, 0)

    # Keep one USA entry in FILE 1, slot 01. Other slots never reach the emulator.
    if data[138:152] != b"BASLUS-00707SI" or data[128] != 0x51:
        data[128:256] = data[entry : entry + 128]
        data[156:158] = b"00"
        data[255] = reduce(xor, data[128:255])
        data[8192:16384] = data[base : base + 8192]
    for i in range(2, 16):
        empty = bytearray(128)
        empty[0] = 160
        empty[8:10] = b"\xff\xff"
        empty[-1] = reduce(xor, empty)
        data[i * 128 : i * 128 + 128] = empty
    data[16384:] = b"\xff" * (len(data) - 16384)
    header = data[8704:8960]
    header[4:136] = meta + bytes(120)
    data[8704:8960] = seal(header)
    data[9088 : 9088 + 640] = seal(rec)
    data[9088 + 640 : 8192 + 0x1F00] = bytes(6400)
    return data


def setup(app, args):
    """Use only the supplied executable distribution. Never copy its user profile."""
    user = app / "user"
    sd = user / "sdmc/3ds/silenthill"
    src = args.azahar.resolve()
    data = card(args.card, args.block, args.slot, args.scenario)
    for folder in (
        sd,
        user / "config",
        user / "nand",
        user / "log",
        user / "screenshots",
        app / "scripting",
    ):
        folder.mkdir(parents=True, exist_ok=True)
    for name in ("sh1.bin", "sh1.cue"):
        shutil.copyfile(args.assets / name, sd / name)
    shutil.copyfile(src / "azahar.exe", app / "azahar.exe")
    for dll in src.glob("*.dll"):
        shutil.copyfile(dll, app / dll.name)
    shutil.copytree(src / "plugins", app / "plugins")
    shutil.copyfile(src / "scripting/AzaharRPC.py", app / "scripting/AzaharRPC.py")
    (sd / "memcard.mcr").write_bytes(data)
    settings = {
        "Data%20Storage": {
            "use_virtual_sd": "true",
            "use_custom_storage": "true",
            "sdmc_directory": (user / "sdmc").as_posix() + "/",
            "nand_directory": (user / "nand").as_posix() + "/",
        },
        "Core": {"use_cpu_jit": "true", "cpu_clock_percentage": 100},
        "System": {"is_new_3ds": "true" if getattr(args, "new", False) else "false"},
        "Renderer": {"graphics_api": 1, "resolution_factor": 1},
        "Debugging": {
            "enable_rpc_server": "true",
            "use_gdbstub": "false",
            "instant_debug_log": "true",
        },
        "Miscellaneous": {"log_filter": "*:Info"},
        "Audio": {"volume": 0},
        "UI": {
            "pause_when_in_background": "false",
            "check_for_update_on_start": "false",
            "first_start": "false",
            "confirm_before_closing": "false",
            "Paths\\screenshotPath": (user / "screenshots").as_posix() + "/",
        },
    }
    if getattr(args, "stereo", None) is not None:
        settings["Layout"] = {"render_3d": 1, "factor_3d": args.stereo}
    with (user / "config/qt-config.ini").open("w", encoding="utf-8") as f:
        for group, values in settings.items():
            f.write(f"[{group}]\n")
            for key, value in values.items():
                f.write(f"{key}\\default=false\n{key}={value}\n")
    return sd
