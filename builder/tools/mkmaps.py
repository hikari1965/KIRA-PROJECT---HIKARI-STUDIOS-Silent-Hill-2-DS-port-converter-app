#!/usr/bin/env python3
"""The game's area maps from the user's OWN install -> nitro:/map/kNN.kmp for engine/kira/map.c (local only). GPL-3.0-or-later.
KMP2: 256 x u16 colours of the lower screen (rows 1-14 of 16: 1..11 map, 12 black mark, 13 blue mark, 14 red mark, 15 James), 32x21 x u8 row,
32x21 tiles of 4 bit (256x168), u32 size of the small marks, small marks; then the large picture: 256 x u16 colours (0..235 map, 236.. as 12..15),
768x576 x u8, large marks. Marks: u16 n, per mark u16 flag, u16 runs, runs x (u16 x, u16 y, u8 length, u8 colour 0 black 1 blue 2 red). Mark tables: the 3DS port's map.dat.
usage: mkmaps.py <install data> <pack map.dat> <out dir>"""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.environ.get('SH2CONV') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sh2conv'))
from PIL import Image
import pics
data, dat, out = sys.argv[1:4]; os.makedirs(out, exist_ok=True); b = open(dat, 'rb').read(); o = 8
nr, = struct.unpack_from('<i', b, o); o += 4 + 12 * nr; nm, = struct.unpack_from('<i', b, o); o += 4; cache = {}
def still(n):
    if n not in cache: cache[n] = pics.load_still(os.path.join(data, 'pic', 'map' if os.path.exists(os.path.join(data, 'pic', 'map', n + '.tex')) else 'add', n + '.tex')).convert('RGBA')
    return cache[n]
W, H, ZW, ZH = 256, 168, 768, 576
INK = [2 | 2 << 5 | 3 << 10, 3 | 9 << 5 | 27 << 10, 27 | 2 << 5 | 2 << 10, 31 | 28 << 5 | 2 << 10]
c15 = lambda p: [int(r) >> 3 | (int(g) >> 3) << 5 | (int(b) >> 3) << 10 for r, g, b in p]
def bright(im):                                   # the paper is dim for a small screen: its own range stretched
    a = np.asarray(im).astype(float); lo, hi = np.percentile(a, .5), np.percentile(a, 99); return np.clip(248 - (hi - a) * min(248 / max(hi - lo, 1), 1.75), 0, 255)
def tiles(a):                                     # 672 tiles, 14 rows of 11 colours: tiles grouped by which row suits them best
    t = a.reshape(21, 8, 32, 8, 3).transpose(0, 2, 1, 3, 4).reshape(672, 64, 3); f = np.concatenate([t.mean(1), t.std(1), np.percentile(t, 10, axis=1)], 1); rng = np.random.default_rng(1)
    c = f[rng.choice(672, 14, replace=False)]
    for _ in range(20):
        g = ((f[:, None] - c[None]) ** 2).sum(2).argmin(1); c = np.array([f[g == k].mean(0) if (g == k).any() else f[rng.integers(672)] for k in range(14)])
    for it in range(6):
        P = np.zeros((14, 11, 3))
        for k in range(14):
            px = t[g == k].reshape(-1, 3) if (g == k).any() else t[rng.integers(672)]
            q = Image.fromarray(px.astype(np.uint8)[None]).quantize(colors=11, method=Image.MEDIANCUT, kmeans=3); pp = np.array((q.getpalette() + [0] * 33)[:33]).reshape(11, 3); P[k] = pp
        d = ((t[:, None, :, None] - P[None, :, None]) ** 2).sum(4); e = d.min(3).sum(2); g = e.argmin(1)
    return g, np.array([d[i, g[i]].argmin(1) for i in range(672)]) + 1, P
