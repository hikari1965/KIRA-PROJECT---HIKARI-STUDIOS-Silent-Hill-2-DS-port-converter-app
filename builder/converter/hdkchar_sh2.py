#!/usr/bin/env python3
"""HDK character + cutscene converter for the 2001 PC .mdl/.anm files of YOUR OWN install -> DS actors (.hka).
GPL-3.0-or-later. File formats: Silent Hill Museum specs (MIT, laura-a-n-n), re-implemented here.
Finds the files itself:
  python3 hdkchar_sh2.py list    --game "<install>"                         models, cutscene folders, clip files
  python3 hdkchar_sh2.py convert --game "<install>" --model chr/jms/hhh_jms.mdl
        [--clips demo/first_toilet/hhh_jms.anm,chr/jms/jms_basic1.anm] [--cutscene first_toilet]
        --out out/local/chars/NAME.hka [--max-tris 500] [--names idle,walk]
--cutscene NAME adds every .anm in <install>/data/demo*/NAME/ as clips (named after the file).
Needs numpy. NOT covered yet: .cls (cutscene camera/timing, undocumented), textures (parts get the material colour),
skin weights (each vertex follows its first bone, rigid). The Euler order and bone space of the clips come from the spec's
description and are unverified: check the result in the actor viewer (--euler picks the order to try).
"""
import argparse, glob, math, os, struct, sys, json
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdkactor

UNITS_PER_M = 500.0
WRAP = os.environ.get('WRAP', '1') == '1'            # people get a wrapped head
C = np.diag([1.0, -1.0, -1.0])            # game (y down) -> engine (y up), keeps the winding

def u4(b, o): return struct.unpack_from('<I', b, o)[0]

