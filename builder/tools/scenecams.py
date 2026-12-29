#!/usr/bin/env python3
"""scenecams.py <hds dir> : camera paths of the converted scenes (.hds). load(f) -> frames, origin, [(eye, at, fovy radians, cut)], characters. GPL-3.0"""
import struct, sys, glob, os, math
def load(f):
    d = open(f, 'rb').read(); fr, nc, _, v, vs = struct.unpack_from('<HBBhh', d, 4); o = [x / 100 for x in struct.unpack_from('<3i', d, 12)]
    p = 24; fm, nm = struct.unpack_from('<hH', d, p); p += 4 + 4 * nm; tr = 0; ch = []
    for c in range(nc): ch.append(d[p:p + 24].split(b'\0')[0].decode()); tr += d[p + 25]; p += 28
    p += (tr + 3) // 4 * 4; out = []
    while p + 2 <= len(d):
        n = struct.unpack_from('<H', d, p)[0]; p += 2
        if not n: break
        q = p
        for k in range(3):
            c = struct.unpack_from('<6hhH', d, q); q += 16 + 8 * nc
            out.append(([o[i] + c[i] / 100 for i in range(3)], [o[i] + c[3 + i] / 100 for i in range(3)], (c[7] & 0x7fff) / 32768 * 2 * math.pi, bool(c[7] & 0x8000)))
        p += n
    return fr, o, out[:fr], ch
