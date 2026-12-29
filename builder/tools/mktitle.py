#!/usr/bin/env python3
"""The title screen, the new-game lists and GAME OVER as DS stills (.pic, 256x192, 255 colours), from the user's own install (data/pic/etc: start00, start01,
gameover1, savebg1; which piece is what: the open 3DS port's ui.py). usage: mktitle.py <data dir> <sh23ds tools/sh2conv dir> <out dir>. GPL-3.0-or-later. Local only."""
import sys, os, struct
import numpy as np
from PIL import Image
D, T, O = sys.argv[1:4]; sys.path.insert(0, T)
from ui import load_tex
G = D + '/pic/etc/'; os.makedirs(O, exist_ok=True)
def save(im, n):
    q = im.convert('RGB').quantize(colors=255, method=Image.MEDIANCUT, dither=Image.NONE); p = (q.getpalette() + [0] * 765)[:765]
    c = [0] + [((p[i * 3] + 4 if p[i * 3] < 252 else 255) >> 3) | ((p[i * 3 + 1] + 4 if p[i * 3 + 1] < 252 else 255) >> 3) << 5 | ((p[i * 3 + 2] + 4 if p[i * 3 + 2] < 252 else 255) >> 3) << 10 for i in range(255)]
    open(O + '/' + n + '.pic', 'wb').write(b'HPIC' + struct.pack('<HH', 256, 192) + struct.pack('<256H', *c) + bytes(v + 1 for v in q.tobytes())); im.convert('RGB').save(O + '/' + n + '_preview.png')
bg = load_tex(G + 'start00.tex').convert('RGB').resize((256, 192), Image.LANCZOS); S = load_tex(G + 'start01.tex').convert('RGBA'); oval = S.crop((190, 418, 388, 446))
def lab(cx, cy, w=160, h=28): return S.crop((cx - w // 2, cy - h // 2, cx + w // 2, cy + h // 2))
def put(im, l, cx, cy, k, a):
    l = l.resize((int(l.width * k), int(l.height * k)), Image.LANCZOS); x = np.asarray(l).copy(); x[..., 3] = (x[..., 3] * a).astype('uint8'); im.alpha_composite(Image.fromarray(x), (cx - l.width // 2, cy - l.height // 2))
def screen(n, head, rows, sel, y0, dy, k, off=()):
    im = bg.convert('RGBA')
    if head: put(im, head, 128, 112, .8, .9)
    for i, l in enumerate(rows):
        y = y0 + dy * i
        if i == sel: put(im, oval, 128, y, min(1.15, (l.width * k + 60) / 198), .95)
        put(im, l, 128, y, k, 1 if i == sel else .22 if i in off else .38)
    save(im, n)
new, cont = lab(96, 176), lab(96, 144); M = [new, cont]
screen('menu_t0', None, M, 0, 126, 26, 1); screen('menu_t1', None, M, 1, 126, 26, 1)
A = [lab(288, y) for y in (144, 176, 208, 240)]; R = [lab(288, y) for y in (304, 336, 368)]
for i in range(4): screen('menu_a%d' % i, lab(288, 112), A, i, 131, 16, .75)
for i in range(3): screen('menu_r%d' % i, lab(288, 272), R, i, 133, 18, .8)
C = [S.crop((4, y - 13, 370, y + 13)) for y in (464, 496)]
for i in range(2): screen('menu_s%d' % i, new, C, i, 138, 24, .66)
g = load_tex(G + 'gameover1.tex').convert('RGBA').crop((0, 0, 160, 48)); im = Image.new('RGBA', (256, 192), (0, 0, 0, 255)); im.alpha_composite(g.resize((200, 60), Image.LANCZOS), (28, 66)); save(im, 'gameover')
save(load_tex(G + 'savebg1.tex').convert('RGB').resize((256, 192), Image.LANCZOS), 'savebg')
