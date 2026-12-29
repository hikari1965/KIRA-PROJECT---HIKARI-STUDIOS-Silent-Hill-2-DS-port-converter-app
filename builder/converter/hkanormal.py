#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: gives the plain figures (.hka, colours per corner) normals, so the DS can light them. GPL-3.0-or-later.
usage: hkanormal.py file.hka ... (in place; figures already done are left alone). The colour of a corner becomes its material (diffuse =
colour, ambient = half of it); the normals come from the figure's own shape in the first frame of its first clip, smoothed over
neighbouring faces that look the same way. Header byte 7 gets bit 1 (value 2); engine: actor.c, kira/figlight.c."""
import struct, sys, os, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hkastrip import relist, weld
NP = {0: 0, 0x14: 1, 0x20: 1, 0x22: 1, 0x23: 2, 0x40: 1, 0x41: 0}

def tris(words):
    i = 1; uv = None; col = 0x7fff; sl = None; V = []; mode = 0; T = []
    while i < len(words):
        w = words[i]; i += 1
        for sh in (0, 8, 16, 24):
            c = w >> sh & 255
            if c not in NP: raise ValueError('command %02x' % c)
            p = words[i:i + NP[c]]; i += NP[c]
            if c == 0x40: mode = p[0]; V = []
            elif c == 0x22: uv = p[0]
            elif c == 0x20: col = p[0]
            elif c == 0x14: sl = p[0]
            elif c == 0x23: V.append((uv, col, p[0], p[1]) if sl is None else (uv, col, p[0], p[1], sl))
            elif c == 0x41:
                if mode == 0: T += [tuple(V[k:k + 3]) for k in range(0, len(V) - 2, 3)]
                elif mode == 2: T += [(V[k], V[k + 1], V[k + 2]) if k % 2 == 0 else (V[k + 1], V[k], V[k + 2]) for k in range(len(V) - 2)]
                else: raise ValueError('quads')
    return T

s16 = lambda v: (v & 0xffff) - ((v & 0x8000) << 1)
def pose(b, nb, np_, nc):
    """world matrix (row vectors) of every bone, first frame of the first clip: the same sums as actor.c"""
    M = []; off = struct.unpack_from('<I', b, 8 + 8 * nb + 8 * np_ + 16)[0] if nc else None
    for i in range(nb):
        par, _, *pos = struct.unpack_from('<bB3h', b, 8 + 8 * i); r = struct.unpack_from('<6h', b, off + 12 * i) if nc else (0,) * 6
        (sx, cx), (sy, cy), (sz, cz) = ((math.sin(a * 2 * math.pi / 32768), math.cos(a * 2 * math.pi / 32768)) for a in r[:3])
        m = np.eye(4); m[0, :3] = cy * cz, cy * sz, -sy; m[1, :3] = sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy; m[2, :3] = cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy
        m[3, :3] = [(p + q) / 4096 for p, q in zip(pos, r[3:])]; M.append(m @ M[par] if par >= 0 else m)
    return M

def bright(c, k=1.18): return sum(min(31, int(round((c >> s & 31) * k))) << s for s in (0, 5, 10))        # the soft shade in the old colours is now the light's work
def half(c): return sum(((c >> s & 31) + 1) // 2 << s for s in (0, 5, 10))

def convert(b):
    nb, np_, nc, fl = b[4:8]
    if fl & 2: return None
    M = pose(b, nb, np_, nc); po = 8 + 8 * nb; co = po + 8 * np_; end = co + 20 * nc
    P = [struct.unpack_from('<BBHI', b, po + 8 * i) for i in range(np_)]; C = [struct.unpack_from('<12sBBHI', b, co + 20 * i) for i in range(nc)]
    offs = sorted([p[3] for p in P] + [c[4] for c in C] + [len(b)]); nxt = lambda o: next(x for x in offs if x > o) if o < len(b) else o
    L = []; cen = {}
    for bone, kind, n, o in P:
        T = weld(tris(struct.unpack_from('<%dI' % n, b, o))) if n else []; m = b[o + 4 * n:o + 4 * n + nb] if kind == 3 else None; inv = {s: i for i, s in enumerate(m) if s != 255} if m else {}
        bo = [[inv[v[4]] if len(v) > 4 else bone for v in t] for t in T]
        W = np.array([[(np.array([s16(v[2]), s16(v[2] >> 16), s16(v[3]), 4096.]) / 4096 @ M[q])[:3] for v, q in zip(t, r)] for t, r in zip(T, bo)]).reshape(-1, 3, 3)
        N = np.cross(W[:, 1] - W[:, 0], W[:, 2] - W[:, 0]) if len(T) else np.zeros((0, 3)); L.append((T, bo, W, N))
        if kind != 2:
            for w, n_ in zip(W, N):
                for v in w: cen.setdefault(tuple(np.round(v / .004).astype(int)), []).append(n_)
    pt = ct = b''; blobs = []; off = end; nv = ov = 0
    for (bone, kind, n, o), (T, bo, W, N) in zip(P, L):
        Q = []
        for t, r, w, n_ in zip(T, bo, W, N):
            u = n_ / (np.linalg.norm(n_) + 1e-12); q = []
            for v, bn, x in zip(t, r, w):
                near = [c for c in cen.get(tuple(np.round(x / .004).astype(int)), ()) if np.dot(c, u) > -.15 * np.linalg.norm(c)]; s = np.sum(near, 0) if near else u
                if np.linalg.norm(s) < 1e-9: s = u
                l = M[bn][:3, :3] @ (s / np.linalg.norm(s)); k = [max(-511, min(511, int(round(c * 511)))) & 1023 for c in l]; col = bright(v[1])
                q.append((v[0], (col | half(col) << 16, k[0] | k[1] << 10 | k[2] << 20)) + v[2:])
            Q.append(tuple(q))
        words, _, c = relist(Q, 2); nv += c; rest = b[o + 4 * n:nxt(o)] if kind != 3 else b[o + 4 * n:o + 4 * n + nb + -nb % 4]
        blob = struct.pack('<%dI' % len(words), *words) + rest; blob += bytes(-len(blob) % 4); pt += struct.pack('<BBHI', bone, kind, len(words), off); blobs.append(blob); off += len(blob)
    for nm, fps, lp, nf, o in C:
        blob = b[o:o + nf * nb * 12]; blob += bytes(-len(blob) % 4); ct += struct.pack('<12sBBHI', nm, fps, lp, nf, off); blobs.append(blob); off += len(blob)
    return b[:7] + bytes([fl | 2]) + b[8:po] + pt + ct + b''.join(blobs), sum(len(l[0]) for l in L), nv

if __name__ == '__main__':
    for f in sys.argv[1:]:
        b = open(f, 'rb').read()
        try: r = convert(b)
        except Exception as e: print(os.path.basename(f), 'kept as it was:', repr(e)); continue
        if not r: print(os.path.basename(f), 'done before'); continue
        t = f + '.tmp'; open(t, 'wb').write(r[0]); os.replace(t, f); print('%-18s %4d tris %5d vertices %3d -> %3d KB' % (os.path.basename(f), r[1], r[2], len(b) >> 10, len(r[0]) >> 10))
