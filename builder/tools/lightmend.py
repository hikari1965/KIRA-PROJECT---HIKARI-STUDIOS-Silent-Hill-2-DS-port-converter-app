#!/usr/bin/env python3
"""lightmend.py GAME ORIGINS SET [--write] [ROOM...] : baked light the polygon reducer lost.
The reducer (converter/hdk/simplify.py) looks at shape and texture when it takes a corner away, not at the light painted on it. Where a bright or dark
corner in the middle of an edge went on one side only, two pieces of the same floor meet with different light: a hard-edged square (ap104, found on
AKIRA's DSi 2026-12-26). Here every converted polygon is compared with the light of the PC file at the PC's own corners; where it is more than THR of 31
steps off, the corner is put back (the polygon is divided there), and wrong corner colours are set right. Texture, shape and order stay as they are.
Materials whose colours do not come from the file (lit by tools/roomlight.py, untextured) are left alone. Prints: room, polygons, bad area before/after."""
import sys, os, json, math, struct, numpy as np
K = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); sys.path[:0] = [K + '/tools', K + '/converter']
import hdrpatch
from trigrid import Grid
from hdk import convert
from hdk.readers import sh2pc
NP = {0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1, 0x27: 1, 0x28: 1, 0x29: 1, 0x2a: 1, 0x30: 1, 0x31: 1, 0x40: 1}
THR = float(os.environ.get('THR', 2)); CAP = int(os.environ.get('CAP', 40))
s16 = lambda v: ((v & 65535) ^ 32768) - 32768; s10 = lambda n, k: ((n >> 10 * k & 1023) ^ 512) - 512

def decode(w):
    """list -> [(primitive, [corner])], corner = (x,y,z, normal word, s, t, colour15), and the commands before the first BEGIN; None: something else is in it"""
    i = 0; pre = []; out = []; v = [0, 0, 0]; col = nr = st = 0
    while i < len(w):
        q = int(w[i]); i += 1
        for b in range(4):
            c = q >> 8 * b & 255
            if not c: continue
            if c not in NP: return None
            a = [int(x) for x in w[i:i + NP[c]]]; i += NP[c]
            if c == 0x40: out.append((a[0] & 3, []))
            elif c == 0x31 and out: col = a[0] >> 16
            elif c == 0x21 and out: nr = a[0]
            elif c == 0x22 and out: st = a[0]
            elif 0x23 <= c <= 0x28 and c != 0x24 and out:
                p = a[0]
                if c == 0x23: v = [s16(p), s16(p >> 16), s16(a[1])]
                elif c == 0x25: v = [s16(p), s16(p >> 16), v[2]]
                elif c == 0x26: v = [s16(p), v[1], s16(p >> 16)]
                elif c == 0x27: v = [v[0], s16(p), s16(p >> 16)]
                else: v = [v[k] + s10(p, k) for k in range(3)]
                out[-1][1].append((v[0], v[1], v[2], nr, s16(st), s16(st >> 16), col))
            elif not out: pre.append((c, a))
            else: return None
    return pre, out

def encode(pre, prims):
    o = []
    for c, a in pre: o += [c] + a
    prev = None
    for p, vs in prims:
        o += [0x40, p]
        for x, y, z, n, s, t, col in vs:
            h = 0x222131; r = [col << 16, n, (s & 65535) | (t & 65535) << 16]
            if prev:
                d = (x - prev[0], y - prev[1], z - prev[2])
                if all(-512 <= q <= 511 for q in d): o += [h | 0x28 << 24] + r + [(d[0] & 1023) | (d[1] & 1023) << 10 | (d[2] & 1023) << 20]
                elif d[2] == 0: o += [h | 0x25 << 24] + r + [(x & 65535) | (y & 65535) << 16]
                elif d[1] == 0: o += [h | 0x26 << 24] + r + [(x & 65535) | (z & 65535) << 16]
                elif d[0] == 0: o += [h | 0x27 << 24] + r + [(y & 65535) | (z & 65535) << 16]
                else: o += [h | 0x23 << 24] + r + [(x & 65535) | (y & 65535) << 16, z & 65535]
            else: o += [h | 0x23 << 24] + r + [(x & 65535) | (y & 65535) << 16, z & 65535]
            prev = (x, y, z)
    return o

