#!/usr/bin/env python3
"""texedge.py <hdr>... : white or black dashes along seams. The game's texture pages leave unused areas plain white (or black); the DS samples a hair past
a triangle's edge (also round the page: v = -1/16 is the last row) and the scaled-down page has mixed edge texels. Every page is measured with the
room's own texture coordinates: edge texels mixed with the filling take the colour next to them, and the colours grow 4 texels into the unused area.
Works on the converted file in its own format (16 / 256 colours: indices; 4x4 blocks: indices and block palettes). Same size, safe to run twice. GPL-3.0-or-later."""
import sys, os, struct, numpy as np
from multiprocessing import Pool
from PIL import Image, ImageDraw
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import hdrpatch as H
def cover(T, w, h):
    im = Image.new('L', (w, h)); d = ImageDraw.Draw(im)
    for t in T:
        lo = np.floor(t.min(0) / [w, h] + 1e-6); hi = np.ceil(t.max(0) / [w, h] - 1e-6); n = np.maximum(hi - lo, 1)
        if n.max() > 6: return np.ones((h, w), bool)
        for i in range(int(n[0])):
            for j in range(int(n[1])):
                q = t - (lo + [i, j]) * [w, h]; a = q - .5                 # texel centres
                d.polygon([tuple(x) for x in np.round(a, 2).tolist()], fill=1)
    return np.asarray(im) > 0
N8 = [(0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)]
def roll(a, d): return np.roll(np.roll(a, d[0], 0), d[1], 1)
def near(m, n=1):
    for _ in range(n): m = m | np.logical_or.reduce([roll(m, d) for d in N8])
    return m
def rims(T, w, h):
    """texels on the outline of the islands (edges only one triangle has), also where two islands touch"""
    n = {}
    for t in np.round(T * 2).astype(int).tolist():
        for i in range(3):
            k = tuple(sorted((tuple(t[i]), tuple(t[(i + 1) % 3])))); n[k] = n.get(k, 0) + 1
    im = Image.new('L', (w, h)); d = ImageDraw.Draw(im)
    for (a, b), c in n.items():
        if c == 1:
            o = np.floor(np.minimum(a, b) / np.array([2 * w, 2 * h])) * [w, h]; d.line([a[0] / 2 - .5 - o[0], a[1] / 2 - .5 - o[1], b[0] / 2 - .5 - o[0], b[1] / 2 - .5 - o[1]], fill=1, width=2)
    m = np.asarray(im) > 0; return m
def plan(rgb, used, rim):
    """-> fill mask, source (flat index of the texel whose colour each filled one takes)"""
    L = rgb.max(2); h, w = used.shape; brd = np.zeros((h, w), bool); brd[[0, -1]] = True; brd[:, [0, -1]] = True; edge = used & (near(~used) | rim | brd); core = used & ~edge; s = np.zeros((h, w)); c = np.zeros((h, w))
    for d in [(y, x) for y in range(-2, 3) for x in range(-2, 3)]: s += roll(L * core, d); c += roll(core, d)
    out = np.median(L[~used]); inner = np.where(c > 0, s / np.maximum(c, 1), np.where(abs(L - out) < 30, 255 - out, L))      # islands a texel or two wide have no inside
    bad = edge & (abs(L - inner) > 14) & ((out - inner) * (L - inner) > 0) & (abs(out - inner) > 40)
    good = used & ~bad; src = np.where(good, np.arange(h * w).reshape(h, w), -1); have = good.copy()
    for _ in range(4):
        new = np.full((h, w), -1)
        for d in N8: r = roll(np.where(have, src, -1), d); new = np.where((new < 0) & (r >= 0), r, new)
        add = ~have & (new >= 0); src[add] = new[add]; have |= add
    return have & ~good, src, int(bad.sum())
