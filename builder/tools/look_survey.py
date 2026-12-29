#!/usr/bin/env python3
"""look_survey.py GAME ORIGINS SET OUTDIR ROOM... : draws every room twice from the game's own cameras - the source room with all its neighbours and the
converted room - with textures, clear texels and the room's fog, and reports how much of the picture differs. Finds missing fences, trees, signs and
blinds that a hole check cannot see (something else is drawn behind them).
  OUTDIR/ROOM.txt  share of different picture (mean, worst), then the source triangles missing most, by texture and place
  OUTDIR/ROOM.png  the six worst views: source | converted | difference"""
import os, sys, json, struct, numpy as np
from PIL import Image
K = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); sys.path[:0] = [K + '/tools', K + '/converter']
import hdrpatch
from hdk import render, realcam, convert
from hdk.readers import sh2pc
W, H = 256, 192

def dstex(b):
    """textures of a converted room -> RGBA"""
    to, tc = struct.unpack_from('<2I', b, 68); A = []; b = bytes(b); rgb = lambda p: np.stack([p & 31, p >> 5 & 31, p >> 10 & 31], -1) * 255 // 31
    for i in range(tc):
        w, h, fmt, fl, nc, do, po = struct.unpack_from('<HHBBHII', b, to + 16 * i); o = np.full((h, w, 4), 255, 'u1')
        if fmt == 5:
            n = w * h // 16; t = np.frombuffer(b[do:do + 4 * n], '<u4'); x = np.frombuffer(b[do + 4 * n:do + 6 * n], '<u2').astype(int); q = (t[:, None] >> (2 * np.arange(16, dtype='u4'))) & 3
            pal = np.frombuffer(b[po:po + 2 * nc], '<u2').astype(int); pal = np.concatenate([pal, np.zeros(8, int)]); a = np.minimum((x & 0x3fff) * 2, len(pal) - 4); m = x >> 14
            c = rgb(pal[a[:, None] + np.arange(4)]).astype(float); y = np.stack([c[:, 0], c[:, 1], c[:, 2], c[:, 3]], 1)
            k = m == 1; y[k, 2] = (c[k, 0] + c[k, 1]) / 2; k = m == 3; y[k, 2] = (c[k, 0] * 5 + c[k, 1] * 3) / 8; y[k, 3] = (c[k, 0] * 3 + c[k, 1] * 5) / 8
            p = y[np.arange(n)[:, None], q]; al = np.where((q == 3) & (m < 2)[:, None], 0, 255)
            f = lambda z: z.reshape((h // 4, w // 4, 4, 4) + z.shape[2:]).swapaxes(1, 2).reshape((h, w) + z.shape[2:]); o[..., :3] = f(p); o[..., 3] = f(al)
        else:
            if fmt in (1, 6):                                      # soft edges: 5 or 3 bits of colour, the rest is opacity
                d = np.frombuffer(b[do:do + w * h], 'u1').reshape(h, w); nb = 5 if fmt == 1 else 3; pal = np.frombuffer(b[po:po + 2 * nc], '<u2').astype(int)
                o[..., :3] = rgb(pal[np.minimum(d & ((1 << nb) - 1), len(pal) - 1)]); o[..., 3] = (d >> nb).astype(int) * 255 // ((1 << (8 - nb)) - 1); A.append(o); continue
            bits = {2: 2, 3: 4, 4: 8}.get(fmt)
            if bits is None: A.append(o); continue
            per = 8 // bits; d = np.frombuffer(b[do:do + w * h // per], 'u1'); ix = np.stack([d >> (bits * s) & ((1 << bits) - 1) for s in range(per)], 1).reshape(h, w); pal = np.frombuffer(b[po:po + 2 * nc], '<u2').astype(int)
            o[..., :3] = rgb(pal[np.minimum(ix, len(pal) - 1)]); o[..., 3] = np.where((ix == 0) & (fl & 1 > 0), 0, 255)
        A.append(o)
    return A

def draw(P, UV, T, pics, v, skip, fog, bg):
    """nearest texel that is not clear, up to 6 layers -> picture, triangle, visibility after fog"""
    out = np.zeros((H, W, 3)); thru = np.ones((H, W)); tri = np.full((H, W), -1); vis = np.zeros((H, W)); peel = None; open_ = np.ones((H, W), bool)
    for _ in range(16):
        i, b, z = render.raster(P, v, W, H, skip=skip, peel=peel); g = open_ & (i >= 0)
        if not g.any(): break
        t = i[g]; w = b[g]; uv = UV[t, 0] * w[:, :1] + UV[t, 1] * w[:, 1:] + UV[t, 2] * (1 - w.sum(1, keepdims=True)); col = np.full((len(t), 4), 128.)
        for k in np.unique(T[t]):
            I = pics.get(k) if k >= 0 else None
            if I is not None: m = T[t] == k; h, wd = I.shape[:2]; col[m] = I[np.floor(uv[m, 1] * h).astype(int) % h, np.floor(uv[m, 0] * wd).astype(int) % wd]
        al = col[:, 3] / 255.; al = np.where(al > .85, 1., al); f = np.clip(fog[0] + fog[1] * z[g], 0, 1); y, x = np.nonzero(g); a = al * thru[y, x]
        out[y, x] += (col[:, :3] * f[:, None] + np.array(bg) * (1 - f[:, None])) * a[:, None]; s = (a > .4) & (tri[y, x] < 0); tri[y[s], x[s]] = t[s]; vis[y[s], x[s]] = f[s]; thru[y, x] -= a; open_ = thru > .02; peel = z
        if not (open_ & (i >= 0)).any(): break
    return out + thru[..., None] * np.array(bg, float), tri, vis

def mine(w, P, own):
    """walk points that stand on the room's own floor: beyond it the game shows the next room"""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); k = np.abs(n[:, 1]) > .6 * np.linalg.norm(n, axis=1); F = P[k]; o = own[k]; a, b, c = F[:, 0], F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]
    det = b[:, 0] * c[:, 2] - b[:, 2] * c[:, 0]; det = np.where(abs(det) < 1e-9, 1e9, det); best = np.full(len(w), 9.); r = np.zeros(len(w), bool)
    for i, p in enumerate(w):
        q = p - a; u = (q[:, 0] * c[:, 2] - q[:, 2] * c[:, 0]) / det; v = (b[:, 0] * q[:, 2] - b[:, 2] * q[:, 0]) / det; dy = np.abs(a[:, 1] + u * b[:, 1] + v * c[:, 1] - p[1]); dy[(u < 0) | (v < 0) | (u + v > 1)] = 9
        if len(dy): j = dy.argmin(); r[i] = dy[j] < 1 and o[dy < dy[j] + .15].any()
    return r if r.any() else np.ones(len(w), bool)