def polys(prims):
    """-> [(corners in turn, primitive number, place in it)]"""
    r = []
    for i, (p, v) in enumerate(prims):
        if p == 0: r += [(v[k:k + 3], i, k // 3) for k in range(0, len(v) - 2, 3)]
        elif p == 1: r += [(v[k:k + 4], i, k // 4) for k in range(0, len(v) - 3, 4)]
        elif p == 2: r += [((v[k:k + 3] if not k & 1 else [v[k + 1], v[k], v[k + 2]]), i, k) for k in range(len(v) - 2)]
        else: r += [([v[k], v[k + 1], v[k + 3], v[k + 2]], i, k // 2) for k in range(0, len(v) - 3, 2)]
    return r
C3 = lambda c: np.array([c & 31, c >> 5 & 31, c >> 10 & 31], float)
def pack(f): f = np.clip(np.round(f), 0, 31).astype(int); return int(f[0] | f[1] << 5 | f[2] << 10)

class Src:
    def __init__(s, game, org, room, lo, hi, amb):
        P = []; C = []; up = 0; o = np.array(org[room][:3], float)
        for q in [room] + (sh2pc.neighbours(game, room) if sh2pc.in_grid(room) else []):
            try: F = sh2pc.load_room(game, q, keep_decals=True).flatten()
            except Exception: continue
            p = F[0] - o; up = up or convert._up_sign(p); k = (p.max(1) > lo - 1).all(1) & (p.min(1) < hi + 1).all(1); P.append(p[k]); C.append(F[2][k][:, :, :3].astype(float))
        P, C = np.concatenate(P), np.concatenate(C)
        if up < 0: P, C = P[:, [0, 2, 1]], C[:, [0, 2, 1]]
        n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); l = np.linalg.norm(n, axis=1); k = l > 1e-7; s.P, s.n = P[k], n[k] / l[k, None]; s.C = np.minimum(255, np.floor(C[k] * amb / 128)) / 8
        s.lo, s.hi = s.P.min(1), s.P.max(1); a, u, v = s.P[:, 0], s.P[:, 1] - s.P[:, 0], s.P[:, 2] - s.P[:, 0]; s.u, s.v = u, v; s.uu, s.uv, s.vv = (u * u).sum(1), (u * v).sum(1), (v * v).sum(1); s.D = np.maximum(s.uu * s.vv - s.uv ** 2, 1e-14); s.grid = Grid(s.lo, s.hi)
    def near(s, T, n):
        i = s.grid.pick(T.min(0) - .03, T.max(0) + .03); return i[(s.hi[i] > T.min(0) - .03).all(1) & (s.lo[i] < T.max(0) + .03).all(1) & (s.n[i] @ n > .95) & (np.abs(((s.P[i, 0] - T.mean(0)) * s.n[i]).sum(1)) < .04)]
    def at(s, k, p, eps=.004):
        """colours of the source surfaces k at place p"""
        w = p - s.P[k, 0]; wu, wv = (w * s.u[k]).sum(1), (w * s.v[k]).sum(1); b = (s.vv[k] * wu - s.uv[k] * wv) / s.D[k]; g = (s.uu[k] * wv - s.uv[k] * wu) / s.D[k]; h = np.flatnonzero((b > -eps) & (g > -eps) & (b + g < 1 + eps))
        return [s.C[k[i], 0] * (1 - b[i] - g[i]) + s.C[k[i], 1] * b[i] + s.C[k[i], 2] * g[i] for i in h]
def nearest(L, c): return min(L, key=lambda q: np.abs(q - c).max()) if L else None

def cross2(a, b, c): return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
def delaunay(Q, n0):
    """points in the plane, the first n0 = corners of a convex polygon in turn, the others in it or on its edges -> triangles, all turned like the polygon"""
    Q = [tuple(q) for q in Q]; T = [(0, k, k + 1) for k in range(1, n0 - 1)]; sg = 1 if sum(cross2(Q[0], Q[k], Q[k + 1]) for k in range(1, n0 - 1)) > 0 else -1; ar = lambda t: sg * cross2(Q[t[0]], Q[t[1]], Q[t[2]])
    def flip(T):
        for _ in range(200):
            E = {}; done = True
            for ti, t in enumerate(T):
                for k in range(3): E[(t[k], t[(k + 1) % 3])] = (ti, t[(k + 2) % 3])
            used = set()
            for (a, b), (ti, c) in list(E.items()):
                o = E.get((b, a))
                if a > b or not o or ti in used or o[0] in used: continue
                d = o[1]; t1, t2 = (a, d, c), (d, b, c)
                if ar(t1) < 1e-6 or ar(t2) < 1e-6: continue
                A, B, C, D = Q[a], Q[b], Q[c], Q[d]; ang = lambda p, q, r: math.atan2(abs(cross2(p, q, r)), (q[0] - p[0]) * (r[0] - p[0]) + (q[1] - p[1]) * (r[1] - p[1]))
                if ang(C, A, B) + ang(D, A, B) > math.pi + 1e-6: T[ti], T[o[0]] = t1, t2; used |= {ti, o[0]}; done = False
            if done: break
        return T
    T = flip(T)
    for i in range(n0, len(Q)):
        N = []; q = Q[i]
        for t in T:
            c = [sg * cross2(Q[t[k]], Q[t[(k + 1) % 3]], q) for k in range(3)]; L = [math.dist(Q[t[k]], Q[t[(k + 1) % 3]]) for k in range(3)]
            if min(c[k] / max(L[k], 1e-9) for k in range(3)) < -1e-4: N.append(t); continue
            w = [(t[k], t[(k + 1) % 3], i) for k in range(3) if c[k] / max(L[k], 1e-9) > 1e-4]; N += w if w else [t]
        T = flip(N)
    return T

def mend(poly, S, sc):
    """one polygon (3 or 4 corners) -> (polygons with the light of the source, area that was wrong, area still wrong); None: nothing to do"""
    T = np.array([v[:3] for v in poly], float) * sc; N = sum(np.cross(T[k] - T[0], T[k + 1] - T[0]) for k in range(1, len(T) - 1)); A = np.linalg.norm(N) / 2
    if A < .004: return None
    n = N / (2 * A); k = S.near(T, n)
    if not len(k): return None
    mid = T.mean(0); inn = lambda p: p + (mid - p) * min(.5, .012 / max(np.linalg.norm(mid - p), 1e-6)); u = T[1] - T[0]; u /= np.linalg.norm(u); v = np.cross(n, u); flat = lambda p: ((p - T[0]) @ u, (p - T[0]) @ v)
    if np.abs((T - T[0]) @ n).max() > .03: return None
    poly = [tuple(q) for q in poly]; bad = False
    for i in range(len(poly)):               # its own corners
        c = C3(poly[i][6]); q = nearest(S.at(k, inn(T[i])), c)
        if q is not None and np.abs(q - c).max() >= THR and np.linalg.norm(T[i] - mid) > .05: bad = True; poly[i] = poly[i][:6] + (pack(q),)
    X = S.P[k]; cand = [X.reshape(-1, 3), X.mean(1), (X + np.roll(X, 1, 1)).reshape(-1, 3) / 2]; rank = [0] * len(cand[0]) + [1] * (len(cand[1]) + len(cand[2])); e = []
    for i in range(len(T)):                  # along its edges, the same places from both sides
        a, b = T[i], T[(i + 1) % len(T)]; m = int(np.linalg.norm(b - a) / .4); e += [a + (b - a) * z / m for z in range(1, m)]
    if e: cand.append(np.array(e)); rank += [1] * len(e)
    P = np.concatenate(cand); rank = np.array(rank); P2 = np.stack([(P - T[0]) @ u, (P - T[0]) @ v], 1); C2 = [flat(q) for q in T]; near = np.full(len(P), 9.); ok = np.abs((P - T[0]) @ n) < .04; sg = 1 if cross2(C2[0], C2[1], C2[2]) > 0 else -1
    for i in range(len(C2)):
        a, b = np.array(C2[i]), np.array(C2[(i + 1) % len(C2)]); l = np.linalg.norm(b - a)
        if l < 1e-6: continue
        d = sg * ((b[0] - a[0]) * (P2[:, 1] - a[1]) - (b[1] - a[1]) * (P2[:, 0] - a[0])) / l; ok &= d > -.01; snap = np.abs(d) < .03; f = ((P2 - a) @ (b - a)) / l ** 2; P2[snap] = a + f[snap, None] * (b - a); ok &= ~(snap & ((f <= 0) | (f >= 1)))
    ok &= np.min([np.linalg.norm(P2 - q, axis=1) for q in np.array(C2)], 0) > .08; P2, rank = P2[ok], rank[ok]
    if len(P2): _, ix = np.unique(np.round(P2, 2), axis=0, return_index=True); ix = np.array(sorted(ix)); P2, rank = P2[ix], rank[ix]
    want = [S.at(k, inn(T[0] + q[0] * u + q[1] * v)) for q in P2]; pts = [np.array(q) for q in C2]; at = [np.array([q[4], q[5], *C3(q[6]), *[s10(q[3], z) for z in range(3)]], float) for q in poly]; fld = lambda L, t, b: sum(b[z] * L[t[z]] for z in range(3)); used = set(); D0 = [(0, z, z + 1) for z in range(1, len(poly) - 1)]; tri = D0; worst = 0
    base = (list(pts), [a.copy() for a in at])
    def where(L, tri, q):
        best = None
        for t in tri:
            a = cross2(L[t[0]], L[t[1]], L[t[2]])
            if abs(a) < 1e-9: continue
            b = np.array([cross2(L[t[1]], L[t[2]], q) / a, cross2(L[t[2]], L[t[0]], q) / a, 0]); b[2] = 1 - b[0] - b[1]
            if best is None or b.min() > best[1].min(): best = (t, b)
            if b.min() > -1e-6: break
        return best
    while True:
        worst, w = 0, -1
        for i, q in enumerate(P2):
            if i in used or not want[i]: continue
            f = where(pts, tri, q)
            if f is None: continue
            c = fld(at, *f)[2:5]; z = nearest(want[i], c); er = np.abs(z - c).max() - .8 * rank[i]
            if er > worst: worst, w, val = er, i, z
        if worst < THR or len(used) >= CAP: break
        used.add(w); bad = True; f = where(base[0], D0, P2[w]); a = fld(base[1], *f); a[2:5] = val; pts.append(P2[w]); at.append(a); tri = delaunay(pts, len(poly))
    if not bad: return None
    V = list(poly)
    for q, a in zip(pts[len(poly):], at[len(poly):]):
        w = (T[0] + q[0] * u + q[1] * v) / sc; nn = a[5:] / max(np.linalg.norm(a[5:]), 1e-6) * 511; nn = np.round(nn).astype(int); V.append((round(w[0]), round(w[1]), round(w[2]), int((nn[0] & 1023) | (nn[1] & 1023) << 10 | (nn[2] & 1023) << 20), round(a[0]), round(a[1]), pack(a[2:5])))
    if tri is D0: return [poly], A, 0
    # two triangles that make a good four-sided piece are one polygon for the DS
    E = {(t[z], t[(z + 1) % 3]): (ti, t[(z + 2) % 3]) for ti, t in enumerate(tri) for z in range(3)}; L = []; sgn = 1 if cross2(pts[0], pts[1], pts[2]) > 0 else -1
    for (a, b), (ti, c) in E.items():
        o = E.get((b, a))
        if a < b and o:
            q = [c, a, o[1], b]; cr = [sgn * cross2(pts[q[z]], pts[q[(z + 1) % 4]], pts[q[(z + 2) % 4]]) for z in range(4)]
            if min(cr) > 1e-4: g = [at[z][2:5] for z in q]; L.append((np.abs(g[0] + g[2] - g[1] - g[3]).max() - np.linalg.norm(pts[a] - pts[b]), ti, o[0], q))
    out = []; gone = set()
    for _, a, b, q in sorted(L, key=lambda x: x[0]):
        if a not in gone and b not in gone: gone |= {a, b}; out.append([V[z] for z in q])
    out += [[V[z] for z in t] for ti, t in enumerate(tri) if ti not in gone]; return out, A, A if worst >= THR else 0

def one(game, org, SET, room, write):
    f = '%s/%s/%s.hdr' % (SET, room, room); R = hdrpatch.load(f); b = R['b']; sc = 1 / (1 << R['shift']); mo, mc = struct.unpack_from('<2I', b, 76); co, cc, bo, bc, lo, lw = struct.unpack_from('<6I', b, 84)
    W = np.frombuffer(bytes(b[lo:lo + 4 * lw]), '<u4'); B = [list(struct.unpack_from('<HHIII', b, bo + 16 * i)) for i in range(bc)]; X = [decode(W[a:a + l]) for m, nt, a, l, vf in B]
    if any(x is None for x in X): print(room, 'other list format'); return
    V = np.array([v[:3] for x in X for p, vs in x[1] for v in vs], float) * sc
    if not len(V): print(room, 'no hardware-light lists'); return
    S = Src(game, org, room, V.min(0), V.max(0), 160)
    ok = {}; J = []                          # materials whose corner colours come from the file
    for i, x in enumerate(X):
        m = B[i][0]; tx = struct.unpack_from('<h', b, mo + 8 * m)[0]; Y = polys(x[1]); J.append(Y); g = ok.setdefault(m, [0, 0, tx])
        for P, _, _ in Y[::max(1, len(Y) // 40)]:
            T = np.array([v[:3] for v in P[:3]], float) * sc; N = np.cross(T[1] - T[0], T[2] - T[0]); l = np.linalg.norm(N)
            if l < .002: continue
            k = S.near(T, N / l)
            for j in range(3):
                q = S.at(k, T[j] + (T.mean(0) - T[j]) * .05) if len(k) else []
                if q: g[0] += 1; g[1] += min(np.abs(z - C3(P[j][6])).max() for z in q) < 2
    use = {m for m, g in ok.items() if g[2] >= 0 and g[0] and g[1] > .7 * g[0]}; tot = before = after = 0; add = 0; new = []; n0 = n1 = 0
    for i, x in enumerate(X):
        m, nt, a, l, vf = B[i]
        if m not in use: new.append(None); n0 += len(J[i]); n1 += len(J[i]); continue
        hit = {}; extra = []
        for P, pi, k in J[i]:
            r = mend(P, S, sc); tot += 1; n0 += 1
            if r: hit.setdefault(pi, set()).add(k); extra += r[0]; before += r[1]; after += r[2]
        n1 += len(J[i]) - sum(len(h) for h in hit.values()) + len(extra)
        if not extra: new.append(None); continue
        pre, prims = x; keep = []
        for pi, (p, vs) in enumerate(prims):
            h = hit.get(pi)
            if not h: keep.append((p, vs)); continue
            if p in (0, 1): z = p + 3; q = [v for k in range(len(vs) // z) if k not in h for v in vs[k * z:k * z + z]]; keep += [(p, q)] if q else []
            else:                            # a strip is cut where a polygon goes
                nq = len(vs) - 2 if p == 2 else len(vs) // 2 - 1; run = []
                for k in range(nq + 1):
                    if k < nq and k not in h: run.append(k); continue
                    if run:
                        if p == 3: keep.append((3, vs[2 * run[0]:2 * run[-1] + 4]))
                        else: keep.append((0, [v for q in run for v in (vs[q:q + 3] if not q & 1 else [vs[q + 1], vs[q], vs[q + 2]])]))
                    run = []
        
        for z in (4, 3):
            q = [v for t in extra if len(t) == z for v in t]; keep += [(z - 3, q)] if q else []
        nt2 = sum((len(v) // 3 if p == 0 else len(v) // 4 * 2 if p == 1 else len(v) - 2) for p, v in keep); new.append((encode(pre, keep), nt2)); add += nt2 - (nt & 0xfff)
    print(room, 'polygons', n0, '->', n1, 'bad area %.2f -> %.2f m2' % (before, after), 'materials', len(use), 'of', len(ok), flush=True)
    if not write or not before: return
    out = []; 
    for i in range(bc):
        m, nt, a, l, vf = B[i]
        if new[i] is None: w = W[a:a + l].tolist()
        else:
            w, nt2 = new[i]
            if nt2 > 0xfff: w = W[a:a + l].tolist()
            else: nt = nt & 0xf000 | nt2
        struct.pack_into('<HHIII', b, bo + 16 * i, m, nt, len(out), len(w), vf); out += w
    d = np.array(out, '<u4').tobytes(); print('   words', lw, '->', len(out)); b = relocate(b, lo, 4 * lw, d); struct.pack_into('<I', b, 104, len(out)); open(f, 'wb').write(b)

def relocate(b, lo, old, d):
    """new lists in place of the old ones; everything behind them moves, the offsets in the header and the texture table with it"""
    diff = len(d) - old; to, tc = struct.unpack_from('<2I', b, 68); mv = lambda at: struct.pack_into('<I', b, at, struct.unpack_from('<I', b, at)[0] + (diff if struct.unpack_from('<I', b, at)[0] > lo else 0))
    for i in range(tc): mv(to + 16 * i + 8); mv(to + 16 * i + 12)
    for at in (68, 76, 84, 92, 108, 116, 120, 128, 132, 136, 144, 152): mv(at)
    struct.pack_into('<I', b, 8, struct.unpack_from('<I', b, 8)[0] + diff); return b[:lo] + bytearray(d) + b[lo + old:]

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x[:2] != '--']; game, org, S = a[:3]; org = json.load(open(org))
    for r in a[3:] or sorted(os.listdir(S)):
        try: one(game, org, S, r, '--write' in sys.argv)
        except Exception as e: print(r, 'error', repr(e), flush=True)
