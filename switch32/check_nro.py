#!/usr/bin/env python3
"""check_nro.py NRO NSP -- exits 0 when the NRO's romfs carries exactly NSP as
vita3k32.nsp (and has assets/.stamp), else prints why and exits 1."""
import struct, sys

def romfs_files(nro):
    nro_size = struct.unpack_from('<I', nro, 0x18)[0]
    if nro[nro_size:nro_size + 4] != b'ASET':
        sys.exit('no asset section')
    romfs_off = struct.unpack_from('<Q', nro, nro_size + 0x28)[0]
    base = nro_size + romfs_off
    dirtab, dirtabsz = struct.unpack_from('<QQ', nro, base + 0x18)
    ftab, ftabsz = struct.unpack_from('<QQ', nro, base + 0x38)
    data = struct.unpack_from('<Q', nro, base + 0x48)[0]
    dirs, p = {}, 0
    while p < dirtabsz:
        parent = struct.unpack_from('<I', nro, base + dirtab + p)[0]
        nlen = struct.unpack_from('<I', nro, base + dirtab + p + 0x14)[0]
        dirs[p] = (parent, nro[base + dirtab + p + 0x18:base + dirtab + p + 0x18 + nlen].decode())
        p += 0x18 + ((nlen + 3) & ~3)
    files, p = {}, 0
    while p < ftabsz:
        parent = struct.unpack_from('<I', nro, base + ftab + p)[0]
        off, size = struct.unpack_from('<QQ', nro, base + ftab + p + 8)
        nlen = struct.unpack_from('<I', nro, base + ftab + p + 0x1C)[0]
        name = nro[base + ftab + p + 0x20:base + ftab + p + 0x20 + nlen].decode()
        prefix = []
        d = parent
        while d:
            prefix.append(dirs[d][1]); d = dirs[d][0]
        full = '/'.join(list(reversed(prefix)) + [name])
        files[full] = nro[base + data + off:base + data + off + size]
        p += 0x20 + ((nlen + 3) & ~3)
    return files

files = romfs_files(open(sys.argv[1], 'rb').read())
nsp = open(sys.argv[2], 'rb').read()
if files.get('vita3k32.nsp') != nsp:
    sys.exit('the NRO does not carry this core build')
if 'assets/.stamp' not in files:
    sys.exit('the NRO has no assets stamp')
print(f'NRO carries this core ({len(nsp)} bytes) and {sum(k.startswith("assets/") for k in files)} asset files')
