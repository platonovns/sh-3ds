"""Run with python3 spawn_arm.py game.elf (unstripped ARM ELF, Unicorn 2).

Exercise the linked room scanner and distance checks with real map tables.
Isolate each slot, assuming loaded terrain and no scripted spawn overrides.
Offsets describe the 3DS ABI with the expanded NPC array.
"""
import struct
import sys
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_SP
from azahar_room.room import syms

elf = Path(sys.argv[1])
data = elf.read_bytes()
symbols = syms(elf)
assert 'D_800C4414' in symbols and not any(n.endswith('_D_800C4414') for n in symbols)
assert symbols['g_SysWork'][1] == 38584
cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
cpu.mem_map(0x100000, 0x3000000)
ph = struct.unpack_from('<I', data, 28)[0]
stride, count = struct.unpack_from('<HH', data, 42)
for i in range(count):
    kind, off, addr, _, size = struct.unpack_from('<5I', data, ph + stride*i)
    if kind == 1 and size:
        cpu.mem_write(addr, data[off:off+size])


def put(addr, value):
    cpu.mem_write(addr, struct.pack('<I', value & 0xffffffff))


def word(addr):
    return int.from_bytes(cpu.mem_read(addr, 4), 'little')


def scan(late, ticks):
    put(symbols['g_VBlanks'][0], ticks)
    cpu.reg_write(UC_ARM_REG_R0, int(late))
    cpu.reg_write(UC_ARM_REG_SP, 0x3000000)
    cpu.reg_write(UC_ARM_REG_LR, 0x2f00000)
    cpu.emu_start(symbols['Game_NpcRoomInitSpawn'][0], 0x2f00000, count=10000)
    return word(work + 0x91dc)


work = symbols['g_SysWork'][0]
save = 0x2e00000
put(symbols['g_SavegamePtr'][0], save)
cpu.mem_write(save + 0x263, b'\x10')  # Hard
for name in ('func_80037154', 'Collision_SurfaceGet'):
    put(symbols[name][0], 0xe12fff1e)  # bx lr
put(symbols['func_8008F914'][0], 0xe3a00001)  # mov r0, #1
put(symbols['func_8008F914'][0]+4, 0xe12fff1e)
slots = maps = 0
boss = False
for name, (hdr, size) in sorted(symbols.items(), key=lambda item: not item[0].startswith('map1_s05_')):
    if 'g_MapOverlayHeader_' not in name:
        continue
    maps += 1
    assert size == 4172
    put(symbols['g_pMapOverlayHeader'][0], hdr)
    put(hdr + 0x48, 0)
    if name.endswith('map7_s01'):
        # The Nowhere callback selects Puppet Nurse dynamically.
        cpu.mem_write(hdr+0x248, bytes([16]))
    for i in range(32):
        x, actor, _, flags, _, z = struct.unpack('<ibBbbi', cpu.mem_read(hdr+0x24c+12*i, 12))
        if not flags:
            continue
        mask = 1 << i
        actor = actor if actor > 0 else cpu.mem_read(hdr+0x248+i//16, 1)[0]
        if not actor:
            # Records with no automatic actor ID (e.g. scripted alley).
            assert name.endswith('map0_s00') and i in (0, 16, 17, 18), (name, i)
            continue
        slots += 1
        if name.startswith('map1_s05_') and i == 0:
            boss = True
            print('Midwich', x, z, actor, flush=True)
        for late, distance in ((False, 10), (True, 21)):
            for ticks in (1, 3, 4):
                put(work+0x91dc, 0)
                put(work+0x91e0, 0)
                put(work+0x91d0, 5)
                put(work+0x64, x)
                put(work+0x6c, z-distance*4096)
                put(save+0xb0, mask)
                put(work+0x91f4, 16)  # SysFlag_NoEnemySpawn
                assert scan(late, ticks) == 0
                put(work+0x91f4, 0)
                put(save+0xb0, 0)  # defeated
                assert scan(late, ticks) == 0
                put(save+0xb0, mask)
                if not late:
                    assert scan(True, ticks) == 0
                assert scan(late, ticks) == mask, (name, i, late, ticks)
                assert cpu.mem_read(work+0x1a0, 1)[0] == actor
                assert scan(late, ticks) == mask and word(work+0x91e0) == 1
assert maps == 39 and boss and slots
print(maps, 'map headers,', slots, 'spawn slots passed')