def load_model(path):
    b = open(path, 'rb').read(); m = 64
    assert b[m:m+4] == bytes([3, 0, 255, 255]), 'not an SH2 PC model'
    names = ['version','init_mat','bone_count','skel_off','pairs_count','pairs_off','defpcm_off','prim_count','prim_off',
             'tprim_count','tprim_off','texblk_count','texblk_off','texid_count','texid_off','junk_off','cnode_count','cnode_off',
             'cluster_count','cluster_off','func_count','func_off','hit_off','box_off','flag','relmat_off','reltrans_off',
             'r0','r1','r2','r3','vert_count','vert_off','tvert_count','tvert_off','tri_off','ttri_off','ocm_count','tcm_count','cmap_off']
    d = dict(zip(names, struct.unpack_from('<%dI' % len(names), b, m + 4)))
    bc = d['bone_count']
    mats = np.array([struct.unpack_from('<16f', b, m + d['init_mat'] + 64*i) for i in range(bc)]).reshape(bc, 4, 4)   # row-vector convention
    st = m + d['init_mat'] + 64*bc; parent = [x if x != 255 else -1 for x in b[st:st+bc]]
    n = d['vert_count']
    V = np.frombuffer(b, np.uint8, n*48, m + d['vert_off']).reshape(n, 48)
    pos = V[:, :12].copy().view('<f4').reshape(n, 3); bi0 = V[:, 44].copy(); uv = V[:, 36:44].copy().view('<f4').reshape(n, 2)
    # up to four weights (floats at 12..27) for the four bone indices at 44..47: the strongest one moves the vertex on the DS
    w4 = np.nan_to_num(V[:, 12:28].copy().view('<f4').reshape(n, 4)); bdom = V[np.arange(n), 44 + w4.argmax(1)].copy()
    tri0 = m + d['tri_off']; tri1 = m + min(d['vert_off'], d['tprim_off'])
    idx = np.frombuffer(b, '<u2', (tri1 - tri0)//2, tri0)
    prims = []; o = m + d['prim_off']
    for _ in range(d['prim_count']):
        size = u4(b, o); h = o + 4
        nb = u4(b, h + 4); start, length = struct.unpack_from('<II', b, h + 112)
        diff = struct.unpack_from('<3f', b, h + 64)
        bmap = struct.unpack_from('<%dH' % nb, b, h + 124)
        npr, proff = struct.unpack_from('<2I', b, h + 12); pl = struct.unpack_from('<%dH' % npr, b, o + proff)       # weights 2-4 index bones, then these pairs (first bone, other bone)
        full = list(bmap) + [b[m + d['pairs_off'] + 2 * k + 1] for k in pl]; pfirst = [None] * nb + [b[m + d['pairs_off'] + 2 * k] for k in pl]
        ntex, toff = struct.unpack_from('<II', b, h + 20)             # texture indices: u16 list, offset from the wrapper start
        tex = list(struct.unpack_from('<%dH' % ntex, b, o + toff)) if 0 < ntex < 64 and o + toff + 2 * ntex <= len(b) else []
        prims.append(dict(start=start, length=length, bmap=bmap, full=full, pfirst=pfirst, diffuse=diff, tex=tex)); o += size
    conts, pairs = load_textures(b, d, m, bc)
    return dict(mats=mats, parent=parent, pos=pos, bi0=bi0, bdom=bdom, uv=uv, idx=idx, prims=prims, bones=bc, conts=conts, pairs=pairs)

def load_textures(b, d, m, bc):
    """Texture containers (DXT image + sprite list) and the (texture_index, sprite_id) pairs, per the Museum spec."""
    tex_count, tex_off = struct.unpack_from('<II', b, 8)
    conts = []
    if tex_count and b[tex_off:tex_off+4] == bytes([1, 9, 0x99, 0x19]):
        o = tex_off + 16
        for _ in range(tex_count):
            tid, w, h, w2, h2, sc = struct.unpack_from('<IHHHHH', b, o); o += 32
            spr = []
            for _s in range(sc):
                spr.append(struct.unpack_from('<IHHHHB', b, o)); o += 32
            fmt = spr[0][5] if spr else 0
            size = w * h if fmt != 0 else w * h // 2
            conts.append(dict(id=tid, w=w, h=h, spr=spr, off=o, fmt=fmt, mip=None)); o += size
    # texture_metadata sits after the default parent-child matrices
    p = m + d['init_mat'] + 64 * bc + bc
    if bc % 16: p += 16 - bc % 16
    pc = d['pairs_count']; p += 2 * pc
    if (2 * pc) % 16: p += 16 - (2 * pc) % 16
    p += 64 * pc
    mt = d['texblk_count']; p += 4 * mt
    if mt % 4 > 0: p += 16 - (4 * mt) % 16
    pairs = [struct.unpack_from('<II', b, p + 8 * i) for i in range(d['texid_count'])] if conts else []
    for c in conts: c['b'] = b
    return conts, pairs

def container_mip(c, reduce=8):
    """Average-colour mip of a container image (DXT1/3/5 only), cached; None when the format is not decoded."""
    if c['mip'] is not None: return c['mip'] if c['mip'] is not False else None
    kind = {0: 1, 2: 3, 4: 5}.get(c['fmt'])
    if kind is None: c['mip'] = False; return None
    from hdk.readers import sh2pc
    from PIL import Image
    n = c['w'] * c['h'] // (2 if kind == 1 else 1)
    img = sh2pc.decode_dxt(c['b'][c['off']:c['off'] + n], c['w'], c['h'], kind)
    im = Image.fromarray(img[:, :, :3]).resize((max(1, c['w'] // reduce), max(1, c['h'] // reduce)), Image.BOX)
    c['mip'] = np.asarray(im).astype(float); return c['mip']

def prim_container(model, pr):
    """Index of the texture container a primitive uses (first texture index -> sprite id -> container), or -1."""
    if not pr['tex'] or not model['pairs']: return -1
    ti = pr['tex'][0]
    if ti >= len(model['pairs']): return -1
    tex_index, sprite_id = model['pairs'][ti]
    for ci, c in enumerate(model['conts']):
        if any(sp[0] == sprite_id for sp in c['spr']): return ci
    return tex_index if tex_index < len(model['conts']) else -1

def sample(model, ci, uv):
    """RGB (0..255) of container ci at uv (wrapped), nearest on the averaged mip."""
    mip = container_mip(model['conts'][ci], 8) if ci >= 0 else None
    if mip is None: return None
    h, w = mip.shape[:2]
    return mip[int((uv[1] % 1.0) * h) % h, int((uv[0] % 1.0) * w) % w]

# models whose hands (and what they hold) are swapped by the game: primitive -> pose (table of the 3DS port's chr.c)
HAND_POSES = {
    ('hll_jms', 31): {**{6 + i: 3 + i for i in range(11)}, **{17 + i: 14 + i for i in range(7)}, 25: 21, 26: 21},
    ('lll_jms', 31): {**{5 + i: 3 + i for i in range(11)}, **{16 + i: 14 + i for i in range(7)}, 25: 21, 26: 21},
    ('hhl_jms', 25): {**{7 + i: 3 + i for i in range(11)}, 19: 21, 20: 21},
    ('hhh_jms', 15): {9: 21, 10: 21},
    ('lxx_mar', 31): {9: 3, 10: 4, 11: 5, 12: 6, 16: 4, 17: 5, 18: 7},
}
OPEN_HANDS = {'jms': {3, 14, 21}, 'mar': {3, 6, 7}}

def one_hand(model, name, poses=None):
    """keep one pose per hand: open hands unless `poses` says otherwise"""
    t = HAND_POSES.get((name, len(model['prims'])))
    if not t: return
    want = poses or OPEN_HANDS[name[-3:]]; n = len(model['prims'])
    model['prims'] = [p for i, p in enumerate(model['prims']) if i not in t or t[i] in want]
    print('  %s: hand poses %s kept, %d of %d pieces' % (name, sorted(want), len(model['prims']), n))

def strips(idx, p):
    s = idx[p['start']:p['start'] + p['length']]; out = []
    for k in range(len(s) - 2):
        a, c, e = int(s[k]), int(s[k+1]), int(s[k+2])
        if a != c and c != e and a != e: out.append((a, c, e) if k % 2 == 0 else (a, e, c))
    return out

def decimate(verts, tris, max_tris):
    """vertex clustering on a grid until <= max_tris (rigid parts, original colours kept per triangle)."""
    if len(tris) <= max_tris: return verts, tris
    lo = verts.min(0); span = max((verts.max(0) - lo).max(), 1e-6)
    best = (verts, tris)
    for cells in range(48, 2, -1):
        key = np.floor((verts - lo) / span * cells).astype(int)
        _, inv = np.unique(key, axis=0, return_inverse=True)
        out = [t for t in ((int(inv[a]), int(inv[b]), int(inv[c])) for a, b, c in tris) if len(set(t)) == 3]
        out = list(dict.fromkeys(out))
        cnt = np.bincount(inv); nv = np.zeros((inv.max() + 1, 3))
        for k in range(3): nv[:, k] = np.bincount(inv, verts[:, k]) / cnt
        best = (nv, out)
        if len(out) <= max_tris: break
    return best


def cluster_reduce(loc, UV, CC, Mt, target):
    """Fallback when the quadric simplifier is blocked by UV/colour seams: vertex clustering that keeps a mean UV and colour per
    cluster corner (rigid part, texture sampled per corner later). Used only for characters (tiny on screen)."""
    T = len(loc); P = loc.reshape(-1, 3); lo = P.min(0); span = max((P.max(0) - lo).max(), 1e-6)
    best = None
    for cells in range(40, 1, -1):
        key = np.floor((P - lo) / span * cells).astype(int)
        _, inv = np.unique(key, axis=0, return_inverse=True)
        inv = inv.reshape(-1); F = inv.reshape(T, 3)
        ok = (F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])
        seen = {}; keep = []
        for t in np.nonzero(ok)[0]:
            k = tuple(sorted(F[t]))
            if k not in seen: seen[k] = 1; keep.append(t)
        best = (inv, F, keep)
        if len(keep) <= target: break
    inv, F, keep = best; n = inv.max() + 1; cnt = np.bincount(inv, minlength=n).astype(float)
    def mean(a, d):
        a = a.reshape(-1, d); o = np.zeros((n, d))
        for k in range(d): o[:, k] = np.bincount(inv, a[:, k], minlength=n) / cnt
        return o
    nv = mean(loc, 3); nuv = mean(UV, 2); ncc = mean(CC, 3)
    keep = np.array(keep, int)
    return nv[F[keep]], nuv[F[keep]], ncc[F[keep]], Mt[keep], np.zeros(len(keep), int)

HEAD_AZ = [0, 20, 42, 70, 102, 140, 180, 220, 258, 290, 318, 340]; HEAD_EL = [62, 36, 14, -4, -24, -42]
HEAD_U = [0, 17, 32, 41, 47, 53, 64, 75, 81, 87, 96, 111, 128]; HEAD_V = [0, 4, 12, 24, 38, 52, 62]      # texels: half the width for the face
WHITE_UV = (1.5, 63.5)                                             # the last row is white: vertex colours show there

def container_full(c):
    kind = {0: 1, 2: 3, 4: 5}.get(c['fmt'])
    if kind is None: return None
    from hdk.readers import sh2pc
    n = c['w'] * c['h'] // (2 if kind == 1 else 1)
    return np.asarray(sh2pc.decode_dxt(c['b'][c['off']:c['off'] + n], c['w'], c['h'], kind)).astype(float)

def face_texture(model, P, UVs, CI, col, top_y):
    """128 x 64 picture of the head seen from its middle (outermost opaque surface of the original), 15 colours + white -> bytes"""
    from PIL import Image
    head = P.reshape(-1, 3); head = head[head[:, 1] > top_y - 0.22]
    o = np.array([(head[:, 0].min() + head[:, 0].max()) / 2, top_y - 0.125, (head[:, 2].min() + head[:, 2].max()) / 2])
    sub = 2; W, Hh = 128 * sub, 63 * sub
    az = np.radians(np.interp((np.arange(W) + .5) / sub, HEAD_U, HEAD_AZ + [360])); el = np.radians(np.interp((np.arange(Hh) + .5) / sub, HEAD_V, [90] + HEAD_EL))
    aa, ee = np.meshgrid(az, el); D = np.stack([np.sin(aa) * np.cos(ee), np.sin(ee), -np.cos(aa) * np.cos(ee)], -1).reshape(-1, 3)
    E1, E2 = P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]; S_ = o - P[:, 0]; Q = np.cross(S_, E1); e2q = (E2 * Q).sum(1)
    out = np.full((len(D), 3), np.nan); mips = {}
    for c in set(CI.tolist()):
        if c >= 0: mips[c] = container_full(model['conts'][c])
    for i, d in enumerate(D):
        h = np.cross(d, E2); a = (E1 * h).sum(1); f = 1 / np.where(np.abs(a) > 1e-12, a, 1e9); u = f * (S_ * h).sum(1); v = f * (Q @ d); t = f * e2q
        ok = np.nonzero((np.abs(a) > 1e-12) & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > .01))[0]
        if d[1] < -.4: ok = ok[t[ok] * -d[1] < .15]
        for k in ok[np.argsort(-t[ok])]:
            m = mips.get(int(CI[k]))
            if m is None: out[i] = col[k][:3]; break
            uv = UVs[k, 0] * (1 - u[k] - v[k]) + UVs[k, 1] * u[k] + UVs[k, 2] * v[k]; q = m[int((uv[1] % 1) * m.shape[0]) % m.shape[0], int((uv[0] % 1) * m.shape[1]) % m.shape[1]]
            if len(q) > 3 and q[3] < 110: continue
            out[i] = q[:3]; break
    im = out.reshape(Hh, W, 3)
    for y in range(Hh):                                            # holes: the colour above, then beside
        bad = np.isnan(im[y, :, 0])
        if bad.any() and y: im[y, bad] = im[y - 1, bad]
    im = np.nan_to_num(im, nan=90.0).reshape(63, sub, 128, sub, 3).mean((1, 3))
    q = Image.fromarray(np.clip(im, 0, 255).astype('u1')).quantize(15, method=Image.Quantize.MEDIANCUT, kmeans=3); idx = np.asarray(q); pal = np.array(q.getpalette()[:45] + [0] * 45, int)[:45].reshape(15, 3)
    full = np.zeros((64, 128), 'u1'); full[:63] = idx + 1; pal = np.vstack([[255] * 3, pal]) >> 3
    if os.environ.get('FACEPNG'): Image.fromarray(np.clip(im, 0, 255).astype('u1')).resize((1024, 504), 0).save(os.environ['FACEPNG'])
    return (full[:, 0::2] | (full[:, 1::2] << 4)).tobytes() + struct.pack('<16H', *(int(r | g << 5 | b << 10) for r, g, b in pal))

def wrap_head(P, K, top_y):
    """P (T,3,3) engine metres, K (T,3,3) corner colours -> [(3 corners, 3 colours)]: rays from the middle of the head, outermost hit."""
    head = P.reshape(-1, 3); head = head[head[:, 1] > top_y - 0.22]
    o = np.array([(head[:, 0].min() + head[:, 0].max()) / 2, top_y - 0.125, (head[:, 2].min() + head[:, 2].max()) / 2])
    az = np.radians(HEAD_AZ); el = np.radians(HEAD_EL)            # 0 = the face (engine -z), finer there
    A, E1, E2 = P[:, 0] - o, P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]
    def hit(d):
        h = np.cross(d, E2); a = (E1 * h).sum(1); ok = np.abs(a) > 1e-12; f = 1 / np.where(ok, a, 1); s_ = -A
        u = f * (s_ * h).sum(1); q = np.cross(s_, E1); v = f * (q @ d); t = f * (E2 * q).sum(1)
        ok &= (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0.01)
        if not ok.any(): return None
        i = np.nonzero(ok)[0]; i = i[t[i].argmax()]
        return t[i], (1 - u[i] - v[i]) * K[i, 0] + u[i] * K[i, 1] + v[i] * K[i, 2]
    def point(e, a):
        rs, cs = [], []
        for de, da in ((0, 0), (.07, 0), (-.07, 0), (0, .08), (0, -.08), (.05, .05), (-.05, -.05), (.05, -.05), (-.05, .05)):
            e_, a_ = e + de, a + da
            r = hit(np.array([math.sin(a_) * math.cos(e_), math.sin(e_), -math.cos(a_) * math.cos(e_)]))
            if r: rs.append(r[0]); cs.append(r[1])
        d = np.array([math.sin(a) * math.cos(e), math.sin(e), -math.cos(a) * math.cos(e)])
        if e < -.6:                                                # below the chin only the neck counts, not the shoulders
            m_ = [i for i, r in enumerate(rs) if r * math.sin(-e) < 0.15]; rs = [rs[i] for i in m_]; cs = [cs[i] for i in m_]
            if not rs: return o + d * (0.07 / math.cos(e)), None
        if not rs: return o + d * 0.06, None
        return o + d * float(np.percentile(rs, 65)), np.mean(cs[:1] * 3 + cs, 0)
    # last ring: a plain neck, from horizontal rays at its own height
    nk = P.reshape(-1, 3); nk = nk[(nk[:, 1] < top_y - 0.23) & (nk[:, 1] > top_y - 0.30) & (np.abs(nk[:, 0] - o[0]) < .07)]
    ax = np.array([o[0], top_y - 0.265, (np.percentile(nk[:, 2], 15) + np.percentile(nk[:, 2], 85)) / 2 if len(nk) else o[2]])
    def neck(a):
        nonlocal A
        d = np.array([math.sin(a), 0, -math.cos(a)]); A = P[:, 0] - ax; r = hit(d); A = P[:, 0] - o
        front = math.cos(a) > .3                                  # under the chin: slimmer and in shadow, so the jaw line shows
        c = r[1] if r and r[0] < .1 else None
        return ax + [0, -.055, 0] + d * min(max(r[0], .045) if r else .06, .05 if front else .065), c
    G = [[point(e, a) for a in az] for e in el] + [[neck(a) for a in az]]; pole = point(math.pi / 2, 0); n = len(az)
    for r in range(len(G)):                                       # rays that left through the open neck take the colour above
        for k in range(n):
            if G[r][k][1] is None: G[r][k] = (G[r][k][0], G[r - 1][k][1] if r else pole[1])
    under = [(ax + (G[-1][k][0] - ax) * [.95, 0, .95] + [0, .012, 0], np.array(G[-1][k][1] if G[-1][k][1] is not None else G[-2][k][1]) * .55) for k in range(n)]
    G.insert(-1, under)                                            # a ring just below the jaw
    if pole[1] is None: pole = (pole[0], G[0][0][1])
    out = []
    def add(*q):
        t = np.array([x[0] for x in q]); uv = [x[2] for x in q]
        if np.cross(t[1] - t[0], t[2] - t[0]) @ (t.mean(0) - o) < 0: q = (q[0], q[2], q[1]); t = t[[0, 2, 1]]; uv = [uv[0], uv[2], uv[1]]
        out.append((t, [x[1] for x in q], uv))
    for k in range(n):
        m = (k + 1) % n; ne = len(el); u0, u1 = HEAD_U[k], HEAD_U[k + 1]
        def g(r, j, u): return (*G[r][j], (u, HEAD_V[r + 1]) if r < ne else None)
        add((*pole, ((u0 + u1) / 2, HEAD_V[0])), g(0, k, u0), g(0, m, u1))
        for r in range(len(G) - 1): add(g(r, k, u0), g(r + 1, k, u0), g(r + 1, m, u1)); add(g(r, k, u0), g(r + 1, m, u1), g(r, m, u1))
    return out