def runs(col):                                    # col: -1 none, else colour
    out = []
    for y in np.nonzero((col >= 0).any(1))[0]:
        x = 0; r = col[y]
        while x < len(r):
            if r[x] < 0: x += 1; continue
            e = x
            while e < len(r) and e - x < 255 and r[e] == r[x]: e += 1
            out.append(struct.pack('<HHBB', x, y, e - x, int(r[x]))); x = e
    return out
def ink(rgb): return np.where(rgb[..., 0] > rgb[..., 2] + 40, 2, np.where(rgb[..., 2] > rgb[..., 0] + 35, 1, 0))
def marks(mk, tabs, w, h, bold):
    M = []; S = 4 if bold else 2
    for flag, code, x0, y0, x1, y1 in tabs:
        X, Y = (((code >> 19 & 0x1fff) - 0x1000) * .0625, ((code >> 6 & 0x1fff) - 0x1000) * .0625); part = mk[y0:y1, x0:x1]
        if part.size == 0: continue
        a = part[..., 3].astype(float) * (2 if mk[:, :, 3].max() < 160 else 1); c = ink(part[..., :3].astype(int))
        u = ((np.arange(w * S) + .5) / (w * S) * 512 - 256 - X) * 2; v = ((np.arange(h * S) + .5) / (h * S) * 512 - 256 - Y) * 2      # S x S samples a pixel
        iu, iv = np.floor(u).astype(int), np.floor(v).astype(int); ok = ((iv >= 0) & (iv < a.shape[0]))[:, None] & ((iu >= 0) & (iu < a.shape[1]))[None]
        iu, iv = iu.clip(0, a.shape[1] - 1), iv.clip(0, a.shape[0] - 1); A = (a[iv][:, iu] > 80) & ok; K = c[iv][:, iu]
        f = lambda z: z.reshape(h, S, w, S).sum((1, 3)); n = np.stack([f(A & (K == k)) for k in range(3)], 2); col = np.where(n.sum(2) >= (S * S * .22 if bold else S * S * .5), (n * [1, 1.6, 1]).argmax(2), -1)
        R = runs(col); M.append(struct.pack('<HH', flag, len(R)) + b''.join(R))
    return struct.pack('<H', len(M)) + b''.join(M)
for m in range(nm):
    tex, mark = (b[o + k:o + k + 16].split(b'\0')[0].decode() for k in (0, 16)); nt = b[o + 36]; o += 37; tabs = []
    for t in range(nt):
        first, cnt = struct.unpack_from('<HH', b, o); o += 4
        for i in range(cnt): tabs.append((first + 1 + i,) + struct.unpack_from('<I4h', b, o)); o += 12
    if not tex: continue
    try: im = still(tex).convert('RGB')
    except Exception as e: print('skip', m, tex, e); continue
    g, ix, P = tiles(bright(im.resize((W, H), Image.LANCZOS))); pal = [0] * 256
    for k in range(14): pal[16 + 16 * k:32 + 16 * k] = [0] + c15(P[k]) + INK
    q = Image.fromarray(bright(im.resize((ZW, ZH), Image.LANCZOS)).astype(np.uint8)).quantize(colors=236, dither=Image.NONE); zp = (q.getpalette() + [0] * 768)[:708]
    mk = np.asarray(still(mark)) if mark else np.zeros((4, 4, 4), np.uint8); ix = ix.astype(np.uint8); sm = marks(mk, tabs, W, H, True)
    r = b'KMP2' + struct.pack('<256H', *pal) + bytes(int(v) + 1 for v in g) + (ix[:, ::2] | ix[:, 1::2] << 4).tobytes() + struct.pack('<I', len(sm)) + sm
    r += struct.pack('<256H', *c15(np.array(zp).reshape(-1, 3)), *INK, *[0] * 16) + q.tobytes() + marks(mk, tabs, ZW, ZH, False)
    open('%s/k%02d.kmp' % (out, m), 'wb').write(r); print(m, tex, mark, len(tabs), len(r) >> 10, end='; ', flush=True)
print()
