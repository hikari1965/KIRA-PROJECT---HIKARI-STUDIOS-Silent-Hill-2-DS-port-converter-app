#!/usr/bin/env python3
"""uvflat.py GAME ORIGINS SET [--write] ROOM... : surfaces of converted rooms whose colour is not that of the original at the same place
(the reducer pulled their texture coordinates over the edge of their patch, into a neighbour patch or white filler). No camera needed.
Every triangle >= .3 m2 is sampled at 7 points; each point looks for the source triangle it lies on (same plane, 12 cm). Where most points differ:
flat source patch -> all three corners move to one texel of the right colour (--write); patterned patch -> only listed."""
import sys, os, json, struct, numpy as np
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [H, H + '/check', H + '/../converter']
import hdrpatch, look_survey as L
from trigrid import Grid
B = np.array([(1/3, 1/3, 1/3), (.7, .15, .15), (.15, .7, .15), (.15, .15, .7), (.45, .45, .1), (.1, .45, .45), (.45, .1, .45)])

def tex_at(I, uv):
    h, w = I.shape[:2]; x = np.floor(uv[..., 0] * w).astype(int) % w; y = np.floor(uv[..., 1] * h).astype(int) % h; return I[y, x].astype(float)

def source(game, room, org):
    X = []; pics = []
    for q in [room] + L.sh2pc.neighbours(game, room):
        s = L.sh2pc.load_room(game, q, keep_decals=True); P, UV, C, M, G = s.flatten(); base = len(pics)
        for m in range(len(s.materials)):
            t = s.materials[m]['texture']; pics.append(s.texture_rgba(t) if t in s.textures else None)
        X.append((P - org, UV, M + base, G))
    return [np.concatenate([x[i] for x in X]) for i in range(4)] + [pics]

def check(game, orgs, S, room, write):
    f = '%s/%s/%s.hdr' % (S, room, room); R = hdrpatch.load(f); P2 = np.array(R['P'], float); T2 = np.array(R['tex']); tr = np.array(R['transparent'], bool)
    sz = np.array([R['texsize'][t] if t >= 0 else (1, 1) for t in T2], float)[:, None, :]; U2 = np.array(R['UV'], float) / sz; D = [np.asarray(d) for d in L.dstex(R['b'])]
    n2 = np.cross(P2[:, 1] - P2[:, 0], P2[:, 2] - P2[:, 0]); a2 = np.linalg.norm(n2, axis=1) / 2; todo = np.nonzero((a2 > .3) & (T2 >= 0) & ~tr)[0]
    P, UV, M, G, pics = source(game, room, np.array(orgs[room][:3], float)); k = G == 0; P, UV, M = P[k], UV[k], M[k]
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); ln = np.linalg.norm(n, axis=1); k = ln > 1e-6; P, UV, M, n = P[k], UV[k], M[k], n[k] / ln[k][:, None]
    lo, hi = P.min(1) - .12, P.max(1) + .12; bad = []; g = Grid(lo, hi)
    for t in todo:
        q = B @ P2[t]; nn = n2[t] / (2 * a2[t]); c = g.pick(q.min(0), q.max(0)); c = c[((lo[c] <= q.max(0)) & (hi[c] >= q.min(0))).all(1) & (np.abs(n[c] @ nn) > .96)]
        if not len(c): continue
        A, e1, e2 = P[c, 0], P[c, 1] - P[c, 0], P[c, 2] - P[c, 0]; d11, d12, d22 = (e1 * e1).sum(1), (e1 * e2).sum(1), (e2 * e2).sum(1); den = d11 * d22 - d12 * d12 + 1e-12
        w = q[:, None] - A[None]; dist = np.abs((w * n[c][None]).sum(2)); p1, p2 = (w * e1[None]).sum(2), (w * e2[None]).sum(2); b1 = (d22 * p1 - d12 * p2) / den; b2 = (d11 * p2 - d12 * p1) / den
        ok = (b1 > -.01) & (b2 > -.01) & (b1 + b2 < 1.01) & (dist < .12)
        ours = tex_at(D[T2[t]], B @ U2[t]); diff = []; exp = []
        for i in range(7):
            js = np.nonzero(ok[i])[0]
            if not len(js) or ours[i][3] < 128: continue
            e = []
            for j in js:
                I = pics[M[c[j]]]
                if I is None: continue
                uv = UV[c[j]]; x = tex_at(I, uv[0] + b1[i, j] * (uv[1] - uv[0]) + b2[i, j] * (uv[2] - uv[0])); e += [x[:3]] if x[3] > 0 else []
            if e: z = [np.abs(x - ours[i][:3]).max() for x in e]; diff.append(min(z)); exp.append(e[int(np.argmin(z))])
        if (len(diff) >= 4 and np.median(diff) > 70) or (len(diff) >= 2 and max(diff) > 70 and np.std(exp, 0).max() < 14): bad.append((t, float(np.median(diff)), np.mean(exp, 0), float(np.std(exp, 0).max()), ours[:, :3].mean(0)))
    flat = [b for b in bad if b[3] < 14]; fixed = 0
    if write and flat: fixed = fix(f, R, D, T2, U2, flat)
    if bad: print(room, 'wrong colour', len(bad), 'm2 %.0f' % sum(a2[b[0]] for b in bad), 'flat', len(flat), 'm2 %.0f' % sum(a2[b[0]] for b in flat), 'mended', fixed, [(int(b[0]), round(float(a2[b[0]]), 1), P2[b[0]].mean(0).round(1).tolist(), b[2].round().tolist(), b[4].round().tolist()) for b in sorted(bad, key=lambda b: -a2[b[0]])[:3]], flush=True)
    return bad