def visible(P, size=0.006, views=42, count=False):
    """mask of the triangles of a figure seen from outside (either side) in one of `views` directions; z-buffer with `size` m pixels"""
    seen = np.zeros(len(P), int); ctr = P.reshape(-1, 3).mean(0); g = math.pi * (3 - math.sqrt(5))
    # sample points: enough per triangle for the pixel size
    A = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2; n = np.clip((A / (size * size) * 3).astype(int) + 4, 4, 4000)
    ti = np.repeat(np.arange(len(P)), n); rng = np.random.default_rng(1); r = rng.random((len(ti), 2)); f = r.sum(1) > 1; r[f] = 1 - r[f]
    X = P[ti, 0] + r[:, :1] * (P[ti, 1] - P[ti, 0]) + r[:, 1:] * (P[ti, 2] - P[ti, 0]) - ctr
    for i in range(views):
        y = 1 - 2 * (i + .5) / views; h = math.sqrt(1 - y * y); d = np.array([math.cos(g * i) * h, y, math.sin(g * i) * h])
        a = np.cross(d, [0, 1, 0] if abs(y) < .9 else [1, 0, 0]); a /= np.linalg.norm(a); b = np.cross(d, a)
        px = np.floor(X @ a / size).astype(np.int64); py = np.floor(X @ b / size).astype(np.int64); z = X @ d
        _, k = np.unique(px * 100003 + py, return_inverse=True); zm = np.full(k.max() + 1, -9e9); np.maximum.at(zm, k, z)
        hit = z > zm[k] - size * .7
        c = np.bincount(ti[hit], minlength=len(P)); seen += c >= np.maximum(1, n * .04)
    return seen if count else seen > 0

