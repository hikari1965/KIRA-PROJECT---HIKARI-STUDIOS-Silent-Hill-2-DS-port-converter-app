#!/usr/bin/env python3
"""mkicon.py frame.png x y size out.png [preview.png]: square crop of a picture from the user's own install -> DS banner icon (32x32, 16 colours).
Colour 0 is the DS's transparent one: it is kept unused, so the icon stays solid."""
import sys
import numpy as np
from PIL import Image, ImageEnhance, ImageFilter
im = Image.open(sys.argv[1]).convert('RGB'); x, y, s = map(int, sys.argv[2:5]); im = im.crop((x, y, x + s, y + s))
a = np.asarray(im).astype(float); lo, hi = np.percentile(a, 2), a.max(); a = np.clip((a - lo) / (hi - lo), 0, 1) ** .58 * 245
im = Image.fromarray(a.astype('u1')).resize((32, 32), Image.LANCZOS); im = ImageEnhance.Color(im).enhance(1.5).filter(ImageFilter.UnsharpMask(1, 60, 0))
q = im.quantize(15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE); p = q.getpalette()[:45]
o = Image.fromarray(np.asarray(q) + 1); o = o.convert('P'); o.putpalette([255, 0, 255] + p + [0] * (768 - 48)); o.save(sys.argv[5], bits=4)
if len(sys.argv) > 6: o.convert('RGB').resize((320, 320), Image.NEAREST).save(sys.argv[6])