def words_of(w):
    """display list -> for each triangle the places of its three texture-coordinate words (order as hdrpatch.gx_triangles)"""
    out = []; i = 0; prim = 0; v = []; st = -1
    while i < len(w):
        c4 = int(w[i]); i += 1
        for sh in (0, 8, 16, 24):
            c = c4 >> sh & 255
            if c not in hdrpatch._NP: return out
            if c == 0x40: prim = int(w[i]) & 3; v = []
            elif c == 0x22: st = i
            elif 0x23 <= c <= 0x28:
                v.append(st); n = len(v)
                if prim == 0 and n % 3 == 0: out.append(v[-3:])
                elif prim == 1 and n % 4 == 0: out += [[v[-4], v[-3], v[-2]], [v[-4], v[-2], v[-1]]]
                elif prim == 2 and n >= 3: out.append([v[-3], v[-2], v[-1]] if n % 2 else [v[-2], v[-3], v[-1]])
                elif prim == 3 and n >= 4 and n % 2 == 0: out += [[v[-4], v[-3], v[-1]], [v[-4], v[-1], v[-2]]]
            i += hdrpatch._NP[c]
    return out

def fix(f, R, D, T2, U2, flat):
    """a corner is moved when the flagged triangles that use it are larger than the sound ones; one texel for each colour and page"""
    b = R['b']; u = struct.unpack_from; bo, bc, lo, lw = u('<4I', b, 92); W = np.frombuffer(bytes(b[lo:lo + 4 * lw]), '<u4').copy(); cw = []
    co, cc = u('<2I', b, 84)
    for c in range(cc):
        bf, n = u('<2H', b, co + 16 * c + 8)
        for k in range(bf, bf + n):
            _, _, a, m, _ = u('<HHIII', b, bo + 16 * k); cw += [[a + x for x in t] for t in words_of(W[a:a + m])]
    assert len(cw) == len(T2); P = np.array(R['P'], float); A = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2
    want = {b[0]: b[2] for b in flat}; use = {}
    for t, ws in enumerate(cw):
        for x in ws: use.setdefault(x, []).append(t)
    spot = {}; n = 0
    for t, col in want.items():
        d = D[T2[t]]; key = (T2[t], tuple((col // 12).astype(int)))
        if key not in spot:
            g = d.astype(float); e = np.abs(g[..., :3] - col).max(2) + 255 * (g[..., 3] < 128); e = np.max([np.roll(np.roll(e, y, 0), x, 1) for y in (-1, 0, 1) for x in (-1, 0, 1)], 0); e[[0, -1]] = 999; e[:, [0, -1]] = 999
            y, x = np.unravel_index(e.argmin(), e.shape); spot[key] = (x, y, e.min())
        x, y, e = spot[key]
        if e > 40: continue
        for w in cw[t]:
            if sum(A[q] for q in use[w] if q in want) >= sum(A[q] for q in use[w] if q not in want): W[w] = (int(x * 16 + 8) & 0xffff) | (int(y * 16 + 8) & 0xffff) << 16; n += 1
    b[lo:lo + 4 * lw] = W.tobytes(); open(f, 'wb').write(bytes(b)); return n

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x != '--write']; o = json.load(open(a[1]))
    for r in a[3:]:
        try: check(a[0], o, a[2], r, '--write' in sys.argv)
        except Exception as e: print(r, 'error', repr(e)[:100], flush=True)
