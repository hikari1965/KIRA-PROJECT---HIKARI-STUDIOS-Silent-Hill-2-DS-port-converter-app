#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: repack the figures' (.hka) loose triangles as triangle strips: same picture, far fewer hardware
vertices (the DS keeps 6144 per frame) and shorter lists. usage: hkastrip.py file.hka ... (in place; already packed files are left alone)"""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hdkactor import pack_list
NP = {0: 0, 0x20: 1, 0x22: 1, 0x23: 2, 0x40: 1, 0x41: 0}

def tris_of(words):
    """vertex = (uv word or None, colour, xy, z); None when the list is not plain triangles"""
    i = 1; uv = None; col = 0; V = []         # word 0 = length
    while i < len(words):
        w = words[i]; i += 1
        for sh in (0, 8, 16, 24):
            c = w >> sh & 255
            if c not in NP: raise ValueError('command %02x' % c)
            p = words[i:i + NP[c]]; i += NP[c]
            if c == 0x40 and p[0] != 0: return None
            if c == 0x22: uv = p[0]
            elif c == 0x20: col = p[0]
            elif c == 0x23: V.append((uv, col, p[0], p[1]))
    return [tuple(V[k:k + 3]) for k in range(0, len(V), 3)]

def strips(T):
    E = {}
    for t, (a, b, c) in enumerate(T):
        for e in ((a, b, c), (b, c, a), (c, a, b)): E.setdefault(e[:2], []).append((t, e[2]))
    free = set(range(len(T))); out = []
    def nb(t): a, b, c = T[t]; return sum(any(x in free and x != t for x, _ in E.get(e, ())) for e in ((b, a), (c, b), (a, c)))
    def run(t, r):
        v = [T[t][(r + k) % 3] for k in range(3)]; used = [t]; S = {t}
        while True:
            p, q = v[-2:]; e = (p, q) if (len(v) - 2) % 2 == 0 else (q, p)
            n = next(((x, o) for x, o in E.get(e, ()) if x in free and x not in S), None)
            if not n: return v, used
            v.append(n[1]); used.append(n[0]); S.add(n[0])
    deg = {t: nb(t) for t in free}
    while free:
        t = min(free, key=lambda x: (deg[x], x)); v, used = max((run(t, r) for r in range(3)), key=lambda s: len(s[1]))
        free -= set(used); out.append((v, used))
        for x in used:
            a, b, c = T[x]
            for e in ((b, a), (c, b), (a, c)):
                for y, _ in E.get(e, ()):
                    if y in free: deg[y] = nb(y)
    return out

def weld(T, tol=3):
    """corners at one point whose colours are nearly equal (up to tol of 31 per channel) share one colour, so strips can run on"""
    G = {}; M = {}; ch = lambda c: (c & 31, c >> 5 & 31, c >> 10 & 31)
    for t in T:
        for v in t:
            k = (v[0],) + v[2:]
            r = next((g for g in G.setdefault(k, []) if max(abs(a - b) for a, b in zip(ch(g[0]), ch(v[1]))) <= tol), None)
            if r is None: r = [v[1]]; G[k].append(r)
            r.append(v[1]); M.setdefault((k, v[1]), r)
    def mean(g): m = [int(round(sum(x) / len(x))) for x in zip(*map(ch, g[1:] if len(g) > 1 else g))]; return m[0] | m[1] << 5 | m[2] << 10
    avg = {id(g): mean(g) for l in G.values() for g in l}
    return [tuple((v[0], avg[id(M[(v[0],) + v[2:], v[1]])]) + v[2:] for v in t) for t in T]

def relist(T, normals=False):
    """normals: the second word of a corner is a packed normal (NORMAL command), sent after the corner's matrix and again whenever the matrix changes"""
    if not normals: T = weld(T)
    T = [t for t in T if len({v[2:] for v in t}) == 3]         # zero-size triangles go
    S = strips(T); one = [v for v, u in S if len(u) == 1]; cm = []; st = [None, None, None]; mat = [None]; nv = 0
    def vert(v):
        if v[0] is not None and v[0] != st[0]: cm.append((0x22, [v[0]])); st[0] = v[0]
        if not normals and v[1] != st[1]: cm.append((0x20, [v[1]])); st[1] = v[1]
        if len(v) > 4 and v[4] != st[2]: cm.append((0x14, [v[4]])); st[2] = v[4]; st[1] = None if normals else st[1]        # MTX_RESTORE: the bone of this corner
        if normals == 2:                                     # (material word, normal): figures without texture, their own colour is the material
            if v[1][0] != mat[0]: cm.append((0x30, [v[1][0]])); mat[0] = v[1][0]
            if st[1] != v[1][1]: cm.append((0x21, [v[1][1]])); st[1] = v[1][1]
            elif cm[-1][0] == 0x30: cm.append((0x21, [v[1][1]]))        # the material counts from the next NORMAL on
        elif normals and v[1] != st[1]: cm.append((0x21, [v[1]])); st[1] = v[1]
        cm.append((0x23, [v[2], v[3]]))
    if one:
        cm.append((0x40, [0]))
        for v in one: [vert(x) for x in v]; nv += 3
        cm.append((0x41, []))
    for v, u in S:
        if len(u) > 1: cm.append((0x40, [2])); [vert(x) for x in v]; cm.append((0x41, [])); nv += len(v)
    if not cm: cm = [(0x40, [0]), (0x41, [])]
    return pack_list(cm), len(T), nv

