import hashlib, struct, sys
from pathlib import Path

SYNC = b'\x00' + b'\xff' * 10 + b'\x00'
for arg in sys.argv[1:]:
    p = Path(arg)
    size = p.stat().st_size
    if size % 2352:
        print(f'{p.name}: invalid length {size}'); continue
    sha = hashlib.sha256(); bad_sync = bad_mode = bad_subheader = 0
    with p.open('rb') as f:
        while chunk := f.read(2352 * 1024):
            sha.update(chunk)
            for i in range(0, len(chunk), 2352):
                s = chunk[i:i+2352]
                bad_sync += s[:12] != SYNC
                bad_mode += s[15] != 2
                bad_subheader += s[16:20] != s[20:24]
        def data(lba):
            f.seek(lba * 2352 + 24); return f.read(2048)
        pvd = data(16)
        if pvd[:7] != b'\x01CD001\x01':
            print(f'{p.name}: invalid ISO9660 PVD'); continue
        root = struct.unpack_from('<I', pvd, 158)[0]
        root_bytes = struct.unpack_from('<I', pvd, 166)[0]
        entries = []
        for lba in range(root, root + (root_bytes + 2047)//2048):
            sector = data(lba); off = 0
            while off < 2048 and sector[off]:
                n = sector[off]
                if n < 34 or off + n > 2048 or 33 + sector[off+32] > n:
                    raise ValueError(f'{p.name}: invalid directory record')
                name = sector[off+33:off+33+sector[off+32]].decode('ascii', 'replace')
                if name.startswith(('SLUS_', 'SLES_', 'SLPM_', 'SLPS_')):
                    loc, length = struct.unpack_from('<I', sector, off+2)[0], struct.unpack_from('<I', sector, off+10)[0]
                    exe = data(loc)
                    entries.append((name, loc, length, exe[:8] == b'PS-X EXE', hex(struct.unpack_from('<I', exe, 28)[0])))
                off += n
    print(f'{p.name}: bytes={size}, sectors={size//2352}, sha256={sha.hexdigest()}')
    print(f'  invalid sync={bad_sync}, non-mode2={bad_mode}, unequal XA subheaders={bad_subheader}')
    print(f'  boot executables: {entries}')
