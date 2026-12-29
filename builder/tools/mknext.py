#!/usr/bin/env python3
"""mknext.py NITROFS : rooms/next.bin = for every piece of a street the places where the next one takes over, and which one (the rule of engine/source/main.c tiles_update, worked out from the
collision files). A DS prepares that piece ahead without a look at the card. Format: 'HNX1', u32 pieces; pieces x { char name[8]; u32 off; u32 n }; places { s16 x, z (0.5 m); s8 dx, dz (x100); u16 to }. GPL-3.0-or-later."""
import os, struct, sys, collections
import numpy as np
N = sys.argv[1]; T = []
for l in open(N + '/rooms/tiles.txt'):
    q = l.split()
    if len(q) == 9: T.append((q[0], *map(float, q[1:8]), int(q[8])))
CELL = 1.0
def floors(name):                                    # (ix, iz) -> heights (m), on a 1 m grid of world places
    p = N + '/col/%s.kcl' % name
    if not os.path.exists(p): return None
    b = open(p, 'rb').read(); nf = struct.unpack_from('<I', b, 4)[0]; F = np.frombuffer(b, '<i4', nf * 9, 16).reshape(-1, 3, 3).astype(float) * np.array([1, -1, -1]) / 500; R = collections.defaultdict(list)
    for t in F:
        x0, x1 = t[:, 0].min(), t[:, 0].max(); z0, z1 = t[:, 2].min(), t[:, 2].max(); d = (t[1, 2] - t[2, 2]) * (t[0, 0] - t[2, 0]) + (t[2, 0] - t[1, 0]) * (t[0, 2] - t[2, 2])
        if abs(d) < 1e-9: continue
        X, Z = np.meshgrid(np.arange(np.ceil(x0), np.floor(x1) + 1), np.arange(np.ceil(z0), np.floor(z1) + 1))
        if not X.size: continue
        a = ((t[1, 2] - t[2, 2]) * (X - t[2, 0]) + (t[2, 0] - t[1, 0]) * (Z - t[2, 2])) / d; c = ((t[2, 2] - t[0, 2]) * (X - t[2, 0]) + (t[0, 0] - t[2, 0]) * (Z - t[2, 2])) / d; ok = (a >= -1e-4) & (c >= -1e-4) & (a + c <= 1.0001); y = a * t[0, 1] + c * t[1, 1] + (1 - a - c) * t[2, 1]
        for i, k, h in zip(X[ok].astype(int), Z[ok].astype(int), y[ok]): R[i, k].append(h)
    return R
D = [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)]; G = {}; out = {}
for i, t in enumerate(T):
    if t[8] >= 0: G[i] = floors(t[0])
def has(i, x, z, y): return any(abs(h - y) < 1 for h in G[i].get((x, z), ())) if G[i] is not None else True
def inbox(t, x, z, m=0): return t[4] - m <= x <= t[5] + m and t[6] - m <= z <= t[7] + m
def piece(i, x, y, z, a):
    for j, t in enumerate(T):
        if j == i or t[8] != T[i][8] or not inbox(t, x, z) or (a and not inbox(t, *a)): continue
        if has(j, x, z, y) and (not a or has(j, a[0], a[1], y)): return j
    return -1
for i, t in enumerate(T):
    if t[8] < 0 or not G[i]: continue
    P = collections.defaultdict(collections.Counter)
    for (x, z), hs in G[i].items():
        if not inbox(t, x, z, 2.5): continue
        for y in hs:
            if not inbox(t, x, z, 1):
                j = piece(i, x, y, z, None)
                if j >= 0:
                    cx, cz = x - (t[4] + t[5]) / 2, z - (t[6] + t[7]) / 2; l = max(1e-3, (cx * cx + cz * cz) ** .5); P[x, z][j, round(cx / l, 1), round(cz / l, 1)] += 1
                continue
            for dx, dz in D:
                if has(i, x + dx, z + dz, y): continue
                j = piece(i, x, y, z, (x + dx, z + dz))
                if j < 0: j = piece(i, x + dx, y, z + dz, None)
                if j >= 0: l = (dx * dx + dz * dz) ** .5; P[x, z][j, round(dx / l, 1), round(dz / l, 1)] += 1
    r = []
    for (x, z), c in P.items():
        for j in {k[0] for k in c}:
            dx = sum(k[1] * n for k, n in c.items() if k[0] == j); dz = sum(k[2] * n for k, n in c.items() if k[0] == j); l = max(1e-3, (dx * dx + dz * dz) ** .5); r.append((x * 2, z * 2, int(100 * dx / l), int(100 * dz / l), j))
    out[i] = r
o = 8 + 16 * len(T); head = bytearray(b'HNX1' + struct.pack('<I', len(T))); body = bytearray()
for i, t in enumerate(T):
    r = out.get(i, []); head += struct.pack('<8sII', t[0].encode(), o + len(body), len(r))
    for q in r: body += struct.pack('<hhbbH', *q)
open(N + '/rooms/next.bin', 'wb').write(head + body); n = [len(v) for v in out.values()]
print('mknext: %d pieces, %d places, most %d, %d KB' % (len(n), sum(n), max(n), (len(head) + len(body)) >> 10))
