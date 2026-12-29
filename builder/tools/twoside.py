#!/usr/bin/env python3
"""Draw every material of a converted room two-sided (rooms whose walls were modelled facing outward). usage: twoside.py in.hdr out.hdr"""
import sys, struct
b = bytearray(open(sys.argv[1], 'rb').read()); assert b[:4] == b'HDKR'
off, n = struct.unpack_from('<2I', b, 68 + 8)
for i in range(n): b[off + 8 * i + 3] |= 1          # material: s16 texture, u8 alpha, u8 flags (bit 0 = two-sided)
open(sys.argv[2], 'wb').write(b); print(sys.argv[2], n, 'materials two-sided')
