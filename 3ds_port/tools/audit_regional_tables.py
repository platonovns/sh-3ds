"""Compare checked-in region tables to each disc's own PS-X executable.
Read-only; accepts BIN paths for USA, PAL, Japan, in that order.
"""
import re, struct, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
ROW = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+),\s*(\d+),\s*(\d+),\s*FN\(([^)]*)\),\s*(\d+)\s*\}")
def table(name):
    out = []
    for m in ROW.finditer((ROOT / ('src/main/filetable.c.' + name + '.inc')).read_text()):
        chars = re.findall(r"'(.)'", m[4])
        if len(chars) != 8: raise ValueError('bad table name')
        packed = [sum(((ord(c)-32)&63) << (6*i) for i,c in enumerate(chars[k:k+4])) for k in (0,4)]
        out.append((int(m[1],0),int(m[2]),int(m[3]),*packed,int(m[5])))
    return out

def encoded(e):
    lba, blocks, path, a, b, typ = e
    return struct.pack('<III', lba | blocks << 19, path | a << 4, b | typ << 24)

def check(path, region, expected):
    with open(path,'rb') as f:
        def sector(n):
            f.seek(n*2352+24); data=f.read(2048)
            if len(data)!=2048: raise ValueError('short image')
            return data
        pvd=sector(16)
        if pvd[:7] != b'\x01CD001\x01': raise ValueError('invalid PVD')
        root=sector(struct.unpack_from('<I',pvd,158)[0]); off=0; exe=None
        while off < 2048 and root[off]:
            n=root[off]; name=root[off+33:off+33+root[off+32]]
            if name.startswith((b'SLUS_',b'SLES_',b'SLPM_',b'SLPS_')):
                exe=(struct.unpack_from('<I',root,off+2)[0],struct.unpack_from('<I',root,off+10)[0]); break
            off += n
        if exe is None: raise ValueError('boot EXE absent')
        data=b''.join(sector(exe[0]+i) for i in range((exe[1]+2047)//2048))[:exe[1]]
    anchor=b''.join(encoded(e) for e in expected[:4]); pos=data.find(anchor)
    if pos < 0: raise ValueError(f'{region}: first four entries do not match')
    actual=data[pos:pos+len(expected)*12]
    wanted=b''.join(map(encoded,expected))
    mismatch=[i for i in range(len(expected)) if actual[i*12:i*12+12]!=wanted[i*12:i*12+12]]
    print(f'{region}: offset={pos:#x}, entries={len(expected)}, mismatches={len(mismatch)}')
    if mismatch: raise ValueError(f'{region}: table mismatch, first IDs: {mismatch[:10]}')
if len(sys.argv)!=4: raise SystemExit('usage: audit_regional_tables.py USA.bin PAL.bin JAPAN.bin')
for p,r,t in zip(sys.argv[1:],('USA','EUR','JAP1'),('USA','EUR','JAP1')): check(p,r,table(t))
