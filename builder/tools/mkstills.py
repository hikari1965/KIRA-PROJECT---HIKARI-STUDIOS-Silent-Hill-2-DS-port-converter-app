#!/usr/bin/env python3
"""All stills and puzzle sprite sheets of the user's OWN install as DS files (local only): pic/<dir>_<name>.pic (256x192, 255 colours),
sheet/<dir>_<name>.hss ('HSS1', u16 w, h, 256 x u16 palette (bit 15 = opaque), 8-bit pixels). Decoders: sh23ds tools/sh2conv/pics.py.
usage: mkstills.py <install data> <out dir>"""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.environ.get('SH2CONV') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sh2conv'))
from PIL import Image
import pics
data, out = sys.argv[1:3]; os.makedirs(out + '/pic', exist_ok=True); os.makedirs(out + '/sheet', exist_ok=True)
def p555(pal, a=0): return [((pal[i*3] >> 3) | ((pal[i*3+1] >> 3) << 5) | ((pal[i*3+2] >> 3) << 10)) | a for i in range(len(pal) // 3)]
def save(img, path):
    q = img.convert('RGB').resize((256, 192), Image.LANCZOS).quantize(colors=255, dither=Image.FLOYDSTEINBERG)
    pal = p555((q.getpalette() + [0] * 765)[:765]); px = bytes(v + 1 for v in q.tobytes())
    open(path, 'wb').write(b'HPIC' + struct.pack('<HH', 256, 192) + struct.pack('<256H', 0, *pal) + px)
n = 0
for d in ('add', 'apt', 'dls', 'etc', 'hsp', 'htl', 'item', 'map', 'out', 'ufo'):
    for f in sorted(os.listdir(os.path.join(data, 'pic', d))):
        if not f.endswith('.tex') or f.startswith(('konami', 'splash')): continue
        try: save(pics.load_still(os.path.join(data, 'pic', d, f)), '%s/pic/%s_%s.pic' % (out, d, f[:-4])); n += 1
        except Exception as e: print('skip', d, f, e)
for s in pics.SHEETS:
    im = pics.load_still(os.path.join(data, 'pic', s + '.tex')).convert('RGBA'); w, h = im.size
    q = im.convert('RGB').quantize(colors=255); al = np.asarray(im)[:, :, 3]
    if al.max() < 128: al = al * (255 // max(1, al.max()))
    px = np.where(al < 100, 0, np.frombuffer(q.tobytes(), np.uint8).reshape(h, w).astype(int) + 1).astype(np.uint8)
    pal = p555((q.getpalette() + [0] * 765)[:765], 0x8000)
    open('%s/sheet/%s.hss' % (out, s.replace('/', '_')), 'wb').write(b'HSS1' + struct.pack('<HH', w, h) + struct.pack('<256H', 0, *pal) + px.tobytes()); print(s, w, h, al.max())
print('stills', n)
