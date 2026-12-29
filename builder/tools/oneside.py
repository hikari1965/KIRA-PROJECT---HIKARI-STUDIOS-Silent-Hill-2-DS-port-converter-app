#!/usr/bin/env python3
"""oneside.py GAME ORIGINS SET [--write] [ROOM...] : see-through surfaces that the game shows from one side only.
The PC culls the back of every map surface (D3DCULL_CW, both passes); what is meant to be seen from both sides is stored twice. The converter made every
see-through material two-sided. Here each converted triangle is matched with its source triangle: does the source hold its twin (same corners, turned round)?
Batches without twins, whose winding agrees with the source, get bit 31 of vtx_first = cull the back all the same (engine/source/render.c)."""
import sys, os, json, struct, numpy as np
K = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); sys.path[:0] = [K + '/tools', K + '/converter']
import hdrpatch
from hdk import convert
from hdk.readers import sh2pc

def nrm(P):
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); return n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)

def match(T, S, n, tol):
    """for each converted triangle: does a source triangle in the same plane hold its centre? -> (faces the same way, twin) areas"""
    c = T.mean(1); t = nrm(T); r = []
    a, u, v = S[:, 0], S[:, 1] - S[:, 0], S[:, 2] - S[:, 0]; uu, uv, vv = (u * u).sum(1), (u * v).sum(1), (v * v).sum(1); D = np.maximum(uu * vv - uv * uv, 1e-14)
    for p, m in zip(c, t):
        w = p - a; d = np.abs((w * n).sum(1)); wu, wv = (w * u).sum(1), (w * v).sum(1); b = (vv * wu - uv * wv) / D; g = (uu * wv - uv * wu) / D; f = n @ m
        k = (d < tol) & (b > -.08) & (g > -.08) & (b + g < 1.08) & (np.abs(f) > .9); r.append(((f[k] > 0).any(), (f[k] < 0).any()))
    return np.array(r, bool).reshape(-1, 2)

def one(game, org, S, room, write):
    f = '%s/%s/%s.hdr' % (S, room, room); R = hdrpatch.load(f); b = R['b']; mo, mc = struct.unpack_from('<2I', b, 76); to = struct.unpack_from('<I', b, 68)[0]; o = np.array(org[room][:3], float); X = []; up = 0
    co, cc, bo, bc, lo, lw = struct.unpack_from('<6I', b, 84); scale = 1 / (1 << R['shift']); words = np.frombuffer(bytes(b[lo:lo + 4 * lw]), '<u4'); L = R['P'].reshape(-1, 3).min(0) - 1, R['P'].reshape(-1, 3).max(0) + 1
    for q in [room] + (sh2pc.neighbours(game, room) if sh2pc.in_grid(room) else []):
        s = sh2pc.load_room(game, q, keep_decals=True); P = s.flatten()[0] - o; up = up or convert._up_sign(P)
        X.append(P[(P.max(1) > L[0]).all(1) & (P.min(1) < L[1]).all(1)])
    P = np.concatenate(X); P = P[:, [0, 2, 1]] if up < 0 else P; P = P[np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) > 1e-7]; n = nrm(P); lo3, hi3 = P.min(1), P.max(1); st = {}
    for c in range(cc):
        x, y, z, rad, bf, bn = struct.unpack_from('<3h3H', b, co + 16 * c)
        for i in range(bf, bf + bn):
            m, nt, a, l, vf = struct.unpack_from('<HHIII', b, bo + 16 * i)
            if m >= mc or not b[mo + 8 * m + 3] & 1: continue
            T = hdrpatch.gx_triangles(words[a:a + l], scale)[0]; A = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1) / 2 if len(T) else np.zeros(0); T, A = T[A > 1e-5], A[A > 1e-5]
            if not len(T): continue
            k = (hi3 > T.reshape(-1, 3).min(0) - .1).all(1) & (lo3 < T.reshape(-1, 3).max(0) + .1).all(1); q = match(T, P[k], n[k], .05) if k.any() else np.zeros((len(T), 2), bool)
            hit = q.any(1); aa = max(A[hit].sum(), 1e-9); same = A[q[:, 0]].sum() / aa; twin = A[q[:, 1]].sum() / aa; tx = struct.unpack_from('<h', b, mo + 8 * m)[0]; dec = tx >= 0 and b[to + 16 * tx + 5] & 2
            ok = A[hit].sum() > .8 * A.sum() and same > .985 and twin < .015; struct.pack_into('<I', b, bo + 16 * i + 12, vf & 0x7fffffff | (0x80000000 if ok else 0)); w = 'one' if ok else 'back' if same < .5 and twin > .5 else 'mixed' if twin > .015 and twin < .9 else 'twin' if twin >= .9 else 'nomatch'
            g = st.setdefault('decal' if dec else 'other', {}); g[w] = g.get(w, 0) + len(T)
    if write: open(f, 'wb').write(b)
    print(room, st, flush=True)

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x != '--write']; game, org, S = a[:3]; org = json.load(open(org))
    for r in a[3:] or sorted(os.listdir(S)):
        try: one(game, org, S, r, '--write' in sys.argv)
        except Exception as e: print(r, 'error', repr(e), flush=True)
