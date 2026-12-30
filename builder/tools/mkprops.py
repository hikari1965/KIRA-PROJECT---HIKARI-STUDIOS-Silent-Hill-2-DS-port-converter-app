#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: placed objects and pickups of the PC install (chr/item, chr2/item .mdl) -> one DS pack file. GPL-3.0-or-later.
usage: mkprops.py <install data dir> <3DS port event tables dir> <out props.bin> [--only name,..] [--png DIR]
The lists of what stands where stay in the port's own tables (stagemdl.txt, itemmdl.txt); this tool only reduces the models they name.
Pack (little endian): 'HKP1' u16 models, u16 0; index per model 40 bytes: char name[24] ("folder/name"), u32 offset, u32 size, u16 radius_cm, u16 tris, s16 0 x2
Model blob: u8 textures, u8 first group of the plain version (0 = only one version; the groups before it are the detailed one), u8 pos_shift (1 unit of a vertex = 2^shift / 4096 m; 128 + n: 1 / 2^n), u8 0, u16 groups, u16 lists; groups x { s16 bone (-1 = fixed), s16 centre_cm[3], u16 radius_cm, u16 tris };
  hdr per texture 16 bytes: u16 w, h; u8 flags (1 = colour 0 is clear, 2 = 256 colours), pad; u16 avg colour, u32 texel offset, u32 palette offset;
  per list 12 bytes: u8 group, u8 texture (255 none), u16 colour, u32 offset, u32 words. Offsets from the blob start."""
import os, re, struct, sys, math
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..', 'converter'))
import hdkchar_sh2 as H
from hdk import simplify as S, textures as TX
from hdkactor import pack_list
from hkastrip import strips as mkstrips
from PIL import Image
U = 500.0; C = H.C
MOVING = {'cub': (1,), 'lsi': (0x12, 0x13, 0x32, 0x33, 0x1e, 0x1f, 0x3e, 0x3f)}            # bones the stage code moves (falling stairs)
KIND_MOVING = {0x530: (0, 1)}                                                 # lift gates

def target(ext, n, name):
    if name == 'cub': return min(n, 780 if n > 1000 else 300)      # the cube of the labyrinth is looked at in close-up: six faces, told apart by the colour of their eyes
    if name == 'tlr': return 560
    if name == 'gom': return 420
    t = (n if n <= 280 else 200) if ext < .3 else 90 if ext < .7 else 130 if ext < 1.4 else 180 if ext < 2.6 else 230 if ext < 4 else 300
    return min(n, t)

NEAR = dict(b_dha=3.5, dhv=3.5, tom=3.5, dhb=2.5, dm2=2.5, tvc=2.5, nak=2.5, pxx=2.5, kum=2.5, mne=6, neo=2.5, nef=2.5, nep=2.5, fan=2.5, bab=5, b_ell=2.5, org=2.5, box=4.4, b_clo=2.5, s0x=2.5, b_pia=3.5, w7x=2.5)
#                                                                      # models with a second, detailed version for close by: name -> times the plain number
PLAIN = dict(c1b=2.1, c3b=1.9, c5b=1.9, c9b=1.9, c4b=1.4, c7b=1.4, cbb=1.4)      # cars whose plain version fell apart at the usual number
def near_of(name): return NEAR.get(name, 2.5 if re.match(r'c[1-9abc]b$', name) else 0)

def load(data, folder, name, moving):
    full = name[:-6] if name.endswith('_notex') else name                       # '_notex': the same model without its picture (the game shares one): read the one with it
    m = H.load_model(os.path.join(data, 'chr2/item' if folder == 'item2' else 'chr/item', full + '.mdl'))
    par = m['parent']; own = {}
    for b in range(m['bones']):
        q = b
        while q >= 0 and q not in moving: q = par[q]
        own[b] = q
    P, UV, M, G, K = [], [], [], [], []
    for pr in m['prims']:
        ci = H.prim_container(m, pr); col = [min(1, max(0, x)) for x in pr['diffuse']]
        for t in H.strips(m['idx'], pr):
            v = []; bn = []
            for q in t:
                b = pr['bmap'][m['bi0'][q]] if m['bi0'][q] < len(pr['bmap']) else 0
                v.append((np.append(m['pos'][q], 1.0) @ m['mats'][b])[:3]); bn.append(own[b])
            P.append(v); UV.append([m['uv'][q] for q in t]); M.append(ci); G.append(max(bn, key=bn.count)); K.append(col)
    P = np.array(P, float) @ C.T / U
    return m, P, np.array(UV, float), np.array(M, int), np.array(G, int), np.array(K, float)

def gbox(P, g):
    q = P.reshape(-1, 3); c = (q.max(0) + q.min(0)) / 2; return struct.pack('<h3hHH', g, *(int(round(x * 100)) for x in c), int(np.linalg.norm(q - c, axis=1).max() * 100) + 1, len(P))

def picture(m, ci, cache={}):
    k = (id(m), ci)
    if k not in cache:
        f = H.container_full(m['conts'][ci]); cache[k] = None if f is None else np.clip(f, 0, 255).astype(np.uint8)
    return cache[k]

def cover(img, uvs):
    """texels no triangle of the source uses (blue or white filler) take the colour of the nearest used one: a reduced mesh may touch them"""
    h, w = img.shape[:2]; k = max(1, max(h, w) // 512); a = np.asarray(Image.fromarray(img).resize((w // k, h // k), Image.BOX)).astype(np.int32).copy(); h, w = a.shape[:2]
    m = np.zeros((h, w), bool); from PIL import ImageDraw
    mi = Image.new('1', (w, h)); dr = ImageDraw.Draw(mi)
    for t in uvs:
        q = (t - np.floor(t.min(0))) * [w, h]
        for ox in (0, -w):
            for oy in (0, -h):
                if q[:, 0].max() + ox > 0 and q[:, 1].max() + oy > 0: dr.polygon([(float(x) + ox - .5, float(y) + oy - .5) for x, y in q], fill=1)
    m = np.array(mi)
    if not m.any(): return img
    for _ in range(w + h):
        if m.all(): break
        s = np.zeros_like(a); c = np.zeros((h, w), int)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            r = np.roll(m, (dy, dx), (0, 1)); s += np.roll(a, (dy, dx), (0, 1)) * r[..., None]; c += r
        n = ~m & (c > 0); a[n] = s[n] // c[n][:, None]; m |= n
    return a.astype(np.uint8)

def clusters(P, cell):
    """separate things of one model (benches, bodies, flights of stairs): connected cells of a coarse grid -> number per triangle"""
    k = np.floor(P.mean(1) / cell).astype(int); u, inv = np.unique(k, axis=0, return_inverse=True); inv = inv.reshape(-1); at = {tuple(x): i for i, x in enumerate(u.tolist())}; par = list(range(len(u)))
    def f(x):
        while par[x] != x: par[x] = par[par[x]]; x = par[x]
        return x
    for (x, y, z), i in at.items():
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    j = at.get((x + dx, y + dy, z + dz))
                    if j is not None: par[f(i)] = f(j)
    r = np.array([f(i) for i in range(len(u))])[inv]; _, r = np.unique(r, return_inverse=True); r = r.reshape(-1)
    # long connected things (walls of a street, the stair shaft): cut every 5 m
    out = r * 0; nxt = 0
    for c in range(r.max() + 1):
        q = np.nonzero(r == c)[0]; e = np.ptp(P[q].reshape(-1, 3), axis=0)
        if e.max() < 7: out[q] = nxt; nxt += 1; continue
        k = np.floor((P[q].mean(1) - P[q].reshape(-1, 3).min(0)) / 5).astype(int); _, v = np.unique(k, axis=0, return_inverse=True); v = v.reshape(-1); out[q] = nxt + v; nxt += v.max() + 1
    return out

def reduce(P, UV, M, G, n):
    if len(P) <= n: return P, UV, M, G
    g = G * 0
    for i, u in enumerate(sorted(set(G.tolist()))): g[G == u] = i
    ids = sorted(set(G.tolist())); best = None
    for uvt, t1 in ((.03, .1), (.08, .2), (.2, .4), (.6, 1.0)):
        ext = np.ptp(P.reshape(-1, 3), axis=0).max(); tol = ext * .004
        p, uv, _, mm, gg = S.simplify(P, UV, np.zeros((len(P), 3, 3)), M, g, n, border_weight=6.0, min_dot=0.1, uv_tol=uvt, col_tol=1e9,
                                      weld_tol=max(2e-5, ext * .0006), tol0=tol, tol1=max(tol, ext * .03 * t1 / .1))
        if best is None or len(p) < len(best[0]): best = (p, uv, mm, gg)
        if len(p) <= n * 1.25: break
    p, uv, mm, gg = best
    if len(p) > n * 1.6:
        nv, nuv, _, i, _ = H.cluster_reduce(P, UV, np.zeros((len(P), 3, 3)), np.arange(len(P)), int(n * 1.2)); p, uv, mm, gg = nv, nuv, M[i], g[i]
    return p, uv, mm, np.array([ids[int(x)] for x in gg])

def model(data, folder, name, moving, log=print, near=None):
    near = near_of(name) if near is None else near
    m, P, UV, M, G, K = load(data, folder, name, moving); n0 = len(P); ext = np.ptp(P.reshape(-1, 3), axis=0).max()
    tint = {}
    for c in set(M.tolist()): tint[c] = K[M == c].mean(0)
    # one thing, or many spread over the map: then each gets its own share and its own bounds (drawn only when in view)
    cl = clusters(P, min(.6, ext * .07)) if ext > 1.2 and name != 'tlr' else np.zeros(n0, int); R = []; bones = []
    ids_ = sorted(set(cl.tolist())); want = sum(target(np.ptp(P[cl == c].reshape(-1, 3), axis=0).max(), int((cl == c).sum()), name) for c in ids_); cap_ = 800 if ext < 6 and name != 'cub' else 1e9; fit = min(1, cap_ / want)
    if len(ids_) > 200: cl[:] = 0; ids_ = [0]; fit = 1
    first_far = 0
    plain = PLAIN.get(name, 1) if near else 1
    for times in ([near, plain] if near else [1]):                                  # the detailed groups first, the plain ones behind them
        if near and times == plain: first_far = len(bones)
        for c in ids_:
            for g in sorted(set(G[cl == c].tolist())):
                q = np.nonzero((cl == c) & (G == g))[0]; e = np.ptp(P[q].reshape(-1, 3), axis=0).max()
                keep = q[H.visible(P[q], size=max(.0006, e / 260))] if len(q) > 40 else q
                if not len(keep): continue
                a_, b_, c_, _ = reduce(P[keep], UV[keep], M[keep], G[keep] * 0, max(12, int(target(e, len(q), name) * fit * times))); R.append((a_, b_, c_, np.full(len(a_), len(bones)))); bones.append(g)
    if name == 'cub':                                                               # the twelve eyes stay as they are, 5 mm out of the reduced faces
        t = UV.mean(1); q = np.nonzero(((t[:, 0] > .86) & (t[:, 1] < .535)) | ((t[:, 0] > .045) & (t[:, 0] < .315) & (t[:, 1] > .33) & (t[:, 1] < .47)))[0]
        out_ = P[q].mean(1) - [0, .65, 0]; k = np.abs(out_).argmax(1); d_ = np.zeros((len(q), 1, 3)); d_[np.arange(len(q)), 0, k] = np.sign(out_[np.arange(len(q)), k]) * .005
        R.append((P[q] + d_, UV[q], M[q], np.full(len(q), bones.index(1))))
    P1, UV1, M1, G1 = (np.concatenate([r[i] for r in R]) for i in range(4))
    shift = 0
    while np.abs(P1).max() * 4096 / (1 << shift) > 32000: shift += 1
    # small things: a finer unit (negative shift is stored + 128)
    fine = 0
    while fine < 4 and np.abs(P1).max() * 4096 * (2 << fine) < 32000 and ext < 1: fine += 1
    unit = 4096 / (1 << shift) * (1 << fine)
    out = bytearray(); groups = sorted(set(G1.tolist())); texs = []; lists = []; seen = {}
    nrm = np.cross(P1[:, 1] - P1[:, 0], P1[:, 2] - P1[:, 0]); ln = np.linalg.norm(nrm, axis=1, keepdims=True); nrm = nrm / (ln + 1e-12)
    vid = {}; key = np.round(P1.reshape(-1, 3) / max(1e-5, ext * .0005)).astype(int)
    farv = np.repeat(G1 >= first_far, 3) if first_far else np.zeros(len(key), bool); key = np.concatenate([key, farv[:, None].astype(int)], 1)      # the two versions do not smooth each other
    for i, k in enumerate(map(tuple, key.tolist())): vid.setdefault(k, []).append(i // 3)
    def vnormal(t, k):
        q = nrm[t]; a = np.zeros(3)
        for j in vid[tuple(key[t * 3 + k].tolist())]:
            if nrm[j] @ q > .55: a += nrm[j] * ln[j]
        l = np.linalg.norm(a); return a / l if l > 1e-12 else q
    for c in sorted(set(M1.tolist())):
        sel = np.nonzero(M1 == c)[0]; img = picture(m, c) if c >= 0 else None; img = None if img is None else cover(img, UV[M == c]); ti = 255; box = None
        if img is not None:
            u = UV1[sel].reshape(-1, 2); base = np.floor(UV1[sel].reshape(-1, 6)[:, :2] * 0 + np.floor(UV1[sel].min(1)))
            uu = UV1[sel] - base[:, None, :]                                    # each triangle into the first repeat
            lo, hi = uu.reshape(-1, 2).min(0), uu.reshape(-1, 2).max(0)
            h, w = img.shape[:2]
            if (hi <= 1.02).all():                                              # crop to the part that is used
                x0, y0 = max(0, int(lo[0] * w) - 1), max(0, int(lo[1] * h) - 1); x1, y1 = min(w, int(math.ceil(hi[0] * w)) + 1), min(h, int(math.ceil(hi[1] * h)) + 1)
            else: x0, y0, x1, y1 = 0, 0, w, h
            sub = np.ascontiguousarray(img[y0:max(y1, y0 + 1), x0:max(x1, x0 + 1)])
            if sub.shape[2] == 3: sub = np.dstack([sub, np.full(sub.shape[:2], 255, np.uint8)])
            cap = 64 if ext < 1.4 else 128; size = []
            for s in (sub.shape[1], sub.shape[0]):
                q = 8
                while q < s * .75 and q < cap: q *= 2
                size.append(q)
            if size[0] * size[1] > 64 * 128: size[1] = 64
            if name == 'cub': size = [256, 256]
            ua = sub[:, :, 3] < 8; cut = bool(.02 < ua.mean() < .93) and not name.startswith('x_')      # (pickups: the alpha is how much they shine, not holes)
            #              # (a door whose picture is clear all over is drawn solid: its opacity is not used)
            if cut: sub[:, :, 3] = np.where(sub[:, :, 3] < 8, 0, 255)
            tc = np.clip(tint[c], 0, 1); sub[:, :, :3] = np.clip(sub[:, :, :3] * (tc if tc.max() > .05 else 1), 0, 255)
            e = TX.encode(sub, size[0], size[1], cut, force_bpp=8 if name == 'cub' else 4); ti = len(texs)
            op = sub[sub[:, :, 3] > 100][:, :3] if (sub[:, :, 3] > 100).any() else sub.reshape(-1, 4)[:, :3]; av = op.mean(0).astype(int) >> 3
            texs.append((size[0], size[1], (1 if cut else 0) | (2 if name == 'cub' else 0), int(av[0] | av[1] << 5 | av[2] << 10), e)); box = (x0 / w, y0 / h, (x1 - x0) / w, (y1 - y0) / h)
            UV1[sel] = np.dstack([(uu[..., 0] - box[0]) / box[2] * size[0], (uu[..., 1] - box[1]) / box[3] * size[1]])
        dc = [int(x * 31) for x in tint[c]]; dc = dc if c >= 0 or min(dc) < 29 else [20, 19, 18]; colr = dc[0] | dc[1] << 5 | dc[2] << 10
        for gi, g in enumerate(groups):
            T = []
            for t in sel[G1[sel] == g]:
                tri = []
                for k in range(3):
                    x, y, z = (int(round(v * unit)) for v in P1[t, k]); n = np.clip(np.round(vnormal(t, k) * 511), -511, 511).astype(int)
                    nw = (int(n[0]) & 1023) | (int(n[1]) & 1023) << 10 | (int(n[2]) & 1023) << 20
                    uw = None if ti == 255 else (int(np.clip(round(UV1[t, k, 0] * 16), -32768, 32767)) & 0xFFFF) | (int(np.clip(round(UV1[t, k, 1] * 16), -32768, 32767)) & 0xFFFF) << 16
                    tri.append((uw, nw, (x & 0xFFFF) | (y & 0xFFFF) << 16, z & 0xFFFF))
                if len({v[2:] for v in tri}) == 3: T.append(tuple(tri))
            if not T: continue
            cmds = [(0x30, [0x7FFF if ti != 255 else colr])]
            loose = []
            for v, used in mkstrips(T):
                if len(used) == 1: loose += v; continue
                cmds.append((0x40, [2]))
                for a in v: cmds += ([] if a[0] is None else [(0x22, [a[0]])]) + [(0x21, [a[1]]), (0x23, [a[2], a[3]])]
            if loose:
                cmds.append((0x40, [0]))
                for a in loose: cmds += ([] if a[0] is None else [(0x22, [a[0]])]) + [(0x21, [a[1]]), (0x23, [a[2], a[3]])]
            lists.append((gi, ti, colr, pack_list(cmds)[1:]))
    hd = 8 + 12 * len(groups) + 16 * len(texs) + 12 * len(lists); off = hd; body = bytearray(); tt = b''; lt = b''
    for w, h, fl, av, e in texs:
        o1 = off + len(body); body += e['data']; o2 = off + len(body); body += e['pal']; body += bytes(-len(body) % 4)
        tt += struct.pack('<HHBBHII', w, h, fl, 0, av, o1, o2)
    for g, t, c, l in lists: lt += struct.pack('<BBHII', g, t, c, off + len(body), len(l)); body += struct.pack('<%dI' % len(l), *l)
    blob = struct.pack('<BBBBHH', len(texs), first_far, shift if not fine else 128 + fine, 0, len(groups), len(lists)) + b''.join(gbox(P1[G1 == g], bones[g]) for g in groups) + tt + lt + bytes(body)
    rad = np.linalg.norm(P1.reshape(-1, 3), axis=1).max()
    log('  %-22s %5d -> %4d tris, %.2f m, %d things, %d pictures %s, %5.1f KB' % (folder + '/' + name, n0, len(P1), ext, len(groups), len(texs), [(t[0], t[1]) for t in texs], len(blob) / 1024))
    return blob, rad, len(P1), (P1, UV1, M1, nrm, texs)

def preview(res, path, size=200):
    """two views, flat lit, textured: a look at the reduction"""
    P, UV, M, N, texs = res; im = np.full((size, size * 2, 3), 40, np.uint8); ids = {c: i for i, c in enumerate(sorted(x for x in set(M.tolist()) if x >= 0))}
    c0 = (P.reshape(-1, 3).max(0) + P.reshape(-1, 3).min(0)) / 2; s = size * .45 / (np.linalg.norm(P.reshape(-1, 3) - c0, axis=1).max() + 1e-9)
    for view, (ya, pa) in enumerate(((.6, .45), (3.6, .45))):
        ry = np.array([[math.cos(ya), 0, math.sin(ya)], [0, 1, 0], [-math.sin(ya), 0, math.cos(ya)]]); rx = np.array([[1, 0, 0], [0, math.cos(pa), -math.sin(pa)], [0, math.sin(pa), math.cos(pa)]]); R = rx @ ry
        Q = (P - c0) @ R.T; Z = np.full((size, size), -1e9)
        for t in range(len(P)):
            a = Q[t, :, :2] * [s, -s] + size / 2; x0, y0 = np.floor(a.min(0)).astype(int).clip(0, size - 1); x1, y1 = np.ceil(a.max(0)).astype(int).clip(0, size - 1)
            d = (a[1, 0] - a[0, 0]) * (a[2, 1] - a[0, 1]) - (a[2, 0] - a[0, 0]) * (a[1, 1] - a[0, 1])
            if abs(d) < 1e-9: continue
            X, Y = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
            u = ((X - a[0, 0]) * (a[2, 1] - a[0, 1]) - (a[2, 0] - a[0, 0]) * (Y - a[0, 1])) / d; v = ((a[1, 0] - a[0, 0]) * (Y - a[0, 1]) - (X - a[0, 0]) * (a[1, 1] - a[0, 1])) / d
            ok = (u >= -.001) & (v >= -.001) & (u + v <= 1.001); z = Q[t, 0, 2] + u * (Q[t, 1, 2] - Q[t, 0, 2]) + v * (Q[t, 2, 2] - Q[t, 0, 2]); zz = Z[y0:y1 + 1, x0:x1 + 1]; ok &= z > zz
            if not ok.any(): continue
            sh = .55 + .45 * abs((R @ N[t])[2])
            if M[t] >= 0 and M[t] in ids and ids[M[t]] < len(texs):
                w, h, fl, _, e = texs[ids[M[t]]]; pal = np.frombuffer(e['pal'], '<u2'); dt = np.frombuffer(e['data'], np.uint8)
                uv = UV[t, 0] + u[..., None] * (UV[t, 1] - UV[t, 0]) + v[..., None] * (UV[t, 2] - UV[t, 0]); i = (np.floor(uv[..., 1]).astype(int) % h) * w + np.floor(uv[..., 0]).astype(int) % w
                ix = (dt[i // 2] >> (4 * (i % 2))) & 15; cc = pal[ix]; rgb = np.stack([(cc & 31) * 8, (cc >> 5 & 31) * 8, (cc >> 10 & 31) * 8], -1) * sh
                if fl: ok &= ix > 0
            else: rgb = np.full(X.shape + (3,), 170 * sh)
            zz[ok] = z[ok]; im[y0:y1 + 1, view * size + x0:view * size + x1 + 1][ok] = rgb[ok].astype(np.uint8)
    Image.fromarray(im).save(path)

def job(a):
    data, f, n, mv, png = a
    import io, contextlib
    s = []
    try:
        blob, rad, nt, res = model(data, f, n, mv, s.append)
        if png: preview(res, os.path.join(png, f + '_' + n + '.png'))
        return f, n, blob, rad, nt, s
    except Exception as e:
        import traceback; return f, n, None, 0, 0, ['  %s/%s FAILED %s' % (f, n, traceback.format_exc()[-300:])]

def main():
    a = sys.argv[1:]; opt = {}
    for k in ('--only', '--png', '--list', '--add'):       # --list FILE: another table of the same shape; --add PACK: put these models behind the ones of an existing pack
        if k in a: i = a.index(k); opt[k] = a[i + 1]; del a[i:i + 2]
    data, ev, out = a[:3]; names = {}
    for fn in [opt['--list']] if '--list' in opt else [os.path.join(ev, 'stagemdl.txt'), os.path.join(ev, 'itemmdl.txt')]:
        for l in open(fn):
            q = l.split()
            if len(q) < 4: continue
            kd = int(q[1], 16); mv = names.setdefault((q[2], q[3]), set()); mv |= set(MOVING.get(q[3], ())) | set(KIND_MOVING.get(kd, ()))
    if '--only' in opt: names = {k: v for k, v in names.items() if k[1] in opt['--only'].split(',')}
    if '--png' in opt: os.makedirs(opt['--png'], exist_ok=True)
    from multiprocessing import Pool
    with Pool(int(os.environ.get('JOBS', '4'))) as p: res = p.map(job, [(data, f, n, sorted(mv), opt.get('--png')) for (f, n), mv in sorted(names.items())], 1)
    if '--add' in opt:
        b = open(opt['--add'], 'rb').read(); have = struct.unpack_from('<H', b, 4)[0]; old = [struct.unpack_from('<24sIIHHhh', b, 8 + 40 * i) for i in range(have)]; new = {f + '/' + n for f, n, blob, *_ in res if blob}
        res = [(q[0].split(b'\0')[0].decode().split('/') + [b[q[1]:q[1] + q[2]], (q[3] - 1) / 100, q[4], []]) for q in old if q[0].split(b'\0')[0].decode() not in new] + [list(r) for r in res]
    res2 = [r for r in res if r[2]]; off = 8 + 40 * len(res2); idx = b''; body = b''
    for f, n, blob, rad, nt, s in res:
        if s: print('\n'.join(s))
        if blob is None: continue
        blob += bytes(-len(blob) % 4); idx += struct.pack('<24sIIHHhh', (f + '/' + n).encode(), off + len(body), len(blob), min(65535, int(rad * 100) + 1), nt, 0, 0); body += blob
    open(out, 'wb').write(struct.pack('<4sHH', b'HKP1', len(res2), 0) + idx + body); print('%d models, %d KB, %d failed' % (len(res2), (off + len(body)) // 1024, len(res) - len(res2)))
if __name__ == '__main__': main()
