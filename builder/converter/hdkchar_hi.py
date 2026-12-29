#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: close-up figures. The same skeleton as hdkchar_sh2.py makes, but with the original head shape and the model's own
textures (UVs kept), for staged scenes and close shots; the plain figure stays for play and for the distance. GPL-3.0-or-later.
You run it on your own install; no character data ships with the kit.
  hdkchar_hi.py --game INSTALL --model chr/jms/hhh_jms.mdl --out jms_hhh_jms_x.hka [--max-tris 1300] [--preview out.png]
Part kinds written: 4 = texture (bone = its number; u16 w, h, u8 format, u8 flags, u16 colours, pixels, palette),
5 = joined skin with texture (display list, bone -> matrix slot map, u32 texture number).
Header byte 7 = 2: the lists carry normals, not colours; the engine lights them (engine/kira/figlight.c)."""
import argparse, math, os, struct, sys
import numpy as np
from PIL import Image, ImageFilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdkchar_sh2 as M
from hdk import simplify as S
import hdkactor as A
from hkastrip import relist
from hdk import tex4x4set
U = M.UNITS_PER_M; C = M.C

def gather(model, min_src=40):
    mats = model['mats']; T = []
    for pi, pr in enumerate(model['prims']):
        ci = M.prim_container(model, pr)
        for tri in M.strips(model['idx'], pr):
            vs = []; uv = []; vb = []
            for q in tri:
                b = pr['bmap'][model['bi0'][q]] if model['bi0'][q] < len(pr['bmap']) else 0
                vs.append((np.append(model['pos'][q], 1.0) @ mats[b])[:3] / U); uv.append(model['uv'][q])
                vb.append(pr['full'][model['bdom'][q]] if model['bdom'][q] < len(pr['full']) else b)
            T.append((vs, uv, vb, ci))
    P = np.array([t[0] for t in T], float); UV = np.array([t[1] for t in T], float); B = np.array([t[2] for t in T]); K = np.array([t[3] for t in T])
    cnt = np.bincount(B.ravel(), minlength=model['bones']); into = list(range(model['bones']))
    for b in np.argsort(cnt):                                  # tiny bones follow their parent: fewer matrices
        if 0 < cnt[b] < min_src and model['parent'][b] >= 0:
            p = model['parent'][b]; into[b] = p; cnt[p] += cnt[b]; cnt[b] = 0
    def f(b):
        while into[b] != b: b = into[b]
        return b
    return P, UV, np.vectorize(f)(B), K

JOINT = {}
def joints(model, P, B):
    """which bones may share an edge, and how long: parent and child always, all others only as far as the full model does it"""
    n = model['bones']; par = model['parent']; R = np.zeros((n, n)); np.fill_diagonal(R, 9)
    used = set(B.reshape(-1).tolist())
    def up(b):                                                 # the next bone above that moves skin
        p = par[b]
        while p >= 0 and p not in used: p = par[p]
        return p
    for b in used:
        if up(b) >= 0: R[b, up(b)] = R[up(b), b] = 9
    for i in range(3):
        a, b = B[:, i], B[:, (i + 1) % 3]; l = np.linalg.norm(P[:, i] - P[:, (i + 1) % 3], axis=1) * 1.25; np.maximum.at(R, (a, b), l); np.maximum.at(R, (b, a), l)
    y = P[:, :, 1] * C[1, 1]; hb = [b for b in used if (B == b).any() and np.median(y[B == b]) > y.max() - .28] if not THING else []
    R[np.ix_(hb, hb)] = 9                                      # the face does not bend much: the reducer is free there (a rule for it cost Maria her nose)
    near = R >= 9                                              # sewing cracks: also a bone and its grandparent (collar and upper arm), if the crack is thin
    for b in used:
        p = up(b); g = up(p) if p >= 0 else -1
        if g >= 0: near[b, g] = near[g, b] = True
    JOINT.update(N=near, R=R, V=P.reshape(-1, 3), B=B.reshape(-1), memo={})
def bones_of(P):
    m = JOINT['memo']; o = []
    for v in P.reshape(-1, 3):
        k = tuple(np.round(v, 5))
        if k not in m:
            d = ((JOINT['V'] - v) ** 2).sum(1); i = np.argsort(d)[:6]; i = i[d[i] <= d[i[0]] + 1e-7]; bs = JOINT['B'][i].tolist(); m[k] = max(sorted(set(bs)), key=bs.count)
        o.append(m[k])
    return np.array(o).reshape(P.shape[:-1])
def J_(P): return dict(bone=bones_of(P), reach=JOINT['R']) if JOINT else {}

def shade(P):
    """soft light from above and the front per corner, from the smooth normals of the full model"""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); _, ix = np.unique(np.round(P.reshape(-1, 3) / .002).astype(int), axis=0, return_inverse=True); ix = ix.reshape(-1)
    N = np.zeros((ix.max() + 1, 3)); np.add.at(N, ix, np.repeat(n, 3, 0)); N /= np.linalg.norm(N, axis=1, keepdims=True) + 1e-12; return N[ix].reshape(-1, 3, 3)

def build(model, max_tris, head_share, sizes, gain, thing=False):
    P, UV, B, K = gather(model); bc = model['bones']; mats = model['mats']; inv = [np.linalg.inv(m) for m in mats]
    y = P[:, :, 1] * C[1, 1]; top = y.max(); person = top - y.min() > 1.2 and not thing; vis = M.visible(P, size=.004); k = M.keep_closed(P, vis)
    if person:                                                 # the inside of the mouth would show through the reduced lips: only what is seen stays in the face
        hd = y.mean(1) > top - .28; fine = np.zeros(len(P), bool); i = np.nonzero(hd)[0]; seen = np.full(len(P), 99); seen[i] = M.visible(P[i], size=.0025, views=60, count=True); fine[i] = seen[i] >= (3 if WRAPS else 1); k = np.where(hd, fine & vis, k)
    if person: seen = seen[k]
    P, UV, B, K = P[k], UV[k], B[k], K[k]; y = P[:, :, 1] * C[1, 1]
    if person:
        z = ~inner(P, y.mean(1) < top - .30); P, UV, B, K = P[z], UV[z], B[z], K[z]; y = y[z]; seen = seen[z]
    WRAP.clear(); JOINT.clear()
    if person or os.environ.get('CREATURE') == '1': joints(model, P, B)
    if person and WRAPS: UV, K = wrap_head(model, P, UV, K, y, top, seen >= 8)
    N = shade(P); VP = P.reshape(-1, 3); VB = B.reshape(-1); VN = N.reshape(-1, 3)
    out = []; head = y.mean(1) > top - .28 if person else np.zeros(len(P), bool)
    w = np.where(head, head_share, 1.0)
    hands = np.isin(B[:, 0], [b for b in range(bc) if False]); own = np.array([max(set(r), key=list(r).count) for r in B.tolist()])
    r = S.simplify(P, UV, np.full((len(P), 3, 3), 128.0), K, np.zeros(len(P), int), max_tris, border_weight=4.0, min_dot=0.15, uv_tol=.03, col_tol=1e9, weld_tol=.0015, tol0=.002, tol1=.03, weight=w, **J_(P))
    P2, UV2, K2 = r[0], r[1], r[3]; UV0, K0 = UV, K
    # still too many: the seams hold the reducer; looser texture seams
    for ut, t1 in ((.08, .05), (.2, .08)):
        if len(P2) <= max_tris * 1.08: break
        r = S.simplify(P2, UV2, np.full((len(P2), 3, 3), 128.0), K2, np.zeros(len(P2), int), max_tris, border_weight=2.0, min_dot=0.05, uv_tol=ut, col_tol=1e9, weld_tol=.002, tol0=.004, tol1=t1, weight=np.where(P2[:, :, 1].mean(1) * C[1, 1] > top - .28, head_share, 1.0), **J_(P2)); P2, UV2, K2 = r[0], r[1], r[3]
    if thing:                                                  # objects sewn from many small texture pieces: joined with a wider net, sized to the object
        big = float(np.linalg.norm(P2.reshape(-1, 3).max(0) - P2.reshape(-1, 3).min(0)))
        for ut, wt, md in ((.3, .004, -.1),):      # (wider ones tear a round object like the teddy bear)
            if len(P2) <= max_tris * 1.15: break
            r = S.simplify(P2, UV2, np.full((len(P2), 3, 3), 128.0), K2, np.zeros(len(P2), int), max_tris, border_weight=.5, min_dot=md, uv_tol=ut, col_tol=1e9, weld_tol=wt * big, tol0=.004 * big, tol1=.03 * big, **J_(P2)); P2, UV2, K2 = r[0], r[1], r[3]; print('  joined wider (%.1f): %d triangles' % (ut, len(P2)))
    if WRAP: h_ = K2 == HEADPAGE; UV2[h_] = wrap_uv(P2[h_])
    if person: P2, UV2, K2 = lining(model, P2, UV2, K2, UV0, K0, P); raw = P2; P2, UV2, K2 = seal(P2, UV2, K2, P2[:, :, 1].mean(1) * C[1, 1] < top - .24); c_ = cracks(P, (raw, P2)); print('  %d -> %d triangles, crack points %d -> %d' % (len(raw), len(P2), *c_))
    # the clothes: the page that covers most of the body goes into the block format, 256 x 256 in 24 KB and up to 512 colours
    area = np.linalg.norm(np.cross(P2[:, 1] - P2[:, 0], P2[:, 2] - P2[:, 0]), axis=1); low = P2[:, :, 1].mean(1) * C[1, 1] < top - (0 if thing else .28)
    body = max((c for c in set(K2.tolist()) if c >= 0), key=lambda c: area[(K2 == c) & low].sum()) if BODY and not thing else None
    face = None if thing else max((c for c in set(K2.tolist()) if c >= 0 and c != body), key=lambda c: ((K2 == c) & ~low).sum(), default=None)      # most triangles of the head: 256 colours
    # textures: each container cut to the part the figure uses, then sized for the DS
    tex = {}
    for ci in sorted(set(K2.tolist())):
        if ci < 0: continue
        im = page(model, ci); m = K2 == ci; q = UV2[m]
        if im is None: continue
        if q.min() > -.02 and q.max() < 1.02:
            lo = np.clip(q.reshape(-1, 2).min(0) - .004, 0, 1); hi = np.clip(q.reshape(-1, 2).max(0) + .004, 0, 1)
        else: lo, hi = np.zeros(2), np.ones(2)
        h, wd = im.shape[:2]; x0, y0, x1, y1 = int(lo[0] * wd), int(lo[1] * h), max(int(lo[0] * wd) + 8, int(math.ceil(hi[0] * wd))), max(int(lo[1] * h) + 8, int(math.ceil(hi[1] * h)))
        lowpart = m & low; onbody = cover(UV2[lowpart] * [wd, h], wd, h) if ci != body and ci != face and lowpart.any() and im.shape[2] > 3 and not thing else None      # clothes on a second page (a skirt beside the hair)
        if (ci == body or onbody is not None) and im.shape[2] > 3 and (im[..., 3] < 100).any():      # black dots of a print are stored as 'clear' texels (block format): only real holes stay
            h0 = Image.fromarray((im[..., 3] < 100).astype('u1') * 255); big = np.asarray(h0.filter(ImageFilter.MinFilter(9)).filter(ImageFilter.MaxFilter(11))) > 0; im = im.copy(); f = (im[..., 3] < 100) & ~big & (True if onbody is None else onbody); im[f] = 0; im[f, 3] = 255
        if ci == body and person and im.shape[2] > 3 and not SOLID:      # nobody has holes in the clothes: what is still clear takes the colours round it, and every block keeps four colours
            clear = im[..., 3] < 100
            if clear.any() and not clear.all(): im = bleed(im, ~clear, 60)
            im = im.copy(); im[..., 3] = 255
        q0 = UV0[K0 == ci]                                     # texture area no triangle of the full model uses (black in the game's pages) takes the colours next to it: reduced triangles touch it
        if q0.min() > -.02 and q0.max() < 1.02: im = bleed(im, cover(q0 * [wd, h], wd, h))
        W, H, bpp = sizes(ci, model, im.shape, P2[m], top) if ci != body else (256, 256, 2)
        few = not thing and bpp == 4 and ci != face and area[(K2 == ci) & low].sum() > .06 * area.sum()        # a second page of skin or clothes: 64 colours
        if ci == face or few: bpp = 8
        if WRAP and ci != HEADPAGE and ci != body and not few: W, H = 64, 64       # what is left of the skin page: hands and throat
        crop = Image.fromarray(im[y0:y1, x0:x1].astype('u1')); cut = im.shape[2] > 3 and not SOLID and (im[y0:y1, x0:x1, 3] < 100).mean() > .01
        rgb = np.asarray(crop.convert('RGB').resize((W, H), Image.LANCZOS)).astype(float); al = np.asarray(crop.split()[3].resize((W, H), Image.BOX)) if cut else np.full((H, W), 255)
        if ci == body and SOFT:                                # a print finer than the DS screen sparkles (no mip-maps): bright specks are pulled toward their neighbours
            f = np.asarray(Image.fromarray(np.clip(rgb, 0, 255).astype('u1')).filter(ImageFilter.GaussianBlur(SOFT))).astype(float); d = np.abs(rgb - f).max(2, keepdims=True); rgb = np.where(d > 18, f, rgb)
        rgb = np.clip(rgb * gain, 0, 255).astype('u1')
        if ci == body or bpp == 2:
            UV2[m] = (q * [wd, h] - [x0, y0]) / [x1 - x0, y1 - y0] * [W, H]; use = cover(UV2[m], W, H); e = tex4x4set.encode(np.dstack([rgb, np.where(al < 110, 0, 255)]).astype('u1'), W, H, cut, colours=BODY, weight=use)
            print('  %s: page %d, %dx%d, mode %d, %.1f dB, %.0f%% of it used' % ('clothes' if ci == body else 'head', ci, W, H, e['mode'], e['psnr'], 100 * use.mean())); tex[ci] = dict(w=W, h=H, bpp=2, cut=bool(cut), raw=e['texel'] + e['index'], pal15=e['pal'], pic=e['rgb'], hole=e['cut']); continue
        n = (64 if few else 256 if bpp == 8 else 16) - (1 if cut else 0)
        flat = Image.fromarray(rgb)
        if cut:                                               # colours are chosen from the solid part only
            solid = rgb[al >= 110]; side = max(1, int(math.sqrt(len(solid)))); q_ = Image.fromarray(solid[:side * side].reshape(side, side, 3)).quantize(n, method=Image.Quantize.MEDIANCUT, kmeans=2)
        else: q_ = flat.quantize(n, method=Image.Quantize.MEDIANCUT, kmeans=2)
        ix = np.asarray(flat.quantize(palette=q_, dither=Image.Dither.FLOYDSTEINBERG if bpp == 4 else Image.Dither.NONE)).astype(int); pal = np.array((q_.getpalette() + [0] * 768)[:n * 3]).reshape(n, 3)
        if cut: ix = np.where(al < 110, 0, ix + 1); pal = np.vstack([[0, 0, 0], pal])
        UV2[m] = (q * [wd, h] - [x0, y0]) / [x1 - x0, y1 - y0] * [W, H]
        tex[ci] = dict(w=W, h=H, bpp=bpp, cut=bool(cut), ix=ix, pal=pal)
    return P2, UV2, K2, tex, (VP, VB, VN), top, inv

def write(model, P, UV, K, tex, src, inv, path, mid=None):
    """mid: a lighter mesh (P, UV, K) with the same textures; its lists are parts of kind 7, for the second person of a full scene"""
    VP, VB, VN = src; bc = model['bones']; mats = model['mats']; memo = {}
    def at(v):
        k = tuple(np.round(v, 5))
        if k not in memo:
            d = ((VP - v) ** 2).sum(1); i = np.argsort(d)[:6]; i = i[d[i] <= d[i[0]] + 1e-7]; bs = VB[i].tolist(); n = VN[i].mean(0)
            memo[k] = (max(sorted(set(bs)), key=bs.count), n)
        return memo[k]
    bones = []
    for i in range(bc):
        p = model['parent'][i]; loc = mats[i] @ (inv[p] if p >= 0 else np.eye(4)); bones.append(dict(parent=p, pos=[float(x) for x in (C @ loc[3, :3]) / U]))
    order = []; kids = [[c for c in range(bc) if bones[c]['parent'] == b] for b in range(bc)]
    def walk(b): order.append(b); [walk(c) for c in kids[b]]
    for b in range(bc):
        if bones[b]['parent'] < 0: walk(b)
    dfs = {b: i for i, b in enumerate(order)}; tn = {c: i for i, c in enumerate(sorted(tex))}
    def lists_of(P, UV, K):
        lists = []
        for ci in sorted(set(K.tolist())):
            T = []
            for tr, uv in zip(P[K == ci], UV[K == ci]):
                vs = []
                for v, t in zip(tr, uv):
                    b, n = at(v); l = (np.append(v * U, 1.0) @ inv[b])[:3] @ C.T / U; e = C @ (n @ inv[b][:3, :3]); e = e / (np.linalg.norm(e) + 1e-12); q = [max(-511, min(511, int(round(c * 511)))) & 1023 for c in e]      # the corner's direction in its bone's space: the DS lights it
                    x, y, z = (A.v16(q) & 0xFFFF for q in l)
                    vs.append((b, ((int(round(t[0] * 16)) & 0xFFFF) | (int(round(t[1] * 16)) & 0xFFFF) << 16) if ci in tn else None, q[0] | q[1] << 10 | q[2] << 20, x | y << 16, z))
                T.append(vs)
            cur = []; used = set(); groups = []
            for vs in sorted(T, key=lambda t: (max(dfs[v[0]] for v in t), min(dfs[v[0]] for v in t))):
                bs = {v[0] for v in vs}
                if len(used | bs) > A.SLOTS: groups.append((cur, used)); cur = []; used = set()
                cur.append(vs); used |= bs
            if cur: groups.append((cur, used))
            for tris, used in groups:
                slot = {b: 30 - i for i, b in enumerate(sorted(used, key=dfs.get))}
                words, nt, nv = relist([tuple((t, c, xy, z, slot[b]) for b, t, c, xy, z in vs) for vs in tris], True); m = bytes(slot.get(b, 255) for b in range(bc))
                lists.append((struct.pack('<%dI' % len(words), *words) + m + bytes(-bc % 4) + struct.pack('<I', tn.get(ci, 255)), len(words), nt, nv))
        return lists
    lists = [(5,) + l for l in lists_of(P, UV, K)] + ([(7,) + l for l in lists_of(*mid)] if mid else [])
    npart = len(lists) + len(tex); head = struct.pack('<4sBBBB', b'HKA1', bc, npart, 1 if THING else 0, 2) + b''.join(struct.pack('<bBhhh', b['parent'], 0, *(A.v16(c) for c in b['pos'])) for b in bones)
    off = len(head) + 8 * npart; pt = b''; bl = []
    for kind, blob, n, _, _ in lists: pt += struct.pack('<BBHI', 0, kind, n, off); bl.append(blob); off += len(blob)
    for ci, i in tn.items():
        t = tex[ci]
        if t['bpp'] == 2:                                      # format 5: texel words, palette numbers, palettes
            blob = struct.pack('<HHBBH', t['w'], t['h'], 5, int(t['cut']), len(t['pal15']) // 2) + t['raw'] + t['pal15']; pt += struct.pack('<BBHI', i, 4, 0, off); bl.append(blob); off += len(blob); continue
        px = t['ix'].astype('u1'); data = (px[:, 0::2] | px[:, 1::2] << 4).tobytes() if t['bpp'] == 4 else px.tobytes(); pal = t['pal'].astype(int) >> 3
        blob = struct.pack('<HHBBH', t['w'], t['h'], 3 if t['bpp'] == 4 else 4, int(t['cut']), len(pal)) + data + struct.pack('<%dH' % len(pal), *(int(r | g << 5 | b << 10) for r, g, b in pal)); blob += bytes(-len(blob) % 4)
        pt += struct.pack('<BBHI', i, 4, 0, off); bl.append(blob); off += len(blob)
    open(path, 'wb').write(head + pt + b''.join(bl)); return sum(l[3] for l in lists if l[0] == 5), sum(l[4] for l in lists if l[0] == 5), len(lists), off

def preview(P, UV, K, tex, src, top, path, views=((0, .34), (.7, .34), (0, 1.9), (.7, 1.9), (3.14, 1.9)), S_=420):
    T = P @ C.T; NN = shade(P) @ C.T; ims = []
    for ang, h in views:
        im = np.full((S_, S_, 3), 0.0) + [255, 0, 255]; zb = np.full((S_, S_), -9e9); c, s = math.cos(ang), math.sin(ang); hd = T[T[..., 1].mean(1) > top - .27].reshape(-1, 3).mean(0); X = T - [hd[0], 0, hd[2]]
        x = X[..., 0] * c + X[..., 2] * s; z = X[..., 0] * s - X[..., 2] * c; px = S_ / 2 - x / h * S_ * -1; py = (top + .02 - X[..., 1]) / h * S_
        for i in range(len(T)):
            a, b = px[i], py[i]; x0, x1, y0, y1 = max(0, int(a.min())), min(S_ - 1, int(a.max()) + 1), max(0, int(b.min())), min(S_ - 1, int(b.max()) + 1)
            if x1 < x0 or y1 < y0: continue
            d = (b[1] - b[2]) * (a[0] - a[2]) + (a[2] - a[1]) * (b[0] - b[2])
            if abs(d) < 1e-9: continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1)); u = ((b[1] - b[2]) * (gx - a[2]) + (a[2] - a[1]) * (gy - b[2])) / d; v = ((b[2] - b[0]) * (gx - a[2]) + (a[0] - a[2]) * (gy - b[2])) / d; w = 1 - u - v
            zz = u * z[i, 0] + v * z[i, 1] + w * z[i, 2]; m = (u >= 0) & (v >= 0) & (w >= 0) & (zz > zb[y0:y1 + 1, x0:x1 + 1]); t = tex.get(int(K[i])); e = NN[i].mean(0); sh = .70 + .22 * max(0, e[1]) + .12 * max(0, -e[2])
            if t is None: col = np.full(m.shape + (3,), 120.)
            else:
                q = u[..., None] * UV[i, 0] + v[..., None] * UV[i, 1] + w[..., None] * UV[i, 2]; ty, tx = q[..., 1].astype(int) % t['h'], q[..., 0].astype(int) % t['w']; col = (t['pic'][ty, tx] if t['bpp'] == 2 else t['pal'][t['ix'][ty, tx]]).astype(float); m &= ~(t['cut'] & (t['hole'][ty, tx] if t['bpp'] == 2 else t['ix'][ty, tx] == 0))
            im[y0:y1 + 1, x0:x1 + 1][m] = (col * sh)[m]; zb[y0:y1 + 1, x0:x1 + 1][m] = zz[m]
        ims.append(im)
    Image.fromarray(np.clip(np.concatenate(ims, 1), 0, 255).astype('u1')).save(path)

def inner(P, where):
    """mask: lining of clothes = seen from few sides, with an outer surface (seen from many) within 2.5 cm nearly everywhere"""
    n = M.visible(P, size=.004, count=True); A = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2; o = np.nonzero(n >= 11)[0]; rng = np.random.default_rng(3); r = np.zeros(len(P), bool)
    k = np.clip((A[o] / 9e-6).astype(int) + 3, 3, 300); ti = np.repeat(o, k); b = -np.log(rng.random((len(ti), 3)) + 1e-9); b /= b.sum(1, keepdims=True); X = (b[:, :, None] * P[ti]).sum(1)
    cell = {}; g = np.floor(X / .025).astype(int)
    for i, c in enumerate(map(tuple, g.tolist())): cell.setdefault(c, []).append(i)
    N = [(a, b, c) for a in (-1, 0, 1) for b in (-1, 0, 1) for c in (-1, 0, 1)]; W = np.array([[1, 1, 1], [4, 1, 1], [1, 4, 1], [1, 1, 4], [2, 2, .5], [.5, 2, 2], [2, .5, 2]]); W = W / W.sum(1, keepdims=True)
    nx = n[ti]
    for t in np.nonzero(where & (n < 16))[0]:
        hit = 0
        for q in W @ P[t]:
            c = np.floor(q / .025).astype(int); i = [j for d in N for j in cell.get((c[0] + d[0], c[1] + d[1], c[2] + d[2]), ())]
            i = [j for j in i if nx[j] >= 1.4 * n[t]]; hit += bool(i) and ((X[i] - q) ** 2).sum(1).min() < .025 ** 2
        r[t] = hit >= 6
    print('  lining left out: %d of %d triangles' % (r.sum(), len(P))); return r

HEADPAGE = 900; WRAP = {}; WRAPS = os.environ.get('WRAP', '1') == '1'
def page(model, c): return WRAP['im'] if c == HEADPAGE else M.container_full(model['conts'][c])

def wrap_uv(P):
    """texture place of points of the head: side round its upright axis and height. The front half of the turn gets two thirds of the width; the picture runs past
    the seam at the back on both sides, so no triangle is cut there"""
    d = P - WRAP['mid']; a = np.arctan2(d[..., 0], d[..., 2] * WRAP['front']); h = d[..., 1] * C[1, 1]; hc = np.clip(h, -HTUBE, HTUBE); e = np.arctan2(h - hc, np.hypot(d[..., 0], d[..., 2]))
    r = np.abs(a).max(-1, keepdims=True) > 1.7; s = np.sign(a.sum(-1, keepdims=True)); s = np.where(s == 0, 1, s); a = np.where(r & (a * s < -.9), a + 2 * np.pi * s, a)
    return np.stack([.5 + wrap_f(a) * .5, np.clip(.5 - (hc + e * HR) / HLEN, .002, .998)], -1)
HTUBE = .072; HR = .085; HLEN = 2 * HTUBE + math.pi * HR      # looked at level from chin to forehead, round over the crown and under the chin
AMAX = 4.4                                                     # radians each side
def wrap_f(a): b = np.abs(a); return np.clip(np.sign(a) * np.where(b < 1.2, b * .52, 1.2 * .52 + (b - 1.2) * (1 - 1.2 * .52) / (AMAX - 1.2)), -.998, .998)
def wrap_i(f): b = np.abs(f); return np.sign(f) * np.where(b < 1.2 * .52, b / .52, 1.2 + (b - 1.2 * .52) * (AMAX - 1.2) / (1 - 1.2 * .52))

def wrap_head(model, P, UV, K, y, top, plain, size=(256, 256)):
    """one seamless picture round the head, taken from the full model by looking at it from every side toward its middle. The game's face page is cut in
    mirrored strips; a reduced triangle that crosses a seam showed the wrong strip (dark triangle over the mouth)"""
    ym = y.mean(1); area = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1); lo = ym < top - .28
    body = max((c for c in set(K.tolist()) if c >= 0), key=lambda c: area[(K == c) & lo].sum()); z_ = .235 * min(1., max(.8, (top - y.min()) / 1.72)); m = (ym > top - z_) & (K >= 0) & (K != body)      # down to the throat; a child's head is smaller
    for c in set(K[m].tolist()):                               # a collar on its own page is no part of the head
        if y[K == c].max() < top - .2: m &= K != c
    if m.sum() < 40: return UV, K
    Q = P[m]; q = Q[ym[m] > top - .24].reshape(-1, 3); mid = (q.min(0) + q.max(0)) / 2; mid[1] = (top - .142) * C[1, 1]; WRAP.update(mid=mid, front=1.)
    # which way the face looks: the side of the most detailed skin
    c = Q.mean(1); WRAP['front'] = 1. if (c[:, 2] > mid[2]).sum() >= (c[:, 2] < mid[2]).sum() else -1.
    W, H = size; u, v = np.meshgrid((np.arange(W) + .5) / W, (np.arange(H) + .5) / H); a = wrap_i((u - .5) * 2).ravel(); hh = ((.5 - v) * HLEN).ravel(); hc = np.clip(hh, -HTUBE, HTUBE); e = (hh - hc) / HR; O = np.stack([0 * hc, hc * C[1, 1], 0 * hc], 1)
    D = np.stack([np.sin(a) * np.cos(e), np.sin(e) * C[1, 1], np.cos(a) * np.cos(e) * WRAP['front']], 1); im = np.zeros((W * H, 4)); K_ = K[m]; U_ = UV[m]; full_ = Q; b_ = plain[m]; Q, K_, U_ = Q[b_], K_[b_], U_[b_]      # teeth and the inside of the mouth stay out of the picture
    pg = {k: page(model, k) for k in set(K_.tolist())}; E1 = Q[:, 1] - Q[:, 0]; E2 = Q[:, 2] - Q[:, 0]
    for i in range(0, len(D), 1024):
        d = D[i:i + 1024]; pv = np.cross(d[:, None], E2[None]); det = (pv * E1).sum(-1); det = np.where(abs(det) < 1e-12, 1e-12, det)
        S0 = (mid + O[i:i + 1024])[:, None] - Q[None, :, 0]; b1 = (pv * S0).sum(-1) / det; qv = np.cross(S0, E1[None]); b2 = (qv * d[:, None]).sum(-1) / det; t = (qv * E2).sum(-1) / det; ok = (b1 >= -1e-4) & (b2 >= -1e-4) & (b1 + b2 <= 1.0001) & (t > .01); t = np.where(ok, t, -1)
        left = np.ones(len(d), bool)
        for _ in range(4):                                     # outermost first; clear texels of hair let the next one through
            j = t.argmax(1); w = np.arange(len(d)); hit = left & (t[w, j] > 0)
            if not hit.any(): break
            g = np.nonzero(hit)[0]; jj = j[g]; uv = U_[jj, 0] + b1[g, jj][:, None] * (U_[jj, 1] - U_[jj, 0]) + b2[g, jj][:, None] * (U_[jj, 2] - U_[jj, 0])
            for k in set(K_[jj].tolist()):
                x = K_[jj] == k; I = pg[k]; h, wd = I.shape[:2]; px = I[np.floor(uv[x, 1] * h).astype(int) % h, np.floor(uv[x, 0] * wd).astype(int) % wd]; al = px[:, 3] if I.shape[2] > 3 else np.full(len(px), 255)
                s = al >= 100; z = g[x][s]; im[i + z, :3] = px[s][:, :3]; im[i + z, 3] = 255; left[z] = False
            t[g, jj] = -1
    im = im.reshape(H, W, 4).astype('u1'); full = im[..., 3] > 0; print('  head: %d triangles share one %dx%d picture, %.0f%% of it filled' % (m.sum(), W, H, 100 * full.mean()))
    im = bleed(im, full, 90).copy(); im[..., 3] = 255; WRAP['im'] = im; UV = UV.copy(); K = K.copy(); UV[m] = wrap_uv(full_); K[m] = HEADPAGE; return UV, K

def lining(model, P2, UV2, K2, UV0, K0, P0):
    """inner surfaces (mouth, collar, trouser legs) can poke through the reduced skin as black patches: a triangle that is nearly black where the full
    model shows something light there takes the texture of that place"""
    R = np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1], [4, 1, 1], [1, 4, 1], [1, 1, 4], [2, 2, 2]], float) + .15; R /= R.sum(1, keepdims=True); pages = {}
    def look(uv, k):
        out = np.full(uv.shape[:-1] + (3,), 128.)
        for c in set(k.tolist()):
            if c < 0: continue
            if c not in pages: pages[c] = page(model, c)
            im = pages[c]
            if im is None: continue
            m = k == c; q = uv[m]; h, w = im.shape[:2]; out[m] = im[np.floor(q[..., 1] * h).astype(int) % h, np.floor(q[..., 0] * w).astype(int) % w, :3]
        return out
    dk = look(R @ UV2, K2).max(2).mean(1); dark = (dk < 48) & (K2 != HEADPAGE); vis = M.visible(P0, size=.004, count=True) >= 5; i0 = np.nonzero(vis & (K0 >= 0))[0]
    A = np.linalg.norm(np.cross(P0[i0, 1] - P0[i0, 0], P0[i0, 2] - P0[i0, 0]), axis=1) / 2; n = np.clip((A / 4e-6).astype(int) + 3, 3, 400); ti = np.repeat(i0, n); rng = np.random.default_rng(2)
    b = rng.random((len(ti), 3)); b = -np.log(b + 1e-9); b /= b.sum(1, keepdims=True); X = (b[:, :, None] * P0[ti]).sum(1); lum = look((b[:, :, None] * UV0[ti]).sum(1)[:, None], K0[ti])[:, 0].max(1)
    seen2 = M.visible(P2, size=.004); fixed = 0; UV2 = UV2.copy(); K2 = K2.copy()
    for t in np.nonzero(dark & seen2)[0]:
        S = R @ P2[t]; d = ((X[None] - S[:, None]) ** 2).sum(-1); j = d.argmin(1)
        light = max(dk[t] + 22, 52)
        if np.median(lum[j]) < light or np.sqrt(np.median(d.min(1))) > .035: continue
        s = np.bincount(ti[j[lum[j] >= light]]).argmax(); p, e1, e2 = P0[s, 0], P0[s, 1] - P0[s, 0], P0[s, 2] - P0[s, 0]; g = np.linalg.pinv(np.stack([e1, e2], 1)); w = (P2[t] - p) @ g.T
        u = UV0[s, 0] + w[:, :1] * (UV0[s, 1] - UV0[s, 0]) + w[:, 1:] * (UV0[s, 2] - UV0[s, 0]); lo, hi = UV0[s].min(0) - .01, UV0[s].max(0) + .01; UV2[t] = np.clip(u, lo, hi); K2[t] = K0[s]; fixed += 1
    if fixed: print('  lining: %d black triangles take the texture around them' % fixed)
    return P2, UV2, K2

def seal(P, UV, K, low, reach=(.006, .014)):
    """cracks of the reduced body (collar, wrists, shoulders): an open corner that lies close to another open edge is put on that edge, and the
    triangle of the edge is split there, so both sides share the corner. The head is left alone."""
    P = [p.copy() for p in P]; UV = [u.copy() for u in UV]; K = list(K); low = list(low); done = 0
    def borders():
        Q = np.round(np.array(P).reshape(-1, 3) / .0008).astype(int); _, ix = np.unique(Q, axis=0, return_inverse=True); ix = ix.reshape(-1, 3); E = {}
        for t, (a, b, c) in enumerate(ix.tolist()):
            if a == b or b == c or a == c: continue
            for i, e in enumerate(((a, b), (b, c), (c, a))): E.setdefault(tuple(sorted(e)), []).append((t, i))
        return ix, {e: v[0] for e, v in E.items() if len(v) == 1}
    n0 = len(borders()[1])
    for r in reach:
        for _ in range(6):
            ix, E = borders(); at = {}; used = set(); moved = 0
            for t in range(len(P)):
                for c in range(3): at.setdefault(int(ix[t, c]), []).append((t, c))
            es = [(e, t, i) for e, (t, i) in E.items() if low[t]]
            if not es: break
            A_ = np.array([P[t][i] for e, t, i in es]); B_ = np.array([P[t][(i + 1) % 3] for e, t, i in es]); D = B_ - A_; L2 = (D ** 2).sum(1) + 1e-12; ends = np.array([e for e, t, i in es])
            for v in sorted({q for e, t, i in es for q in e}):
                x = P[at[v][0][0]][at[v][0][1]]; w = np.clip(((x - A_) * D).sum(1) / L2, 0, 1); X = A_ + w[:, None] * D; d = np.linalg.norm(X - x, axis=1); d[(ends == v).any(1)] = 9
                j = int(d.argmin())
                if d[j] > r: continue
                e, t, i = es[j]
                if t in used or any(q in used for q, _c in at[v]): continue
                if JOINT:                                      # two legs side by side are no crack
                    bx, ba, bb = bones_of(np.array([x, A_[j], B_[j]])); R = JOINT['R']; N_ = JOINT['N']
                    if max(R[bx, ba], R[bx, bb]) < 9 and not ((N_[bx, ba] or N_[bx, bb]) and d[j] < .005): continue
                ln = math.sqrt(L2[j]); f = w[j]; f = 0. if f * ln < .004 else 1. if (1 - f) * ln < .004 else f; to = A_[j] + f * D[j]
                touch = {q for q, _c in at[v]}
                if any(np.linalg.norm(np.cross(*(lambda a: (a[1] - a[0], a[2] - a[0]))(np.array([to if c == cc else P[q][c] for c in range(3)])))) < 1e-8 for q, cc in at[v]): continue      # would fold a triangle flat
                for q, c in at[v]: P[q][c] = to.copy()
                used |= touch; used.add(t); moved += 1
                if 0 < f < 1:                                  # split: (a, b, c) -> (a, m, c) + (m, b, c)
                    k = (i + 1) % 3; m = UV[t][i] + f * (UV[t][k] - UV[t][i]); p2 = P[t].copy(); u2 = UV[t].copy(); p2[i] = to; u2[i] = m; P[t][k] = to.copy(); UV[t][k] = m; P.append(p2); UV.append(u2); K.append(K[t]); low.append(low[t])
            done += moved
            if not moved: break
    print('  cracks: %d corners closed, open edges %d -> %d' % (done, n0, len(borders()[1]))); return np.array(P), np.array(UV), np.array(K)

def cracks(P0, figs):
    """how many picture points of 42 views show a narrow crack inside the outline, for each figure in figs (drawn as the engine does, back faces
    left out). Putting source triangles back, as for rooms, was tried and made it worse: they stick out of the slimmer outline."""
    from hdk import render
    def grow(a, k, f):
        for ax in (0, 1):
            b = np.pad(a, [(k, k) if x == ax else (0, 0) for x in (0, 1)], mode='edge'); a = f.reduce([np.take(b, range(i, i + a.shape[ax]), ax) for i in range(2 * k + 1)])
        return a
    W, H = 288, 640; c = P0.reshape(-1, 3); mid = (c.min(0) + c.max(0)) / 2; tall = c[:, 1].max() - c[:, 1].min(); R = 3.0; fov = 2 * math.atan(tall * .53 / R); views = []
    for up in (-.25, .1, .45):
        for i in range(14): a = 2 * math.pi * (i + up) / 14; views.append([mid[0] + R * math.cos(a), mid[1] - R * up, mid[2] + R * math.sin(a), *mid, fov, W / H, .1, 9.])
    def nrm(P): return np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    def back(P, n, v): return ((P[:, 0] - v[:3]) * n).sum(1) >= 0
    def holes(P):
        n = nrm(P); sg = 1 if sign > 0 else -1; per = np.zeros(len(P0)); tot = 0
        for v, (i0, d0, in0) in zip(views, full):
            i1, _, z1 = render.raster(P, v, W, H, skip=back(P, n * sg, v)); d1 = np.where(i1 >= 0, 1 / np.maximum(z1, 1e-6), 9.)
            closed = grow(grow(d1, 3, np.minimum), 3, np.maximum); crack = (d1 > closed + .03) & (d1 > d0 + .03) & in0
            h = crack & (grow((i1 >= 0).astype('u1'), 4, np.add) >= 58); tot += h.sum(); per += np.bincount(i0[h], minlength=len(P0))
        return per, tot
    n0 = nrm(P0); sign = 1; full = []; good = [0, 0]
    for v in views[14:20]:                                     # which way round the faces are: the nearest surface looks at the camera
        i0, _, z0 = render.raster(P0, v, W, H); b = back(P0, n0, v)[i0[i0 >= 0]]; good[0] += (~b).sum(); good[1] += b.sum()
    sign = 1 if good[0] >= good[1] else -1
    for v in views:
        i0, _, z0 = render.raster(P0, v, W, H, skip=back(P0, n0 * sign, v)); full.append((i0, np.where(i0 >= 0, 1 / np.maximum(z0, 1e-6), 9.), i0 >= 0))
    return [int(holes(P)[1]) for P in figs]

def backs(P, src, model, inv, count, poses=8, bend=20):
    """the `count` triangles whose BACK is seen most: the reduced skin has gaps (knees, crotch, sleeves, hem, shoes), the engine leaves back sides out, and
    the background shines through. 200 of 1380 triangles stand behind 82 % of those points; they get a second side. Two sides for all would double the
    polygons; seam repair and an inner body were tried and were worse. Rest pose and bent poses. -> index of the triangles, share of the holes closed"""
    from hdk import render
    VP, VB, _n = src; mats = model['mats']; bc = model['bones']; par = model['parent']; near = {}
    def bone(v):
        k = tuple(np.round(v, 5))
        if k not in near: d = ((VP - v) ** 2).sum(1); i = np.argsort(d)[:6]; i = i[d[i] <= d[i[0]] + 1e-7]; bs = VB[i].tolist(); near[k] = max(sorted(set(bs)), key=bs.count)
        return near[k]
    b = np.array([[bone(v) for v in t] for t in P]); loc = np.einsum('tcj,tcjk->tck', np.concatenate([P * U, np.ones(P.shape[:2] + (1,))], 2), np.array(inv)[b])
    rng = np.random.default_rng(7); hit = np.zeros((2, len(P))); W, H = 288, 640; order = []
    while len(order) < bc: order += [i for i in range(bc) if i not in order and (par[i] < 0 or par[i] in order)]
    for q in range(poses + 1):
        G = [None] * bc
        for i in order:
            L = mats[i] @ (inv[par[i]] if par[i] >= 0 else np.eye(4)); r = np.eye(4)
            if q and par[i] >= 0:
                a = rng.normal(size=3); a /= np.linalg.norm(a) + 1e-9; w = math.radians(rng.uniform(3, bend)); c_, s_ = math.cos(w), math.sin(w); X = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]]); r[:3, :3] = np.eye(3) * c_ + s_ * X + (1 - c_) * np.outer(a, a)
            G[i] = r @ L @ (G[par[i]] if par[i] >= 0 else np.eye(4))
        X = np.einsum('tcj,tcjk->tck', loc, np.array(G)[b])[..., :3] / U; n = np.cross(X[:, 1] - X[:, 0], X[:, 2] - X[:, 0]); c = X.reshape(-1, 3); mid = (c.min(0) + c.max(0)) / 2; fov = 2 * math.atan(np.linalg.norm(c - mid, axis=1).max() * 1.06 / 3.0)
        for up in (-.2, .1, .4):
            for i in range(10):
                a = 2 * math.pi * (i + up) / 10; v = [mid[0] + 3 * math.cos(a), mid[1] - 3 * up, mid[2] + 3 * math.sin(a), *mid, fov, W / H, .1, 9.]; bk = ((X[:, 0] - v[:3]) * n).sum(1) >= 0
                ids, _, _z = render.raster(X, v, W, H); g = ids[ids >= 0]
                for w in (0, 1): hit[w] += np.bincount(g[bk[g] == bool(w)], minlength=len(P))
    h = hit[1] if hit[1].sum() < hit[0].sum() else hit[0]                    # which way round the faces are
    o = np.argsort(-h)[:count]; o = o[h[o] > 0]; return o, h[o].sum() / max(h.sum(), 1), h.sum() / hit.sum()

def bleed(im, used, rounds=40):
    im = im.astype(float); have = used.copy()
    for _ in range(rounds):
        if have.all(): break
        s = np.zeros_like(im); n = np.zeros(have.shape); v = im * have[..., None]
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            y0, y1, x0, x1 = max(dy, 0), have.shape[0] + min(dy, 0), max(dx, 0), have.shape[1] + min(dx, 0); Y0, X0 = max(-dy, 0), max(-dx, 0)
            s[y0:y1, x0:x1] += v[Y0:Y0 + y1 - y0, X0:X0 + x1 - x0]; n[y0:y1, x0:x1] += have[Y0:Y0 + y1 - y0, X0:X0 + x1 - x0]
        new = ~have & (n > 0); im[new] = s[new] / n[new][:, None]; have |= new
    return np.clip(im, 0, 255).astype('u1')

def cover(UV, W, H):
    """texels some triangle uses (one texel of margin)"""
    from PIL import ImageDraw
    im = Image.new('L', (W, H)); d = ImageDraw.Draw(im)
    for t in UV:
        p = [tuple(map(float, c)) for c in t]; d.polygon(p, fill=1); d.line(p + p[:1], fill=1, width=3)
    return np.asarray(im) > 0
SOFT = float(os.environ.get('SOFT', '0'))
SOLID = bool(os.environ.get('SOLID'))        # the alpha of these pictures is shine, not holes (most creatures)
BACKS = os.environ.get("BACKS", "1") != "0"      # a second side for the triangles seen through the gaps of the skin
SECOND = float(os.environ.get('SECOND', '.24'))      # share of the triangles that may get a second side
THING = False         # header byte 6 = 1: a scene object, its small textures stay loaded with it (engine/source/actor.c)
BODY = 512            # colours of the clothes page (0: the old 16-colour page)
def sizes(ci, model, shape, P, top):
    if ci == HEADPAGE: return 128, 128, 8      # the engine keeps one block-format page a figure, for the clothes
    y = (P[:, :, 1] * C[1, 1]).mean(1); face = (y > top - .28).mean() > .8
    if face and shape[0] * shape[1] > 65536: return 128, 128, 8     # face page
    if face: return 128, 64, 4                                      # hair page
    return 128, 128, 4
def small(ci, model, shape, P, top):
    if ci == HEADPAGE: return 128, 64, 8
    w, h, b = sizes(ci, model, shape, P, top); return (64, 64, 4) if b == 4 and h == 128 else (64, 32, 4) if b == 4 else (64, 64, 8)
def thing_size(ci, model, shape, P, top):
    v = P.reshape(-1, 3); e = np.linalg.norm(v.max(0) - v.min(0)); return (128, 128, 4) if e > 1 else (64, 64, 4)
def main():
    global THING
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True); ap.add_argument('--model', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--max-tris', type=int, default=1300); ap.add_argument('--head', type=float, default=12); ap.add_argument('--gain', type=float, default=1.15); ap.add_argument('--preview'); ap.add_argument('--small', action='store_true', help='play model: small textures')
    ap.add_argument('--thing', action='store_true', help='an object of a scene (key, door, fridge)'); ap.add_argument('--mid', type=int, default=0, help='also a lighter mesh of N triangles with the same textures'); a = ap.parse_args(); THING = a.thing; p = os.path.join(a.game, 'data', a.model); p = p if os.path.exists(p) else os.path.join(a.game, a.model); model = M.load_model(p)
    M.one_hand(model, os.path.splitext(os.path.basename(p))[0], {int(x) for x in os.environ.get('HANDS', '').split(',') if x})
    P, UV, K, tex, src, top, inv = build(model, a.max_tris, a.head, thing_size if a.thing else small if a.small else sizes, a.gain, a.thing)
    if os.environ.get('DUMP'): import pickle; pickle.dump((P, src, model, inv, UV, K, tex, top), open(os.environ['DUMP'], 'wb'))
    mid = None
    if a.mid and len(P) > a.mid:                                # the finished figure reduced again; its texture places and pages stay
        sc = np.array([[tex[c]['w'], tex[c]['h']] if c in tex else [1, 1] for c in K.tolist()], float)[:, None]; hw = np.where(P[:, :, 1].mean(1) * C[1, 1] > top - .28, 4.0, 1.0); q = (P, UV / sc, K)
        for ut, t1 in ((.05, .04), (.12, .06), (.25, .09)):
            r = S.simplify(q[0], q[1], np.full((len(q[0]), 3, 3), 128.0), q[2], np.zeros(len(q[0]), int), a.mid, border_weight=2.0, min_dot=0.05, uv_tol=ut, col_tol=1e9, weld_tol=.002, tol0=.003, tol1=t1, weight=np.where(q[0][:, :, 1].mean(1) * C[1, 1] > top - .28, 4.0, 1.0), **J_(q[0])); q = (r[0], r[1], r[3])
            if len(q[0]) <= a.mid * 1.08: break
        mp, mu, mk = q; mu = mu * np.array([[tex[c]['w'], tex[c]['h']] if c in tex else [1, 1] for c in mk.tolist()], float)[:, None]
        if BACKS and len(mp) > 200: t, cl_, op_ = backs(mp, src, model, inv, int(len(mp) * SECOND)); mp, mu, mk = np.concatenate([mp, mp[t][:, [0, 2, 1]]]), np.concatenate([mu, mu[t][:, [0, 2, 1]]]), np.concatenate([mk, mk[t]])
        mid = (mp, mu, mk); print('  lighter mesh: %d triangles' % len(mp))
        if a.preview and np.isfinite(mp).all(): preview(mp, mu, mk, tex, src, top, a.preview.replace('.png', '_mid.png'))
    def bad(P):                                                # edges longer than the full model's between bones that are no neighbours: they stretch when the figure moves
        b = bones_of(P); return sum(int((np.linalg.norm(P[:, i] - P[:, (i + 1) % 3], axis=1) > JOINT['R'][b[:, i], b[:, (i + 1) % 3]] * 1.02).sum()) for i in range(3))
    if JOINT: print('  edges past a joint: %d%s' % (bad(P), ', lighter mesh %d' % bad(mid[0]) if mid else ''))
    if BACKS and (not a.thing or os.environ.get('CREATURE')) and len(P) > 300:
        t, closed, open_ = backs(P, src, model, inv, int(len(P) * SECOND)); print('  holes %.1f %% of the figure; %d triangles get a second side, %.0f %% of it closed' % (100 * open_, len(t), 100 * closed))
        P, UV, K = np.concatenate([P, P[t][:, [0, 2, 1]]]), np.concatenate([UV, UV[t][:, [0, 2, 1]]]), np.concatenate([K, K[t]])
    nt, nv, nl, size = write(model, P, UV, K, tex, src, inv, a.out, mid)
    print('%s: %d tris (%d in the head), %d vertices, %d lists, textures %s, %d KB' % (os.path.basename(a.out), nt, (P[:, :, 1].mean(1) * C[1, 1] > top - .28).sum(), nv, nl, [(t['w'], t['h'], t['bpp'], t['cut']) for t in tex.values()], size >> 10))
    if a.preview and np.isfinite(P).all(): preview(P, UV, K, tex, src, top, a.preview)
if __name__ == '__main__': main()
