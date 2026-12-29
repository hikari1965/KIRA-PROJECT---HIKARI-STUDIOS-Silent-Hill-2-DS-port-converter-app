#!/usr/bin/env python3
"""The main menu for two screens, from the user's own install (data/pic/etc start00, start01): the logo for the upper screen (title.lgo: 4-bit tiles) and one
picture per page for the touch screen (menu_*.mnu). Each row of a page has colours of its own, two sets (chosen / not chosen), so moving the cursor only changes
colours. usage: mkmenu.py <data dir> <sh23ds tools/sh2conv dir> <out dir> <sub.fnt>. GPL-3.0-or-later. Local only."""
import sys, os, struct
import numpy as np
from PIL import Image
D, T, O = sys.argv[1:4]; sys.path.insert(0, T)
from ui import load_tex
G = D + '/pic/etc/'; os.makedirs(O, exist_ok=True); S = load_tex(G + 'start01.tex').convert('RGBA'); oval = S.crop((190, 418, 388, 446))
def lab(cx, cy, w=160, h=28): return S.crop((cx - w // 2, cy - h // 2, cx + w // 2, cy + h // 2))
def put(im, l, cx, cy, k, a):
    l = l.resize((int(l.width * k), int(l.height * k)), Image.LANCZOS); x = np.asarray(l).copy(); x[..., 3] = (x[..., 3] * a).astype('uint8'); im.alpha_composite(Image.fromarray(x), (cx - l.width // 2, cy - l.height // 2))
def c555(v): r, g, b = [min(31, (int(q) + 4) >> 3) for q in v]; return r | g << 5 | b << 10
def kmeans(p, k, it=25):
    u, w = np.unique(p, axis=0, return_counts=True); u = u.astype(float)
    if len(u) <= k: return u
    c = [u[np.argmax(w)]]; d = ((u - c[0]) ** 2).sum(1)
    for _ in range(k - 1): c.append(u[np.argmax(d * np.sqrt(w))]); d = np.minimum(d, ((u - c[-1]) ** 2).sum(1))
    c = np.array(c)
    for _ in range(it):
        a = ((u[:, None] - c[None]) ** 2).sum(2).argmin(1)
        for i in range(k):
            m = a == i
            if m.any(): c[i] = (u[m] * w[m, None]).sum(0) / w[m].sum()
    return c
F = open(sys.argv[4], 'rb').read()                                       # the caption font (tools/mkfont.py), for the word Back
def word(a, t, x, y, lv=200):
    h, first, n = F[4], F[6], F[7]; adv = F[8:8 + n]; at = [8 + n + sum(adv[:i]) * h for i in range(n)]
    for ch in t:
        i = ord(ch) - first; g = np.frombuffer(F, 'uint8', adv[i] * h, at[i]).reshape(h, adv[i]) / 255 * lv; q = a[y:y + h, x:x + adv[i]]; q[:] = np.maximum(q, g[..., None]); x += adv[i]
def page(n, head, rows, y0, dy, k, hy=22):
    def draw(sel):
        im = Image.new('RGBA', (256, 192), (0, 0, 0, 255))
        if head: put(im, head, 128, hy, 1, .9)
        for i, l in enumerate(rows):
            y = y0 + dy * i
            if sel: o = oval.resize((oval.width, int(28 * min(1.3, dy / 28))), Image.LANCZOS); put(im, o, 128, y, min(1.2, (l.width * k + 60) / 198), .95)
            put(im, l, 128, y, k, 1 if sel else .6)
        a = np.asarray(im.convert('RGB')).astype(float).copy()
        if head: word(a, 'Back', 10, 174)
        return a
    a, b = draw(True), draw(False); ix = np.zeros((192, 256), 'uint8'); pal = np.zeros((2, 256, 3)); top = y0 - dy // 2
    h = b[:top].reshape(-1, 3); c = kmeans(np.concatenate([h, np.repeat(np.linspace(0, 200, 8)[:, None], 3, 1)]), 23); ix[:top] = (1 + ((h[:, None] - c[None]) ** 2).sum(2).argmin(1)).reshape(top, 256); pal[:, 1:1 + len(c)] = c
    for i in range(len(rows)):
        s = slice(top + i * dy, min(192, top + i * dy + dy)); p = np.concatenate([a[s].reshape(-1, 3), b[s].reshape(-1, 3)], 1); c = kmeans(p, 57); f = 24 + i * 57
        ix[s] = (f + ((p[:, None] - c[None]) ** 2).sum(2).argmin(1)).reshape(-1, 256); pal[0, f:f + len(c)] = c[:, :3]; pal[1, f:f + len(c)] = c[:, 3:]
    e = top + dy * len(rows)
    if e < 192:
        h = b[e:].reshape(-1, 3); c0 = pal[1, 1:24]; ix[e:] = (1 + ((h[:, None] - c0[None]) ** 2).sum(2).argmin(1)).reshape(-1, 256)
    raw = b'HMNU' + struct.pack('<4H', len(rows), top, dy, 57) + b''.join(struct.pack('<256H', *[c555(v) for v in pal[q]]) for q in (0, 1)) + ix.tobytes()
    open(O + '/' + n + '.mnu', 'wb').write(raw); q = pal[1][ix].copy(); s = slice(top + dy, top + 2 * dy); q[s] = pal[0][ix][s]; Image.fromarray(q.clip(0, 255).astype('uint8')).save(O + '/' + n + '_mnu_preview.png')
new, cont = lab(96, 176), lab(96, 144)
page('menu_t', None, [new, cont], 68, 56, 1.35)
page('menu_a', lab(288, 112), [lab(288, y) for y in (144, 176, 208, 240)], 50, 32, 1.1, 16)
page('menu_r', lab(288, 272), [lab(288, y) for y in (304, 336, 368)], 62, 38, 1.15, 20)
page('menu_s', new, [S.crop((4, y - 13, 370, y + 13)) for y in (464, 496)], 74, 50, .68, 24)
# the logo: 32 x 24 tiles, 4 bits; two palettes: 0 black to red, 1 black to white
im = np.asarray(load_tex(G + 'start00.tex').convert('RGB').resize((256, 192), Image.LANCZOS)).astype(int); tiles = [bytes(32)]; mp = []; seen = {tiles[0]: 0}
for ty in range(24):
    for tx in range(32):
        t = im[ty * 8:ty * 8 + 8, tx * 8:tx * 8 + 8]; white = t[..., 1].max() > 90; v = np.clip((t[..., 1 if white else 0] * 15 / (255 if white else 212) + .5).astype(int), 0, 15)
        r = v.reshape(-1); b = bytes(r[i] | r[i + 1] << 4 for i in range(0, 64, 2))
        if b not in seen: seen[b] = len(tiles); tiles.append(b)
        mp.append(seen[b] | (0x8000 if white and seen[b] else 0))
print('logo tiles', len(tiles)); assert len(tiles) <= 512
pal = [c555((212 * i / 15, 0, 0)) for i in range(16)] + [c555((255 * i / 15,) * 3) for i in range(16)]
open(O + '/title.lgo', 'wb').write(b'HLGO' + struct.pack('<I', len(tiles)) + struct.pack('<32H', *pal) + struct.pack('<768H', *mp) + b''.join(tiles))
