#!/usr/bin/env python3
"""groundmend.py GAME ORIGINS SET [--write] ROOM... : ground the converter lost near where James walks (grey triangles in the path, found by AKIRA
2026-12-27 in ca16 and on the lake road). The ground of the PC map is sampled every few cm; where the converted room has nothing at that place, the PC
triangle is put back into the nearest drawing list with the same picture. Its place in the DS picture comes from a neighbour triangle that shows the same
PC material. Nothing else in the room changes; safe to run twice. Prints: room, square metres missing before / after, triangles added. GPL-3.0."""
import sys, os, json, struct, numpy as np
K = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); sys.path[:0] = [K + '/tools', K + '/converter']
import hdrpatch, lightmend as LM
from hdk import convert
from hdk.readers import sh2pc
MINHOLE = float(os.environ.get('MINHOLE', .25))
REACH = float(os.environ.get('REACH', 5))          # metres round the places he can walk

def cover(T, p, tol, CELL=.5):
    """which points p (x, y, z) lie on a triangle of T (seen from above, height within tol): points and triangles meet in cells of half a metre"""
    ok = np.zeros(len(p), bool)
    if not len(p) or not len(T): return ok
    q = p[:, [0, 2]]; o = q.min(0) - 1; cp = np.floor((q - o) / CELL).astype(int); W = int(cp[:, 1].max()) + 2; H = int(cp[:, 0].max()) + 2; cid = cp[:, 0] * W + cp[:, 1]; order = np.argsort(cid, kind='stable'); start = np.searchsorted(cid[order], np.arange(H * W + 1))
    a, b, c = T[:, 0], T[:, 1], T[:, 2]; d = (b[:, 0] - a[:, 0]) * (c[:, 2] - a[:, 2]) - (c[:, 0] - a[:, 0]) * (b[:, 2] - a[:, 2])
    lo = np.floor((T[:, :, [0, 2]].min(1) - .02 - o) / CELL).astype(int); hi = np.floor((T[:, :, [0, 2]].max(1) + .02 - o) / CELL).astype(int); lo = np.maximum(lo, 0); hi = np.minimum(hi, [H - 1, W - 1])
    for t in np.flatnonzero((np.abs(d) > 1e-7) & (lo <= hi).all(1)):
        L = [order[start[x * W + lo[t, 1]]:start[x * W + hi[t, 1] + 1]] for x in range(lo[t, 0], hi[t, 0] + 1)]; k = np.concatenate(L) if len(L) > 1 else L[0]
        if not len(k): continue
        k = k[~ok[k]]
        if not len(k): continue
        A, B, C = a[t], b[t], c[t]; w = p[k]; u = ((w[:, 0] - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (w[:, 2] - A[2])) / d[t]; v = ((B[0] - A[0]) * (w[:, 2] - A[2]) - (w[:, 0] - A[0]) * (B[2] - A[2])) / d[t]
        ok[k[(u > -.03) & (v > -.03) & (u + v < 1.03) & (np.abs(A[1] + u * (B[1] - A[1]) + v * (C[1] - A[1]) - w[:, 1]) < tol)]] = True
    return ok

def near_cover(T, N, p, pn, tol=.03):
    """which points p with direction pn lie on a triangle of T that looks the same way (any slope)"""
    a = np.linalg.norm(N, axis=1); lo, hi = T.min(1) - tol, T.max(1) + tol; ok = np.zeros(len(p), bool); order = np.argsort(p[:, 0]); px = p[order, 0]
    for t in np.flatnonzero((a > 1e-7) & (hi > p.min(0)).all(1) & (lo < p.max(0)).all(1)):
        k = order[np.searchsorted(px, lo[t, 0]):np.searchsorted(px, hi[t, 0])]; k = k[~ok[k]]
        if len(k): k = k[((p[k] > lo[t]) & (p[k] < hi[t])).all(1)]
        if not len(k): continue
        n = N[t] / a[t]; q = p[k] - T[t, 0]; d = q @ n; e1, e2 = T[t, 1] - T[t, 0], T[t, 2] - T[t, 0]; u = np.cross(q, e2) @ n / a[t]; v = np.cross(e1, q) @ n / a[t]
        ok[k[(np.abs(d) < tol) & (pn[k] @ n > .6) & (u > -.01) & (v > -.01) & (u + v < 1.01)]] = True
    return ok
WALLS = bool(os.environ.get('WALLS'))              # standing things (gravestones, posts) that lost a face instead of the ground

def source(game, org, room, extra=()):
    o = np.array(org[room][:3], float); X = []; up = 0; base = 0
    for q in [room, *extra] + (sh2pc.neighbours(game, room) if sh2pc.in_grid(room) else []):
        try: F = sh2pc.load_room(game, q, keep_decals=False).flatten()
        except Exception: continue
        p = F[0] - o; up = up or convert._up_sign(p); X.append((p, F[1], F[2][:, :, :3].astype(float), F[3] + base, F[4])); base += 1000
    P, UV, C, M, G = (np.concatenate([x[i] for x in X]) for i in range(5))
    if up < 0: P, UV, C = P[:, [0, 2, 1]], UV[:, [0, 2, 1]], C[:, [0, 2, 1]]
    return P, UV, C, M, G

def affine(P, V):
    """linear map place -> value fitted on a triangle's plane: value(p) = V0 + J (p - P0)"""
    E = np.stack([P[1] - P[0], P[2] - P[0]], 1); return np.stack([V[1] - V[0], V[2] - V[0]], 1) @ np.linalg.pinv(E)

def one(game, org, SET, room, write, extra=()):
    f = '%s/%s/%s.hdr' % (SET, room, room); R = hdrpatch.load(f); b = R['b']; sc = 1 / (1 << R['shift']); mo, mc = struct.unpack_from('<2I', b, 76); co, cc, bo, bc, lo, lw = struct.unpack_from('<6I', b, 84); to = struct.unpack_from('<I', b, 68)[0]
    P, UV, C, M, G = source(game, org, room, extra); N = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); A = np.linalg.norm(N, axis=1) / 2; ny = N[:, 1] / (2 * A + 1e-9)
    walk = np.array(R['walk']); k = ((np.abs(ny) <= .8) if WALLS else (ny > .5)) & (G == 0) & (A > .001); key = np.unique(np.round(walk / 1.0), axis=0) if len(walk) else np.zeros((0, 3))
    i0 = np.flatnonzero(k); c = P[i0].mean(1); rad = np.linalg.norm(P[i0] - c[:, None], axis=2).max(1); near = np.array([len(key) and bool(((np.hypot(key[:, 0] - q[0], key[:, 2] - q[2]) - r < REACH) & (np.abs(key[:, 1] - q[1]) < 3 + r)).any()) for q, r in zip(c, rad)], bool); i0 = i0[near]
    if len(org[room]) >= 7 and not os.environ.get("ONLY"):                              # a street map: only its own area (what lies farther is drawn by the next piece)
        o = np.array(org[room][:3], float); w = P[i0].mean(1) + o; x0, x1, z0, z1 = org[room][3:7]; i0 = i0[(w[:, 0] > x0 - 1.5) & (w[:, 0] < x1 + 1.5) & (w[:, 2] > z0 - 1.5) & (w[:, 2] < z1 + 1.5)]
    if os.environ.get('ONLY'):                            # only pieces the cameras miss (look_survey.py with MISS=1): files *.miss.npy
        q = np.concatenate([np.load(x)[:, :9].reshape(-1, 3, 3).mean(1) for x in os.environ['ONLY'].split(',')]); i0 = np.array([i for i in i0 if np.abs(q - P[i].mean(0)).max(1).min() < .01], int)
    rng = np.random.default_rng(1); n = np.clip(np.ceil(A[i0] / .03), 6, 400).astype(int); own = np.repeat(np.arange(len(i0)), n); e = rng.random((len(own), 2)); m = e.sum(1) > 1; e[m] = 1 - e[m]
    p = P[i0][own, 0] + e[:, :1] * (P[i0][own, 1] - P[i0][own, 0]) + e[:, 1:] * (P[i0][own, 2] - P[i0][own, 0])
    miss = ~near_cover(R['P'], np.cross(R['P'][:, 1] - R['P'][:, 0], R['P'][:, 2] - R['P'][:, 0]), p, (N[i0] / (2 * A[i0])[:, None])[own]) if WALLS else ~cover(R['P'], p, .5); share = np.bincount(own, miss, len(i0)) / n; before = float((share * A[i0]).sum()); need = np.flatnonzero((share > (.12 if WALLS else .2)) & (share * A[i0] > (.001 if WALLS else .015))); need = need[np.argsort(-(share * A[i0])[need])]
    # real holes only: missing pieces that hang together (cells of 60 cm) and make up at least MINHOLE square metres
    cell = {}; par = {}
    def root(x):
        while par[x] != x: par[x] = par[par[x]]; x = par[x]
        return x
    bad = p[miss]; aw = (A[i0] / n)[own][miss]
    for q, v in zip(map(tuple, np.floor(bad / [.6, 1.5, .6]).astype(int)), aw): cell[q] = cell.get(q, 0) + v; par.setdefault(q, q)
    for x, y, z in list(cell):
        if cell[(x, y, z)] < (.004 if WALLS else .04): continue
        for dx in (-1, 0, 1):
            for dz in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    q = (x + dx, y + dy, z + dz)
                    if q in cell and cell[q] >= (.004 if WALLS else .04): par[root(q)] = root((x, y, z))
    tot = {}
    for q, v in cell.items(): r = root(q); tot[r] = tot.get(r, 0) + v
    big = np.zeros(len(i0), bool); np.logical_or.at(big, own[miss], np.array([tot[root(q)] >= MINHOLE for q in map(tuple, np.floor(bad / [.6, 1.5, .6]).astype(int))], bool)); need = need[big[need]]
    holes = sorted(((round(v, 1), tuple(np.round(np.array(r) * [.6, 1.5, .6], 1).tolist())) for r, v in tot.items() if v >= MINHOLE), reverse=True); print(room, 'holes', len(holes), holes[:8], flush=True)
    if not len(need): print(room, 'missing %.1f m2, nothing to put back' % before, flush=True); return
    # the converted triangles, with list and corners as stored
    W = np.frombuffer(bytes(b[lo:lo + 4 * lw]), '<u4'); B = [list(struct.unpack_from('<HHIII', b, bo + 16 * i)) for i in range(bc)]; D = [LM.decode(W[a:a + l]) for _, _, a, l, _ in B]; T = []; BI = []; ST = []; COL = []
    for i, x in enumerate(D):
        if x is None or not x[1]: continue
        mt = struct.unpack_from('<hBBHH', b, mo + 8 * B[i][0])
        if mt[1] < 31 or mt[3 - 1] & 1 or B[i][1] & 0x2000 and 0: continue
        for V, _, _ in LM.polys(x[1]):
            for z in range(1, len(V) - 1):
                q = [V[0], V[z], V[z + 1]]; T.append([v[:3] for v in q]); BI.append(i); ST.append([v[4:6] for v in q]); COL.append([LM.C3(v[6]) for v in q])
    T = np.array(T, float) * sc; BI = np.array(BI); ST = np.array(ST, float) / 16; COL = np.array(COL); TN = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); TA = np.linalg.norm(TN, axis=1) / 2; TN /= 2 * TA[:, None] + 1e-9; TC = T.mean(1)
    size = {i: struct.unpack_from('<2H', b, to + 16 * struct.unpack_from('<h', b, mo + 8 * B[i][0])[0]) if struct.unpack_from('<h', b, mo + 8 * B[i][0])[0] >= 0 else None for i in set(BI.tolist())}
    span = {}
    for i, s in zip(BI, ST): q = span.setdefault(struct.unpack_from('<h', b, mo + 8 * B[i][0])[0], [9e9, -9e9]); q[0] = min(q[0], s.min()); q[1] = max(q[1], s.max())
    add = {}; done = lost = 0; lo3, hi3 = P.min(1) - .05, P.max(1) + .05
    G0 = np.flatnonzero((ny > .3) & (G == 0) & (A > 1e-5)); NU = N / (2 * A[:, None] + 1e-12); memo = {}
    def src_of(t):
        """the PC triangle a converted one was made from"""
        if t not in memo:
            x = G0[((lo3[G0] < TC[t]) & (hi3[G0] > TC[t])).all(1)]; x = x[(np.abs(((TC[t] - P[x, 0]) * NU[x]).sum(1)) < .08) & (NU[x] @ TN[t] > .9)]; memo[t] = next((int(i) for i in x if cover(P[i:i + 1], TC[t:t + 1], .2)[0]), None)
        return memo[t]
    print(room, 'ground', len(i0), 'points', len(p), 'pieces to put back', len(need), flush=True)
    for q in need:
        s = i0[q]; cen = P[s].mean(0); d = np.linalg.norm(TC - cen, axis=1); best = None
        for t in np.argsort(d)[:400]:
            if d[t] > 14 or TA[t] < .004 or size[BI[t]] is None: continue
            r = src_of(int(t))
            if r is None or M[r] != M[s]: continue
            J = affine(P[r], UV[r]); u = np.array([UV[r, 0] + J @ (v - P[r, 0]) for v in T[t]])      # PC picture place of the three converted corners
            E = np.stack([u[1] - u[0], u[2] - u[0]], 1)
            if abs(np.linalg.det(E)) < 1e-7: continue
            Q = np.stack([ST[t, 1] - ST[t, 0], ST[t, 2] - ST[t, 0]], 1) @ np.linalg.inv(E); w, h = size[BI[t]]; sp = span[struct.unpack_from('<h', b, mo + 8 * B[BI[t]][0])[0]]; tiled = sp[0] < -2 or sp[1] > max(w, h) + 2
            for du in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1), (2, 0), (-2, 0), (0, 2), (0, -2)):
                st = ST[t, 0] + (UV[s] + du - u[0]) @ Q.T; out = max(0, -st.min(), (st - (w, h)).max()) if not tiled else 0
                if best is None or out < best[0] - .5: best = (out, t, st)
                if out < .6: break
            if best and best[0] < .6: break
        if best is None or best[0] > 6: lost += share[q] * A[s]; continue
        _, t, st = best; w, h = size[BI[t]]; st = st if tiled else np.clip(st, .1, [w - .1, h - .1]); base = np.round(st.mean(0) / (w, h)) * (w, h) if np.abs(st).max() > 1000 else 0; st = st - base
        nw = N[s] / (2 * A[s]) * 511; nw = np.round(nw).astype(int); word = int((nw[0] & 1023) | (nw[1] & 1023) << 10 | (nw[2] & 1023) << 20); v = []
        for z in range(3):      # light: of the converted corner at that place, else the PC corner's own, scaled as its neighbours are
            g = np.linalg.norm(T.reshape(-1, 3) - P[s, z], axis=1); j = int(g.argmin()); cl = COL.reshape(-1, 3)[j] if g[j] < 1.5 else COL[t].mean(0); x = np.round(P[s, z] / sc).astype(int); v.append((*map(int, x), word, int(round(st[z, 0] * 16)), int(round(st[z, 1] * 16)), LM.pack(cl)))
        # the list: same material, in the nearest piece of the room
        same = [i for i in set(BI.tolist()) if B[i][0] == B[BI[t]][0]]; i = min(same, key=lambda i: np.linalg.norm(TC[BI == i] - cen, axis=1).min()); add.setdefault(i, []).extend(v); done += 1
    print(room, 'missing %.1f m2: %d triangles put back, %.1f m2 without a picture' % (before, done, lost), flush=True)
    if not write or not add: return
    chunk = {}; grow = {}
    for c in range(cc):
        bf, bn = struct.unpack_from('<2H', b, co + 16 * c + 8)
        for i in range(bf, bf + bn): chunk[i] = c
    out = []
    for i in range(bc):
        m, nt, a, l, vf = B[i]; w = W[a:a + l].tolist()
        if i in add:
            pre, prims = D[i]; prims = [*prims, (0, add[i])]; n2 = (nt & 0xfff) + len(add[i]) // 3 * (1 if not nt & 0x8000 else 1)
            if n2 <= 0xfff: w = LM.encode(pre, prims); nt = nt & 0xf000 | n2 | 0x4000; nt &= ~0x2000; grow.setdefault(chunk[i], []).extend(np.array(v[:3]) * sc for v in add[i])
        struct.pack_into('<HHIII', b, bo + 16 * i, m, nt, len(out), len(w), vf); out += w
    for c, L in grow.items():
        x, y, z, rad = struct.unpack_from('<3hH', b, co + 16 * c); r2 = max(np.linalg.norm(np.array(L) * 100 - (x, y, z), axis=1)); struct.pack_into('<H', b, co + 16 * c + 6, int(max(rad, np.ceil(r2) + 1))); struct.pack_into('<H', b, co + 16 * c + 12, struct.unpack_from('<H', b, co + 16 * c + 12)[0] + len(L) // 3)
    b = LM.relocate(b, lo, 4 * lw, np.array(out, '<u4').tobytes()); struct.pack_into('<I', b, 104, len(out)); open(f, 'wb').write(b)
    miss = ~cover(hdrpatch.load(f)['P'], p, .5); print('   ', room, 'missing now %.1f m2, words %d -> %d' % (float((np.bincount(own, miss, len(i0)) / n * A[i0]).sum()), lw, len(out)), flush=True)

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x[:2] != '--']; game, org, S = a[:3]; org = json.load(open(org))
    for r in a[3:]:
        try: one(game, org, S, r, '--write' in sys.argv, ('ca10', 'ca14') if r == 'ca11' else ())
        except Exception as e:
            import traceback; print(r, 'error', repr(e), traceback.format_exc().splitlines()[-3:], flush=True)