def keep_closed(P, vis, weld=0.004, rings=3):
    """hidden triangles next to visible ones come back (a few rings): they close armpits and sleeves once the figure moves"""
    _, ix = np.unique(np.round(P.reshape(-1, 3) / weld).astype(int), axis=0, return_inverse=True); ix = ix.reshape(-1, 3); k = vis.copy()
    for _ in range(rings):
        on = np.zeros(ix.max() + 1, bool); on[ix[k].ravel()] = True; k |= on[ix].sum(1) >= 2
    return k

def loose_pieces(P, weld=0.004, min_tris=100, min_len=1.0):
    """masks of the connected pieces (not the largest) that are at least min_len metres long"""
    _, ix = np.unique(np.round(P.reshape(-1, 3) / weld).astype(int), axis=0, return_inverse=True); ix = ix.reshape(-1, 3); p = list(range(ix.max() + 1))
    def f(x):
        while p[x] != x: p[x] = p[p[x]]; x = p[x]
        return x
    for a, b, c in ix.tolist(): p[f(b)] = f(a); p[f(c)] = f(a)
    r = np.array([f(t) for t in ix[:, 0].tolist()]); u, n = np.unique(r, return_counts=True)
    return [r == x for x, m in zip(u, n) if m >= min_tris and m < n.max() and np.ptp(P[r == x].reshape(-1, 3), axis=0).max() > min_len]

