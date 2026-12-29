#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: effect pictures of the PC install (data/pic/effect: blood, fire, smoke, the light on the lake) -> fx.bin.
GPL-3.0-or-later. Which file is which, and what part is used: the open 3DS port (tools/sh2conv/ui.py, roomfx.c, blood.c).
usage: mkfx.py <install data dir> <sh23ds tools/sh2conv dir> <out fx.bin> [preview.png]
fx.bin: 'HFX1', then 5 x { u16 w, h; u8 fmt (1 A3I5, 6 A5I3); u8 0; u16 colours; u32 texels, u32 palette }, data. Order: blood, fire, smoke, flare, moth (2 x 2 wing beats)."""
import os, struct, sys
import numpy as np
from PIL import Image
data, conv, out = sys.argv[1:4]; sys.path.insert(0, conv)
from ui import load_tex
E = os.path.join(data, 'pic', 'effect')
def rgba(n): return np.asarray(load_tex(os.path.join(E, n)).convert('RGBA')).astype(float)
def fit(a, w, h):                                      # colours weighted by opacity
    al = a[..., 3:] / 255; p = np.concatenate([a[..., :3] * al, a[..., 3:]], 2)
    t = np.stack([np.asarray(Image.fromarray(p[..., c].astype(np.float32)).resize((w, h), Image.BOX)) for c in range(4)], -1); b = t[..., 3:] / 255
    return np.concatenate([np.where(b > .004, t[..., :3] / np.maximum(b, .004), 0).clip(0, 255), t[..., 3:]], 2)
def enc(a, fmt):
    h, w = a.shape[:2]; n = 32 if fmt == 1 else 8; al = a[..., 3] / 255; op = al > .03; f = a[..., :3][op] if op.any() else np.zeros((1, 3))
    q = Image.fromarray(f.reshape(1, -1, 3).astype(np.uint8)).quantize(n, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE); pal = np.array((q.getpalette() + [0] * 96)[:n * 3], int).reshape(n, 3) >> 3
    ix = np.zeros((h, w), int); ix[op] = np.asarray(q).reshape(-1) if op.any() else 0
    d = ix | np.round(al * 7).astype(int) << 5 if fmt == 1 else ix | np.round(al * 31).astype(int) << 3
    return w, h, fmt, d.astype(np.uint8).tobytes(), (pal[:, 0] | pal[:, 1] << 5 | pal[:, 2] << 10).astype('<u2').tobytes()
bl = rgba('bloodtex0.tbn2'); top = fit(bl[:bl.shape[0] // 2], 128, 64); y, x = np.mgrid[0:64, 0:64]; r = np.hypot(x - 31.5, y - 31.5) / 31.5
blob = np.zeros((64, 128, 4)); blob[:, :64, 3] = np.clip((1 - r) * 3.2, 0, 1) * 255; sheet = np.concatenate([top, blob]); sheet[..., :3] = 255      # white: the engine tints it; the round blob is made, as the game makes its own
fi = fit(rgba('fire01.tbn2'), 128, 128); fi[..., :3] = np.clip(fi[..., :3] * 2, 0, 255)                                                        # the game doubles the colour
s = rgba('playable0.tbn2'); sm = fit(s[s.shape[0] // 2:, s.shape[1] // 2:], 64, 64); sm[..., :3] = np.clip(sm[..., :3] * 2, 0, 255)
fl = fit(rgba('flear.tbn2'), 32, 32); mo = fit(rgba('fly1.tbn2'), 64, 64); T = [enc(sheet, 6), enc(fi, 1), enc(sm, 6), enc(fl, 6), enc(mo, 1)]
off = 4 + 16 * len(T); hd = b''; body = b''
for w, h, f, d, p in T: hd += struct.pack('<HHBBHII', w, h, f, 0, len(p) // 2, off + len(body), off + len(body) + len(d)); body += d + p
open(out, 'wb').write(b'HFX1' + hd + body); print('fx.bin', 4 + len(hd) + len(body), 'bytes')
if len(sys.argv) > 4:
    o = Image.new('RGB', (520, 260), (70, 70, 90)); X = 0
    for a in (sheet, fi, sm, fl, mo): im = Image.fromarray(a.clip(0, 255).astype('u1'), 'RGBA'); o.paste(im, (X, 0), im); X += im.width + 4
    o.resize((1040, 520)).save(sys.argv[4])
