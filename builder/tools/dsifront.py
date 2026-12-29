#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: put the DSi-only parts of a homebrew .nds (ARM9i, ARM7i) into the unused space behind the header. GPL-3.0-or-later.
ndstool writes them at the very end of the file. The boot loaders on the DSi (TWiLight Menu's bootloader, fat.c) follow the SD card's
cluster chain with one card read per cluster and no cache, twice, before the game starts: with a 490 MB file that is 30,000 to 250,000
card reads on two white screens. In front it is none. usage: dsifront.py file.nds   (in place; does nothing when already done)"""
import struct, sys
def crc16(b):
    c = 0xffff
    for x in b:
        c ^= x
        for _ in range(8): c = c >> 1 ^ (0xa001 if c & 1 else 0)
    return c
def main(f):
    with open(f, 'r+b') as h:
        b = bytearray(h.read(0x4000)); u = lambda o: struct.unpack_from('<I', b, o)[0]
        if not b[0x12] & 2: print('no DSi parts'); return
        o9, n9, o7, n7 = u(0x1c0), u(0x1cc), u(0x1d0), u(0x1dc); p9 = 0x1000; p7 = (p9 + n9 + 0x1ff) & ~0x1ff
        if o9 < 0x4000: print('already in front'); return
        assert u(0x20) == 0x4000 and u(0x84) == 0x4000 and p7 + n7 <= 0x4000 and not any(b[0x1000:0x4000]), 'no room behind the header'
        h.seek(o9); d9 = h.read(n9); h.seek(o7); d7 = h.read(n7); assert len(d9) == n9 and len(d7) == n7
        b[p9:p9 + n9] = d9; b[p7:p7 + n7] = d7; struct.pack_into('<I', b, 0x1c0, p9); struct.pack_into('<I', b, 0x1d0, p7); struct.pack_into('<I', b, 0x210, o9)
        struct.pack_into('<H', b, 0x15e, crc16(b[:0x15e])); h.seek(0); h.write(b); h.truncate(o9)
        print('DSi parts moved from 0x%x / 0x%x to 0x%x / 0x%x' % (o9, o7, p9, p7))
main(sys.argv[1])