def rot_to_euler(M):
    """column-convention M = Rz(c) Ry(b) Rx(a) -> degrees (a, b, c)."""
    b = -math.asin(max(-1, min(1, M[2, 0]))); a = math.atan2(M[2, 1], M[2, 2]); c = math.atan2(M[1, 0], M[0, 0])
    return [math.degrees(a), math.degrees(b), math.degrees(c)]

def euler_row(r, order):
    """spec: three angles (radians); build the row-vector rotation matrix in the given axis order."""
    def rx(t): c, s = math.cos(t), math.sin(t); return np.array([[1,0,0],[0,c,s],[0,-s,c]])
    def ry(t): c, s = math.cos(t), math.sin(t); return np.array([[c,0,-s],[0,1,0],[s,0,c]])
    def rz(t): c, s = math.cos(t), math.sin(t); return np.array([[c,s,0],[-s,c,0],[0,0,1]])
    f = {'x': (rx, r[0]), 'y': (ry, r[1]), 'z': (rz, r[2])}
    M = np.eye(3)
    for ax in order: M = M @ f[ax][0](f[ax][1])
    return M

RIGS = {   # joint bones for the procedural walk, by bone count (SH2 James skeleton, 71 bones; L = world -x side)
    71: dict(Lhip=4, Lshin=6, Lfoot=25, Larm=27, Lfore=31, Rhip=5, Rshin=7, Rfoot=26, Rarm=28, Rfore=32),
}

