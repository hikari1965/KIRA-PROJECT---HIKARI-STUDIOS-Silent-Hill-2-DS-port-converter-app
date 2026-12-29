"""Decals: thin pictures laid over a room's surfaces (stains, writing, contact shadows, cracks, wire fences). GPL-3.0-or-later.
They skip the room's reducer (it would melt them into the wall behind) and get one shared picture sheet with real translucency
(DS format A3I5: 32 colours, 8 levels of opacity); the engine draws them last, a hair nearer than the surface they lie on."""
import numpy as np
from PIL import Image
from . import simplify

KEY = '__decals__'
FMT_A3I5 = 1
GAP = .012                    # pictures closer than this (share of the source sheet) count as one


def _islands(uvb):
    """boxes (n, 4: u0 v0 u1 v1) that touch belong together -> island number per box"""
    n = len(uvb); lab = -np.ones(n, int); boxes = []
    for i in np.argsort(-(uvb[:, 2] - uvb[:, 0]) * (uvb[:, 3] - uvb[:, 1])):
        b = uvb[i]; hit = [k for k, q in enumerate(boxes) if q is not None and b[0] < q[2] + GAP and b[2] > q[0] - GAP and b[1] < q[3] + GAP and b[3] > q[1] - GAP]
        if not hit:
            boxes.append(b.copy()); lab[i] = len(boxes) - 1; continue
        k = hit[0]
        for h in hit:
            q = boxes[h]; boxes[k] = np.array([min(boxes[k][0], q[0], b[0]), min(boxes[k][1], q[1], b[1]), max(boxes[k][2], q[2], b[2]), max(boxes[k][3], q[3], b[3])])
            if h != k: lab[lab == h] = k; boxes[h] = None
        lab[i] = k
    return lab, boxes


def _pack(sizes, W, H):
    """shelves: [(w, h)] -> [(x, y)] or None"""
    pos = [None] * len(sizes); x = y = sh = 0
    for i in sorted(range(len(sizes)), key=lambda i: (-sizes[i][1], -sizes[i][0])):
        w, h = sizes[i]
        if x + w > W: x = 0; y += sh; sh = 0
        if w > W or y + h > H: return None
        pos[i] = (x, y); x += w; sh = max(sh, h)
    return pos


def split(P, UV, C, M, G):
    k = G == 2
    return (P[~k], UV[~k], C[~k], M[~k], G[~k]), (P[k], UV[k], C[k], M[k], G[k])


