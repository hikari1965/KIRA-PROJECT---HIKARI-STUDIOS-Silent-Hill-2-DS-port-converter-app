#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: the safe's dial large on the touch screen, from the user's own pictures (nothing drawn new). GPL-3.0-or-later.
usage: mkdial.py <install pic dir> <stills out dir>    Z here = DIAL_Z in engine/kira/prog_int.h"""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
from PIL import Image
from hdk.readers.sh2pc import decode_dxt
B, O = sys.argv[1:3]; Z = 2.9
def tex(n, s): return Image.fromarray(decode_dxt(open('%s/apt/%s.tex' % (B, n), 'rb').read()[0x50:], s, s, 3)).convert('RGBA')
def light(im, g): a = np.asarray(im.convert('RGB'), float) / 255; return Image.fromarray((np.clip(a ** (1 / g) * 1.05, 0, 1) * 255).astype('u1'))
w = 512 / Z / 2; cx, cy = 241.5, 251.25
door = light(tex('p_safe_close', 512).convert('RGB').resize((256, 192), Image.LANCZOS, box=(cx - w, cy - w, cx + w, cy + w)), 1.25)
dial = tex('p_safe_close2', 128); al = np.asarray(dial)[..., 3] >= 128; face = light(dial, 1.45)
def quant(im, n, mask=None):                       # (palette n x 3, index picture 0..n-1)
    px = np.asarray(im).reshape(-1, 3) if mask is None else np.asarray(im)[mask]
    q = Image.fromarray(px.reshape(1, -1, 3)).quantize(colors=n, dither=0); return np.array(q.getpalette()[:n * 3]).reshape(-1, 3), np.asarray(q).reshape(-1)
def rgb(p): return [int(r) >> 3 | int(g) >> 3 << 5 | int(b) >> 3 << 10 for r, g, b in p]
pd, id_ = quant(door, 190); pf, if_ = quant(face, 64, al); pd = np.vstack([pd, np.zeros((190 - len(pd), 3), int)]); pf = np.vstack([pf, np.zeros((64 - len(pf), 3), int)])
pal = [0] + rgb(pd) + rgb(pf) + [0x7FFF]           # the dial's colours stand in the door's palette, so none is lost
open(O + '/pic/apt_p_safe_close.pic', 'wb').write(b'HPIC' + struct.pack('<HH', 256, 192) + struct.pack('<256H', *pal) + (id_ + 1).astype('u1').tobytes())
px = np.zeros((128, 128), 'u1'); px[al] = if_ + 1
open(O + '/sheet/apt_p_safe_dial.hss', 'wb').write(b'HSS1' + struct.pack('<HH', 128, 128) + struct.pack('<256H', *([0] + [c | 0x8000 for c in rgb(pf)] + [0] * 191)) + px.tobytes())
