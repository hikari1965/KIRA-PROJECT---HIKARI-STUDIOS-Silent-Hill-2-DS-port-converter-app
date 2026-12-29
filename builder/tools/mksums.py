#!/usr/bin/env python3
"""Check words for every 16 KB block of the packed rooms and of the smaller files: rooms/sums.bin (engine/source/card.c). Run it when the
folder is complete. usage: mksums.py <nitrofs>. GPL-3.0-or-later"""
import sys, os, struct
import numpy as np
N = sys.argv[1]; D = N + '/rooms'; B = 16384; BIG = 1500 << 10
names = sorted(f[:-4] for f in os.listdir(D) if f.endswith('.hdr')); data = [open('%s/%s.hdr' % (D, n), 'rb').read() for n in names]


def fnv(b):
    h = 0x811c9dc5
    for c in b: h = (h ^ c) * 0x01000193 & 0xffffffff
    return h


files = {}
for r, _, fs in os.walk(N):
    for f in fs:
        p = os.path.join(r, f); q = os.path.relpath(p, N)
        if q.startswith(('rooms/', 'movie/')) and not q.endswith('.txt') or f[0] == '.' or q == 'debug.txt' or not 0 < os.path.getsize(p) <= BIG or q.endswith(('.hda', '.hsb')): continue
        h = fnv(q.encode()); assert h not in files, (q, files[h]); files[h] = p
fk = sorted(files); fd = [open(files[h], 'rb').read() for h in fk]
al = data + fd; bl = [d[i:i + B] for d in al for i in range(0, len(d), B)]; a = np.zeros((len(bl), B // 4), '<u4'); L = np.zeros(len(bl), int)
for i, b in enumerate(bl): b += bytes(-len(b) % 4); L[i] = len(b) // 4; a[i, :L[i]] = np.frombuffer(b, '<u4')
h = np.full(len(bl), 0x811c9dc5, 'u4')
with np.errstate(over='ignore'):
    for k in range(B // 4): m = k < L; h[m] = (h[m] ^ a[m, k]) * np.uint32(0x01000193)
o = b'HSM2' + struct.pack('<III', len(names), len(bl), len(fk)); f = 0
for n, d in zip(names, data): assert len(n) <= 8; o += struct.pack('<8sII', n.encode(), f, len(d)); f += (len(d) + B - 1) // B
for n, d in zip(fk, fd): o += struct.pack('<IIII', n, 0, f, len(d)); f += (len(d) + B - 1) // B
o += h.tobytes(); e = 0x811c9dc5
for w in np.frombuffer(o, '<u4').tolist(): e = (e ^ w) * 0x01000193 & 0xffffffff
open(D + '/sums.bin', 'wb').write(o + struct.pack('<I', e)); print('sums: %d rooms, %d other files, %d blocks' % (len(names), len(fk), len(bl)))
