#!/usr/bin/env python3
"""Make the DS caption font (nitro:/font/sub.fnt) from any TrueType font, LOCAL use only.
   usage: mkfont.py FONT.ttf OUT.fnt [size] [ttc-index]
   The font file is never committed or published (use an OFL font such as DejaVu Serif or Cinzel for a build you share).
   Format: 'HFNT', u8 height, u8 baseline, u8 first (32), u8 count (95), count x u8 advance,
           then per glyph advance x height bytes of coverage 0..255 (row by row)."""
import sys, struct
from PIL import Image, ImageDraw, ImageFont
path, out = sys.argv[1], sys.argv[2]
size = int(sys.argv[3]) if len(sys.argv) > 3 else 10
idx = int(sys.argv[4]) if len(sys.argv) > 4 else 0
f = ImageFont.truetype(path, size, index=idx)
H, BASE = 14, 10
adv, bmp = [], []
for c in range(32, 127):
    ch = chr(c)
    a = max(1, int(round(f.getlength(ch))))
    if c == 32: a = max(3, a)
    im = Image.new('L', (a + 4, H), 0)
    ImageDraw.Draw(im).text((1, BASE), ch, font=f, fill=255, anchor='ls')
    # keep exactly 'a' columns (1 px bearing absorbed: shift so glyph starts at x=0 or 1)
    im = im.crop((1, 0, 1 + a, H))
    adv.append(a); bmp.append(im.tobytes())
blob = b'HFNT' + struct.pack('<BBBB', H, BASE, 32, 95) + bytes(adv) + b''.join(bmp)
open(out, 'wb').write(blob)
print(out, len(blob), 'bytes; widths', min(adv), max(adv))