def restrip(b):
    assert b[:4] == b'HKA1'; nb, npart, ncl = b[4:7]; po = 8 + 8 * nb; co = po + 8 * npart; end = co + 20 * ncl
    P = [struct.unpack_from('<BBHI', b, po + 8 * i) for i in range(npart)]; C = [struct.unpack_from('<12sBBHI', b, co + 20 * i) for i in range(ncl)]
    offs = sorted([p[3] for p in P] + [c[4] for c in C] + [len(b)]); nxt = lambda o: next(x for x in offs if x > o) if o < len(b) else o
    pt = ct = b''; blobs = []; off = end; nt = nv = 0
    for bone, kind, n, o in P:
        if kind == 3: blob = b[o:o + 4 * n + nb + -nb % 4]; pt += struct.pack('<BBHI', bone, kind, n, off); blobs.append(blob); off += len(blob); nt = max(nt, 300); continue
        T = tris_of(struct.unpack_from('<%dI' % n, b, o)) if n else []
        if T is None: return None
        l, a, c = relist(T); nt += a; nv += c; blob = struct.pack('<%dI' % len(l), *l) + b[o + 4 * n:nxt(o)]
        pt += struct.pack('<BBHI', bone, kind, len(l), off); blobs.append(blob); off += len(blob)
    for nm, fps, lp, nf, o in C:
        blob = b[o:o + nf * nb * 12]; blob += bytes(-len(blob) % 4); ct += struct.pack('<12sBBHI', nm, fps, lp, nf, off); blobs.append(blob); off += len(blob)
    if nt < 300 and not b[7]: b = b[:7] + b'\1' + b[8:]                  # small things (boat, doors, hands): drawn two-sided
    return b[:po] + pt + ct + b''.join(blobs), nt, nv

if __name__ == '__main__':
    for f in sys.argv[1:]:
        b = open(f, 'rb').read(); r = restrip(b)
        if not r: print(os.path.basename(f), 'already strips'); continue
        t = f + '.tmp'; open(t, 'wb').write(r[0]); os.replace(t, f)
        print('%-18s %4d tris  %4d -> %4d vertices  %3d -> %3d KB' % (os.path.basename(f), r[1], r[1] * 3, r[2], len(b) >> 10, len(r[0]) >> 10))