def prepare(scene, d, log, max_bytes=32768, lift=0.006):
    """d: decal soup in room coordinates -> (P, UV into the sheet, C, M (new materials), G), sheet"""
    P, UV, C, M, G = d
    tex = [scene.materials[m]['texture'] if m < len(scene.materials) else None for m in M]
    ok = np.array([t is not None for t in tex]); area = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2
    ok &= area > 1e-6
    if not ok.any(): return None, None
    P, UV, C, M = P[ok], UV[ok], C[ok], M[ok]; tex = [t for t, o in zip(tex, ok) if o]; n0 = len(P)
    # one side is enough for a pair of the same three corners (two-sided material)
    q = np.round(P * 500).astype(np.int64) @ np.array([1, 1 << 20, 1 << 40]); _, first = np.unique(np.column_stack([np.sort(q, axis=1), M]), axis=0, return_index=True)
    first.sort(); P, UV, C, M = P[first], UV[first], C[first], M[first]; tex = [tex[i] for i in first]
    UV = UV - np.floor(UV.min(1) + 1e-4)[:, None, :]
    keys = sorted(set(tex), key=str); tix = np.array([keys.index(t) for t in tex]); isl = []; owner = np.zeros(len(P), int); boxes = []
    for ti, k in enumerate(keys):
        s = np.nonzero(tix == ti)[0]; lab, bx = _islands(np.column_stack([UV[s].min(1), UV[s].max(1)]))
        for j, b in enumerate(bx):
            if b is None: continue
            owner[s[lab == j]] = len(boxes); boxes.append((ti, b)); isl.append((lab == j).sum())
    if len(boxes) > 40:                                       # a mesh with its own unwrapping: keep each source picture's used part as one
        owner = np.zeros(len(P), int); nb = []
        for ti in range(len(keys)):
            k = tix == ti; owner[k] = len(nb); nb.append((ti, np.concatenate([UV[k].reshape(-1, 2).min(0), UV[k].reshape(-1, 2).max(0)])))
        boxes = nb
    img = {ti: scene.texture_rgba(k) for ti, k in enumerate(keys)}
    rect = []
    for ti, b in boxes:
        h, w = img[ti].shape[:2]; x0, y0 = int(np.floor(b[0] * w)), int(np.floor(b[1] * h)); rect.append((x0, y0, max(x0 + 1, min(x0 + 2 * w, int(np.ceil(b[2] * w)))), max(y0 + 1, min(y0 + 2 * h, int(np.ceil(b[3] * h))))))
    best = None
    for sc in (.5, .375, .25, .1875, .125, .09, .0625, .04, .03, .02):
        sizes = [(max(4, int(round((r[2] - r[0]) * sc))) + 2, max(4, int(round((r[3] - r[1]) * sc))) + 2) for r in rect]
        for W, H in ((64, 64), (128, 64), (128, 128), (256, 128), (128, 256)):
            if W * H > max_bytes: continue
            p = _pack(sizes, W, H)
            if p: best = (sc, W, H, sizes, p); break
        if best and (best[0] >= .25 or best[1] * best[2] >= max_bytes // 2): break
        if best: break
    if not best: return None, None
    sc, W, H, sizes, pos = best; sheet = np.zeros((H, W, 4), np.float64)
    nuv = np.zeros_like(UV)
    va = C[:, :, 3].astype(float).mean(1) if C.shape[2] > 3 else np.full(len(P), 255.0)
    for i, ((ti, b), r, (w, h), (x, y)) in enumerate(zip(boxes, rect, sizes, pos)):
        a = img[ti]; ys = np.arange(r[1], r[3]) % a.shape[0]; xs = np.arange(r[0], r[2]) % a.shape[1]; s = a[ys][:, xs].astype(np.float64)
        al = s[..., 3:] / 255.0; pm = np.concatenate([s[..., :3] * al, s[..., 3:]], 2)                  # colours weighted by opacity
        t = np.stack([np.asarray(Image.fromarray(pm[..., c].astype(np.float32)).resize((w - 2, h - 2), Image.BOX)) for c in range(4)], -1)
        cell = np.pad(t, ((1, 1), (1, 1), (0, 0)), mode='edge'); sheet[y:y + h, x:x + w] = cell
        k = owner == i; W0, H0 = a.shape[1], a.shape[0]
        nuv[k, :, 0] = (x + 1 + (UV[k, :, 0] * W0 - r[0]) * (w - 2) / (r[2] - r[0])) / W; nuv[k, :, 1] = (y + 1 + (UV[k, :, 1] * H0 - r[1]) * (h - 2) / (r[3] - r[1])) / H
    al = sheet[..., 3:] / 255.0; rgb = np.where(al > .004, sheet[..., :3] / np.maximum(al, .004), 0).clip(0, 255)
    op = al[..., 0] > .06; flat = rgb[op] if op.any() else np.zeros((1, 3))
    qim = Image.fromarray(flat.reshape(1, -1, 3).astype(np.uint8)).quantize(32, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE); pal = np.array((qim.getpalette() + [0] * 96)[:96], int).reshape(32, 3)
    idx = np.zeros((H, W), int); idx[op] = np.asarray(qim).reshape(-1) if op.any() else 0
    a3 = np.clip(np.round(al[..., 0] * 7), 0, 7).astype(int); data = (idx | a3 << 5).astype(np.uint8).tobytes(); p5 = ((pal * 31 + 127) // 255).clip(0, 31)
    enc = {'fmt': FMT_A3I5, 'w': W, 'h': H, 'data': data, 'pal': (p5[:, 0] | p5[:, 1] << 5 | p5[:, 2] << 10).astype('<u2').tobytes(), 'psnr': 30.0, 'cutout': False, 'decal': True,
           'preview': rgb.astype(np.uint8)}
    # nothing to see there: triangles over clear texels only
    see = np.ones(len(P), bool)
    for t in range(len(P)):
        u = nuv[t] * [W, H]; x0, y0 = np.floor(u.min(0)).astype(int).clip(0, [W - 1, H - 1]); x1, y1 = np.ceil(u.max(0)).astype(int).clip(1, [W, H]); see[t] = a3[y0:max(y1, y0 + 1), x0:max(x1, x0 + 1)].max() > 0
    P, nuv, C, M, owner = P[see], nuv[see], C[see], M[see], owner[see]
    if not len(P): return None, None
    # fewer triangles: flat patches melt together, outlines and picture positions stay
    n1 = len(P); mm = {}; M2 = np.zeros(len(P), int)
    for m in sorted(set(M.tolist())):
        md = dict(scene.materials[m]); md.update(texture=KEY, two_sided=True, decal=True); scene.materials.append(md); mm[m] = len(scene.materials) - 1; M2[M == m] = mm[m]
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12; P = P + n[:, None, :] * lift
    if n1 > 60:
        g = owner * 64 + 0; P, nuv, C, M2, g = simplify.simplify(P, nuv, C, M2, owner.copy(), max(40, n1 // 5), border_weight=60.0, uv_tol=.012, col_tol=60, tol0=.004, tol1=.02)
    log('  %s: %d decal triangles -> %d, sheet %dx%d at %.2f, %d pictures' % (scene.name, n0, len(P), W, H, sc, len(boxes)))
    return (P, nuv, C, M2, np.full(len(P), 2)), enc


def split_parts(scene, P, UV, C, M, G):
    """pieces the story switches: kept out of the room's reducer"""
    ids = [i for i, m in enumerate(scene.materials) if m.get('part')]; k = np.isin(M, ids)
    return (P[~k], UV[~k], C[~k], M[~k], G[~k]), (P[k], UV[k], C[k], M[k], G[k])


def reduce_parts(d):
    out = []; P, UV, C, M, G = d
    for m in sorted(set(M.tolist())):
        k = M == m; q = (P[k], UV[k], C[k], M[k], G[k]); n = int(k.sum())
        if n > 70:
            from . import repair
            for part in (3, 2, 0):                                # a plain shell can lose a corner and then cuts through the room: ask for less, or leave it whole
                r = simplify.simplify(*q, max(60, n // part), border_weight=60.0, tol0=.004, tol1=.03) if part else q
                if not part or not (repair.strays(q, r, step=.12, cell=.12, share=.08) | repair.plain_strays(q, r)).any(): break
            q = r
        out.append(q)
    return tuple(np.concatenate([o[i] for o in out]) for i in range(5))
