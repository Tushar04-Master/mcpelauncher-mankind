#!/usr/bin/env python3
"""Count PLT stubs whose GOT slot has no relocation (corruption check).

Tooling for T1.7d: a PLT stub loads its target from a .got.plt slot, and
every slot a stub references must have a relocation (JUMP_SLOT/GLOB_DAT or a
RELATIVE) that the loader fills at load time. A stub whose slot has no
relocation keeps the file-time prefill and branches to it - on the corrupt
MC 1.26.45.1 libPlayFabMultiplayer.so that prefill is 0x404910 (the head of
.plt), which is exactly the recorded EXC_BAD_ACCESS. A legitimate toolchain
never emits such a stub; every healthy library scores 0.

Usage: check-elf-dangling-stubs.py <libfoo.so> [...]
"""
import struct, os, sys

def check(path):
    data = open(path, 'rb').read()
    e_shoff, = struct.unpack_from('<Q', data, 0x28)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from('<HHH', data, 0x3a)
    secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        name, stype, flags, addr, offset, size, link, info, align, entsize = \
            struct.unpack_from('<IIQQQQIIQQ', data, off)
        secs.append(dict(idx=i, name_off=name, type=stype, addr=addr,
                         offset=offset, size=size, link=link, entsize=entsize))
    shstr = secs[e_shstrndx]
    def sname(s):
        end = data.index(b'\0', shstr['offset'] + s['name_off'])
        return data[shstr['offset'] + s['name_off']:end].decode()
    for s in secs:
        s['name'] = sname(s)
    by = {s['name']: s for s in secs}
    reloc = set()
    for nm in ('.rela.plt', '.rela.dyn', '.rela.iplt'):
        if nm not in by:
            continue
        sec = by[nm]
        for off in range(sec['offset'], sec['offset'] + sec['size'], 24):
            r_off, = struct.unpack_from('<Q', data, off)
            reloc.add(r_off)
    gotplt = by.get('.got.plt')
    dangling = 0
    stubs = 0
    for pltnm in ('.plt', '.plt.sec', '.iplt'):
        if pltnm not in by:
            continue
        plt = by[pltnm]
        for i in range(plt['size'] // 16):
            a = plt['addr'] + i * 16
            o = plt['offset'] + i * 16
            w0, w1 = struct.unpack_from('<II', data, o)
            if (w0 & 0x9f000000) == 0x90000000 and (w0 & 0x1f) == 16:
                immlo = (w0 >> 29) & 3
                immhi = (w0 >> 5) & 0x7ffff
                imm = (immhi << 2 | immlo)
                if imm & (1 << 20):
                    imm -= 1 << 21
                page = (a & ~0xfff) + (imm << 12)
                if (w1 & 0xffc00000) == 0xf9400000 and ((w1 >> 5) & 0x1f) == 16 and (w1 & 0x1f) == 17:
                    slot = page + ((w1 >> 10) & 0xfff) * 8
                    stubs += 1
                    if slot not in reloc and gotplt and gotplt['addr'] <= slot < gotplt['addr'] + gotplt['size']:
                        dangling += 1
    return stubs, dangling

for p in sys.argv[1:]:
    s, d = check(os.path.expanduser(p))
    print(f"{os.path.basename(p)}: stubs={s} dangling={d}")