def one(f):
    f = os.path.realpath(f); R = H.load(f); b = R['b']; to, tc = struct.unpack_from('<2I', b, 68); done = nbad = 0
    mo, mc = struct.unpack_from('<2I', b, 76); cut = {struct.unpack_from('<hBB', b, mo + 8 * i)[0] for i in range(mc) if b[mo + 8 * i + 2] < 31}
    for i in range(tc):
        w, h, fmt, fl, nc, do, po = struct.unpack_from('<HHBBHII', b, to + 16 * i); T = R['UV'][R['tex'] == i]
        if fmt not in (2, 3, 4, 5) or fl & 1 or not len(T) or i in cut or nc == 0: continue
        used = cover(T, w, h)
        if used.all() or not used.any(): continue
        pal = np.frombuffer(bytes(b[po:po + 2 * nc]), '<u2').astype(int); P = np.stack([pal >> s & 31 for s in (0, 5, 10)], 1) * 8.0
        if fmt == 5:
            n = w * h // 16; t = np.frombuffer(bytes(b[do:do + 4 * n]), '<u4').copy(); x = np.frombuffer(bytes(b[do + 4 * n:do + 6 * n]), '<u2').copy()
            q = ((t[:, None] >> (2 * np.arange(16, dtype='u4'))) & 3).astype(int)
            if ((q == 3) & ((x >> 14) < 2)[:, None]).any(): continue                       # a page with holes: its clear texels are wanted
            def cols(x):
                md = x.astype(int) >> 14; p0 = (x.astype(int) & 0x3fff) * 2; C = np.stack([P[np.minimum(p0 + k, nc - 1)] for k in range(4)], 1); m = md == 1; C[m, 2] = (C[m, 0] + C[m, 1]) / 2
                m = md == 3; a, z = C[m, 0].copy(), C[m, 1].copy(); C[m, 2] = (a * 5 + z * 3) / 8; C[m, 3] = (a * 3 + z * 5) / 8; C[md < 2, 3] = 1e4; return C
            C = cols(x); un = lambda a: a.reshape(h // 4, w // 4, 4, 4, *a.shape[2:]).swapaxes(1, 2).reshape(h, w, *a.shape[2:]); bl = lambda a: a.reshape(h // 4, 4, w // 4, 4, *a.shape[2:]).swapaxes(1, 2).reshape(n, 16, *a.shape[2:])
            rgb = un(np.take_along_axis(C, q[..., None].repeat(3, -1), 1)); fill, src, k = plan(rgb, used, rims(T, w, h)); want = bl(rgb.reshape(-1, 3)[np.where(src < 0, 0, src)]); F = bl(fill); U = bl(used & ~fill); nb = np.arange(n).reshape(h // 4, w // 4); new = x.copy()
            for j in np.nonzero(F.any(1))[0]:
                y0, x0 = j // (w // 4), j % (w // 4)
                cand = [j] if U[j].any() else [j] + [int(nb[(y0 + dy) % (h // 4), (x0 + dx) % (w // 4)]) for dy, dx in N8]
                best = None
                for c in cand:
                    d = ((want[j][:, None] - C[c][None]) ** 2).sum(-1); z = d.argmin(1); e = d.min(1)[F[j]].sum()
                    if best is None or e < best[0] - 1: best = (e, c, z)
                new[j] = x[best[1]]; q[j] = np.where(F[j] | ~U[j], best[2], q[j])
            t = (q.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1).astype('<u4'); b[do:do + 6 * n] = t.tobytes() + new.astype('<u2').tobytes()
        else:
            bits = {2: 2, 3: 4, 4: 8}[fmt]; per = 8 // bits; d = np.frombuffer(bytes(b[do:do + w * h // per]), 'u1'); ix = np.stack([d >> (bits * s) & ((1 << bits) - 1) for s in range(per)], 1).reshape(h, w)
            fill, src, k = plan(P[np.minimum(ix, nc - 1)], used, rims(T, w, h)); ix = np.where(fill, ix.reshape(-1)[np.where(src < 0, 0, src)], ix).reshape(-1, per).astype(int)
            b[do:do + w * h // per] = sum(ix[:, s] << (bits * s) for s in range(per)).astype('u1').tobytes()
        done += 1; nbad += k
    if open(f, 'rb').read() != bytes(b): open(f + '.t', 'wb').write(b); os.replace(f + '.t', f)
    return os.path.basename(f)[:-4], done, tc, nbad
def safe(f):
    try: return one(f)
    except Exception as e: return os.path.basename(f)[:-4], -1, 0, repr(e)
if __name__ == '__main__':
    with Pool(int(os.environ.get('N', '6'))) as p:
        for r in p.imap_unordered(safe, sys.argv[1:]): print(*r, flush=True)