def build(model, clips, max_tris, order, name, fps=10, min_src=60, bind_idle=False, root_motion=False, procedural_walk=False):
    mats = model['mats']; bc = model['bones']; parent = model['parent']
    Rw = mats[:, :3, :3]; tw = mats[:, 3, :3]
    inv = [np.linalg.inv(m) for m in mats]
    bones = []; rest_rot = []
    for i in range(bc):
        p = parent[i]
        loc = mats[i] @ (inv[p] if p >= 0 else np.eye(4))           # local bind, row vectors
        t = (C @ loc[3, :3]) / UNITS_PER_M
        bones.append(dict(parent=p, pos=[float(x) for x in t])); rest_rot.append(loc[:3, :3])
    # parts: triangles grouped by the bone of their first vertex; vertices moved into that bone's local space
    groups = {}
    for pr in model['prims']:
        for a, b_, c in strips(model['idx'], pr):
            vs = []; uvs = []; vb = []
            for q in (a, b_, c):
                bone = pr['bmap'][model['bi0'][q]] if model['bi0'][q] < len(pr['bmap']) else 0
                world = np.append(model['pos'][q], 1.0) @ mats[bone]
                vs.append(world[:3]); uvs.append(model['uv'][q]); vb.append(pr['full'][model['bdom'][q]] if model['bdom'][q] < len(pr['full']) else bone)
            owner = max(vb, key=vb.count)
            col = [int(max(0, min(1, x)) * 255) for x in pr['diffuse']]
            ci = prim_container(model, pr)
            if ci < 0 and min(col) > 235: col = [170, 160, 150]      # no texture found and a white material: neutral grey
            groups.setdefault(owner, []).append((vs, col, uvs, ci, vb))
    # 1) small bones (fingers, face details) fold into their parent bone: fewer parts, fewer seams
    src = {b: len(v) for b, v in groups.items()}; into = {}
    for b in sorted(groups, key=lambda x: src[x]):
        while len(groups.get(b, [])) and len(groups[b]) < min_src and parent[b] >= 0:
            groups.setdefault(parent[b], []).extend(groups.pop(b)); into[b] = parent[b]; b = parent[b]
    # 2) triangle budget shared by source size (sum stays <= max_tris), reduced with the kit's quadric-error simplifier
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'hdk'))
    from hdk import simplify as S
    # whole skin at once (parts stay joined: a seam between two bones only slides along itself); the figure is vertex coloured, so
    # texture seams do not hold the reducer back and the colours are read again from the full model afterwards
    def fold(b):
        while b in into and b not in groups: b = into[b]
        return b
    P0 = []; B0 = []; K0 = []; U0 = []; I0 = []; D0 = []; VB = []
    for bone, items in sorted(groups.items()):
        for it in items:
            P0.append(it[0]); B0.append(bone); VB.append([fold(b) for b in it[4]])
            uv = np.array(it[2], float).reshape(3, 2); q = []
            for u in (uv * .9 + uv.mean(0) * .1):                              # a hair inside the triangle
                rgb = sample(model, int(it[3]), u) if it[3] >= 0 else None
                q.append(it[1] if rgb is None else rgb)
            K0.append(q); U0.append(uv); I0.append(int(it[3])); D0.append(it[1])
    P0 = np.array(P0, float) / UNITS_PER_M; B0 = np.array(B0); K0 = np.array(K0, float)[..., :3]
    VP = P0.reshape(-1, 3).copy(); VB = np.array(VB).reshape(-1)              # every source corner with the bone that moves it
    vkey = {}
    for q, b in zip(np.round(VP / .002).astype(int).tolist(), VB.tolist()): vkey.setdefault(tuple(q), {}).setdefault(b, 0); vkey[tuple(q)][b] += 1
    def bone_at(v):
        i = int(((VP - v) ** 2).sum(1).argmin()); c = vkey[tuple(np.round(VP[i] / .002).astype(int).tolist())]; return max(sorted(c), key=c.get)
    # triangles nobody can see from outside (inside of the mouth, cloth under the coat) go first: 42 views of the full model
    U0 = np.array(U0, float); I0 = np.array(I0); D0 = np.array(D0, float)
    P0, B0, K0, U0, I0, D0 = (lambda k: (P0[k], B0[k], K0[k], U0[k], I0[k], D0[k]))(keep_closed(P0, visible(P0)))
    # a figure taller than 1.2 m is a person: its head (top 27 cm) is what the close-ups show. Error-driven merging turns a small dense
    # head into a cone, so the head is wrapped instead: an even 156-triangle net pulled onto the outermost surface of the original
    yy = P0[:, :, 1] * C[1, 1]; top_y = yy.max(); H0 = np.zeros(len(P0), bool)
    if WRAP and top_y - yy.min() > 1.2: H0 = yy.mean(1) > top_y - 0.27
    wrapped = []
    if H0.any():
        ids, cnt = np.unique(B0[H0], return_counts=True); hb = int(ids[cnt.argmax()])
        near = yy.max(1) > top_y - 0.36
        wrapped = wrap_head(P0[near] @ C.T, K0[near], top_y); face = face_texture(model, P0[near] @ C.T, U0[near], I0[near], D0[near], top_y)
        P0, B0, K0 = P0[~H0], B0[~H0], K0[~H0]
    def simp(k, n):
        r = S.simplify(P0[k], np.zeros((k.sum(), 3, 2)), np.zeros((k.sum(), 3, 3)), B0[k], np.zeros(k.sum(), int), n,
                       border_weight=8.0, min_dot=0.1, uv_tol=1e9, col_tol=1e9, weld_tol=0.004, tol0=0.004, tol1=0.05); return r[0], r[3]
    # a big loose piece (the great knife, a spear) gets its own share: thin things cost the reducer no error and would vanish
    left = max_tris - len(wrapped); rest = np.ones(len(P0), bool); out = []
    onepot = os.environ.get('ONEPOT') == '1'      # small objects: one budget for the whole thing
    for k in ([] if onepot else loose_pieces(P0)):
        n = max(80, max_tris // 10); out.append(simp(k, n)); left -= len(out[-1][0]); rest &= ~k
    # so does every separate piece of clothing (boots, socks, shoes): in one pot the reducer ate Maria's boots and Laura's feet whole
    ar = lambda k: float(np.linalg.norm(np.cross(P0[k][:, 1] - P0[k][:, 0], P0[k][:, 2] - P0[k][:, 0]), axis=1).sum()) / 2
    if rest.any() and not onepot:
        ri = np.nonzero(rest)[0]; own = []
        for q in loose_pieces(P0[rest], min_tris=8, min_len=0.06):
            k = np.zeros(len(P0), bool); k[ri[q]] = True; own.append(k)
        whole = ar(rest); share = left
        for k in own:
            n = min(int(k.sum()), max(28, int(share * ar(k) / whole))); out.append(simp(k, n)); left -= len(out[-1][0]); rest &= ~k
    out.append(simp(rest, max(left, 60))); P = np.concatenate([o[0] for o in out]); Bn = np.concatenate([o[1] for o in out])
    parts = []; skin = []; seen = {}; tot = 0; n0 = np.cross(P0[:, 1] - P0[:, 0], P0[:, 2] - P0[:, 0]); n0 /= np.linalg.norm(n0, axis=1, keepdims=True) + 1e-12
    trees = {}
    for bone in sorted(set(B0.tolist())):
        k = np.nonzero(B0 == bone)[0]; trees[bone] = (P0[k].reshape(-1, 3), K0[k].reshape(-1, 3), np.repeat(n0[k], 3, 0))
    for bone in sorted(set(Bn.tolist())):
        for tr in P[Bn == bone]:
            nn = np.cross(tr[1] - tr[0], tr[2] - tr[0]); nn /= np.linalg.norm(nn) + 1e-12
            tree, kc, kn = trees[bone]; cs = []
            for v in tr * .8 + tr.mean(0) * .2:
                d = np.linalg.norm(tree - v, axis=1); i = np.argsort(d)[:24]; d = d[i]; w = np.exp(-(d / 0.02) ** 2) * (np.clip(kn[i] @ nn, 0, 1) + .02) + 1e-9
                cs.append([int(x) for x in (kc[i] * w[:, None]).sum(0) / w.sum()])
            vs = []
            for v in tr:                                                        # each corner in the space of its own bone: joints stay closed
                k = tuple(np.round(v, 5)); b = seen[k] = seen.get(k) if k in seen else bone_at(v)
                vs.append((b, [float(x) for x in (np.append(v * UNITS_PER_M, 1.0) @ inv[b])[:3] @ C.T / UNITS_PER_M]))
            skin.append((vs, cs)); tot += 1
    if os.environ.get('RIGID') == '1':              # things held in a hand: plain pieces, each on its own bone, no joined skin (the engine draws them inside the owner's walk)
        by = {}
        for vs, cs in skin:
            bs = [b for b, _ in vs]; b = max(bs, key=bs.count); w = []
            for q, v in vs:
                p_ = (np.append(C @ np.array(v) * UNITS_PER_M, 1.0) @ mats[q] @ inv[b])[:3]; w.append([float(x) for x in C @ p_ / UNITS_PER_M])
            by.setdefault(b, []).append([*w, cs])
        for b, t in sorted(by.items()): parts.append(dict(bone=b, tris=t, kind=0))
        skin = []
    if wrapped:
        tl = []; tx = []; uvs = []
        for tr, cs, uv in wrapped:
            loc = (np.concatenate([(tr @ C) * UNITS_PER_M, np.ones((3, 1))], 1) @ inv[hb])[:, :3] @ C.T / UNITS_PER_M; v = [list(map(float, loc[q])) for q in range(3)]
            cs = [[int(x) for x in c] for c in cs]; tl.append([*v, cs]); on = all(u is not None for u in uv)
            tx.append([*v, [[255] * 3] * 3 if on else cs]); uvs.append(uv if on else [WHITE_UV] * 3)
        parts.append(dict(bone=hb, tris=tx, uvs=uvs, tex=face, kind=1)); parts.append(dict(bone=hb, tris=tl, kind=2))
        tot += len(tl)
    print(f'  skin {len(P0)} -> {tot} triangles, {len(set(b for vs, _ in skin for b, _ in vs))} bones move the skin')
    out_clips = {}
    if bind_idle:                                   # frame 0 = the bind pose itself: tests mesh + skeleton without any animation maths
        out_clips['idle'] = dict(fps=fps, loop=True, frames=[[rot_to_euler(C @ rest_rot[i].T @ C.T) + [0.0, 0.0, 0.0] for i in range(bc)]])
    if procedural_walk:
        rig = RIGS.get(bc)
        if rig is None: print(f'  (no walk rig for {bc} bones: skipped)')
        else:
            Wb = [C @ mats[i][:3, :3].T @ C.T for i in range(bc)]            # world bind rotations, column convention
            def cycle(n, A, K, ARM, bob, lean, fps_):
                fl = []
                for f in range(n):
                    ph = 2 * math.pi * f / n
                    ang = {}                                                  # bone -> absolute swing about world X (degrees, + = forward)
                    for side, sg in (('L', 1.0), ('R', -1.0)):
                        hip = A * sg * math.sin(ph); bend = K * max(0.0, math.cos(ph) * sg + (0.15 if sg > 0 else 0.15))
                        ang[rig[side + 'hip']] = hip
                        ang[rig[side + 'shin']] = hip - bend
                        ang[rig[side + 'foot']] = 0.45 * (hip - bend)
                        up = -ARM * sg * math.sin(ph)
                        ang[rig[side + 'arm']] = up
                        ang[rig[side + 'fore']] = up + (14 + 10 * ARM / 20)
                    Wn = [None] * bc; row = []
                    for i in range(bc):
                        p_ = parent[i]
                        if i in ang:
                            a = math.radians(ang[i]); Q = np.array([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]])
                            Wn[i] = Q @ Wb[i]
                        elif p_ >= 0:
                            Wn[i] = Wn[p_] @ (Wb[p_].T @ Wb[i])
                        else:
                            # root: lean forward a little (about world X) when running
                            a = math.radians(lean); Q = np.array([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]])
                            Wn[i] = Q @ Wb[i]
                        Lc = Wn[i] if p_ < 0 else Wn[p_].T @ Wn[i]
                        E = rot_to_euler(Lc)
                        add = [0.0, 0.0, 0.0]
                        if p_ < 0: add = [0.0, bob * abs(math.sin(ph)), 0.0]
                        row.append(E + add)
                    fl.append(row)
                return dict(fps=fps_, loop=True, frames=fl)
            out_clips['walk'] = cycle(12, 26, 38, 18, 0.018, 0, 14)
            out_clips['run'] = cycle(10, 42, 70, 40, 0.035, 8, 20)
    for cname, frames in clips.items():
        fl = []
        step = max(1, round(30 / fps))          # source clips run at 30 fps; fewer frames = less RAM on the DS
        for f in frames[::step]:
            row = []
            for i in range(bc):
                rec = f[i] if i < len(f) else None
                if rec is None or rec[0] == 'id':
                    R = rest_rot[i] if rec is None else np.eye(3); tr = None
                else:
                    R = euler_row(rec[1], order); tr = rec[2]
                E = rot_to_euler(C @ R.T @ C.T)                       # row -> column convention, then game -> engine axes
                add = [0.0, 0.0, 0.0]
                if tr is not None:
                    tv = np.array(tr, dtype=float)
                    if np.all(np.isfinite(tv)):
                        t = (C @ tv) / UNITS_PER_M
                        add = [float(t[k] - bones[i]['pos'][k]) for k in range(3)]
                        if bones[i]['parent'] < 0 and not root_motion: add = [0.0, 0.0, 0.0]      # walk in place: the engine moves the figure
                        # non-root translations in some clips decode as noise (~20% of the walk clips): keep only
                        # plausible ones (within 0.5 m of the rest offset), otherwise the bone stays at its rest offset
                        if bones[i]['parent'] >= 0 and sum(x * x for x in add) > 0.25: add = [0.0, 0.0, 0.0]
                row.append(E + add)
            fl.append(row)
        out_clips[cname] = dict(fps=fps, loop=True, frames=fl)
    allv = np.concatenate([(np.array([[v for v in t[:3]] for t in p['tris']]).reshape(-1, 3)) for p in parts]) if parts else np.zeros((1, 3))
    print(f'  parts folded to {len(parts)}; part-local extent max {np.abs(allv).max():.2f} m')
    return dict(name=name, bones=bones, parts=parts, skin=skin, clips=out_clips), tot