def soft(a):
    for ax in (0, 1): a = (np.roll(a, 1, ax) + a + np.roll(a, -1, ax)) / 3
    return a

def one(game, org, S, out, room, nv=48):
    f = '%s/%s/%s.hdr' % (S, room, room); R = hdrpatch.load(f); org = np.array(org[room][:3], float); lo = hi = None; X = []; pics = {}; names = {}
    for q in [room] + sh2pc.neighbours(game, room):
        s = sh2pc.load_room(game, q, keep_decals=True); P, UV, C, M, G = s.flatten(); nn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); P = P + np.where(G == 2, .008, 0)[:, None, None] * (nn / (np.linalg.norm(nn, axis=1, keepdims=True) + 1e-12))[:, None]
        if lo is None: lo, hi = P.reshape(-1, 3).min(0) - 16, P.reshape(-1, 3).max(0) + 16
        k = (P[..., 0].max(1) > lo[0]) & (P[..., 0].min(1) < hi[0]) & (P[..., 2].max(1) > lo[2]) & (P[..., 2].min(1) < hi[2]); base = len(names) + 1000 * (len(X) + 1); T = M.copy()
        for m in set(M[k].tolist()):
            t = s.materials[m]['texture'] if m < len(s.materials) else None; T[M == m] = base + m; names[base + m] = '%s:%s' % (q, t)
            if t in s.textures:
                I = s.texture_rgba(t); r = max(1, max(I.shape[:2]) // 256); I = I[:I.shape[0] // r * r, :I.shape[1] // r * r]; I = I.reshape(I.shape[0] // r, r, I.shape[1] // r, r, -1).astype('f4'); J = I.mean((1, 3)); pics[base + m] = J
                if (G[M == m] == 0).all(): J[..., 3] = np.where((I[..., 3] > 0).mean((1, 3)) >= .5, 255, 0)       # the solid pass does not blend: every texel above 0 is drawn whole
        X.append((P[k] - org, UV[k], T[k], G[k]))
    P, UV, T, G = (np.concatenate([x[i] for x in X]) for i in range(4))
    if convert._up_sign(X[0][0]) < 0: P = P[:, [0, 2, 1]]; UV = UV[:, [0, 2, 1]]
    own = np.concatenate([np.full(len(x[0]), i == 0) for i, x in enumerate(X)])
    fog = realcam.fog(room); w = np.array(R['walk'], float).reshape(-1, 3); w = w[mine(w, P, own)]; w = w[np.linspace(0, len(w) - 1, min(len(w), 60)).astype(int)]; V = realcam.views(game, room, org, w, fog[2] + .5); V = V[np.linspace(0, len(V) - 1, min(len(V), nv)).astype(int)] if len(V) else V
    bk = lambda P, v: ((P[:, 0] - v[:3]) * np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])).sum(1) >= 0
    dp = dict(enumerate(dstex(R['b']))); sz = np.array([R['texsize'][t] if t >= 0 else (1, 1) for t in R['tex']], float)[:, None, :]; UV1 = R['UV'] / sz; T1 = np.array(R['tex']); tr = np.array(R['transparent'], bool); bg = (150, 155, 160) if room[0] == 'c' else (0, 0, 0)
    miss = np.zeros(len(P)); rows = []
    for n, v in enumerate(V):
        a, i0, f0 = draw(P, UV, T, pics, v, bk(P, v), fog, bg); b, i1, f1 = draw(R['P'], UV1, T1, dp, v, bk(R['P'], v) & (~tr | R['oneside']), fog, bg)
        d = np.abs(soft(a) - soft(b)).max(2) / 255; h = d > .14; miss += np.bincount(i0[h & (i0 >= 0)], d[h & (i0 >= 0)], len(P)); rows.append((h.mean(), n, a, b, np.repeat((d * 500).clip(0, 255)[..., None], 3, 2)))
    if not rows: return
    if os.environ.get('MISS'): k_ = (miss > float(os.environ.get('MISSMIN', '4'))) & (G == 0); np.save('%s/%s.miss.npy' % (out, room), np.concatenate([P[k_].reshape(-1, 9), miss[k_][:, None]], 1))      # for groundmend.py ONLY=
    m = np.mean([r[0] for r in rows]); rows.sort(key=lambda r: -r[0]); L = ['%s different %.2f %% worst %.1f %%' % (room, 100 * m, 100 * rows[0][0])]
    c = P.mean(1); per = {}
    for t in np.nonzero(miss > 0)[0]: per.setdefault(int(T[t]), []).append(t)
    for k, t in sorted(per.items(), key=lambda x: -miss[x[1]].sum())[:8]: t = np.array(t); j = t[miss[t].argmax()]; L.append('   %-24s %6.0f points, %4d triangles, group %d, most at %s' % (names.get(k), miss[t].sum(), len(t), G[j], np.round(c[j], 1).tolist()))
    open('%s/%s.txt' % (out, room), 'w').write('\n'.join(L) + '\n'); print(L[0], flush=True)
    Image.fromarray(np.concatenate([np.concatenate(r[2:], 1) for r in rows[::max(1, len(rows) // 12)][:4]]).astype('u1')).save('%s/%s.png' % (out, room))

if __name__ == '__main__':
    game, org, S, out = sys.argv[1:5]; org = json.load(open(org)); os.makedirs(out, exist_ok=True)
    for r in sys.argv[5:]:
        try: one(game, org, S, out, r)
        except Exception as e: print(r, 'error', repr(e))