def discover(game):
    data = os.path.join(game, 'data')
    models = sorted(glob.glob(os.path.join(data, 'chr*', '*', '*.mdl')))
    cuts = sorted(d for d in glob.glob(os.path.join(data, 'demo*', '*')) if os.path.isdir(d))
    return data, models, cuts

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['list', 'convert']); ap.add_argument('--game', required=True)
    ap.add_argument('--model'); ap.add_argument('--clips', default=''); ap.add_argument('--cutscene')
    ap.add_argument('--out'); ap.add_argument('--max-tris', type=int, default=350)
    ap.add_argument('--fps', type=int, default=10); ap.add_argument('--bind-idle', action='store_true'); ap.add_argument('--euler', default='xyz'); ap.add_argument('--names', default=''); ap.add_argument('--root-motion', action='store_true'); ap.add_argument('--procedural-walk', action='store_true', help='add walk/run clips made from the skeleton (no .anm needed)')
    a = ap.parse_args()
    data, models, cuts = discover(a.game)
    if a.cmd == 'list':
        print(f'{len(models)} models (data/chr*/<who>/*.mdl), {len(cuts)} cutscene folders (data/demo*/<name>/)')
        for m in models: print('  model', os.path.relpath(m, data))
        for c in cuts: print('  cutscene', os.path.relpath(c, data), [os.path.basename(x) for x in glob.glob(c + '/*.anm')])
        return
    mp = os.path.join(data, a.model); model = load_model(mp)
    one_hand(model, os.path.splitext(os.path.basename(a.model))[0], {int(x) for x in os.environ.get('HANDS', '').split(',') if x})
    files = [os.path.join(data, c) for c in a.clips.split(',') if c]
    if a.cutscene:
        for d in glob.glob(os.path.join(data, 'demo*', a.cutscene)): files += sorted(glob.glob(d + '/*.anm'))
    names = a.names.split(',') if a.names else []
    import sh2anm_reader
    clips = {}
    for k, f in enumerate(files):
        nm = names[k] if k < len(names) else os.path.splitext(os.path.basename(f))[0][:11]
        clips[nm], _, _ = sh2anm_reader.read_anm(open(f, 'rb').read(), model['parent'])
    d, tot = build(model, clips, a.max_tris, a.euler, os.path.splitext(os.path.basename(a.model))[0], a.fps, 60, a.bind_idle, a.root_motion, a.procedural_walk)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    open(a.out, 'wb').write(hdkactor.convert(d, None))
    if tot > a.max_tris * 2: print(f'WARNING: {tot} triangles after reduction (target {a.max_tris}): the reducer could not go lower (UV/colour seams); fine for a cutscene, too many next to a room')
    print(f'{a.out}: {len(d["bones"])} bones, {len(d["parts"])} parts, {tot} tris, {len(clips)} clips')

if __name__ == '__main__':
    main()
