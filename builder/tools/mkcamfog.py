#!/usr/bin/env python3
"""mkcamfog.py <game data> <sh23ds pack> <nitrofs>: the camera roads of every area (cam/<area>.cam), the fog of every room (events/env.txt) and
the drifting fog sheet (pic/fogsheet.bin, 128x128, 16 levels) from the user's own install. HIKARI DEMAKE KIT, GPL-3.0."""
import sys, os, glob, struct
import numpy as np
from PIL import Image
D, P, N = sys.argv[1:4]
for d in ('cam', 'events', 'pic'): os.makedirs(os.path.join(N, d), exist_ok=True)
tot = 0
for a in sorted(os.listdir(D + '/bg')):
    fs = sorted(glob.glob('%s/bg/%s/*.cam' % (D, a)), key=lambda f: (not f.endswith('GB.cam'), f)); o = b''; end = None
    for f in fs:
        b = open(f, 'rb').read()
        for i in range(0, len(b) - 127, 128):
            r = b[i:i + 128]
            if struct.unpack_from('<i', r, 0x44)[0] & 1: end = r; break
            o += r
    if o and end: open('%s/cam/%s.cam' % (N, a), 'wb').write(o + end); tot += len(o) // 128
rows = [l.split() for l in open(P + '/lighting.txt') if l.strip() and l[0] != '#']; day = {r[0]: float(r[5]) for r in rows if r[1] == '-'}
# the drifting sheet: the open-air areas by day (0x4876c0 runs for map groups 0..5); a lighter one where the fog layer only has sprites
with open(N + '/events/env.txt', 'w') as f:
    for r in sorted(rows, key=lambda r: r[0]):
        if r[0][0] == '@': continue
        c = [int(float(x)) for x in r[17:20]]; am = 100 if r[1] != 'night' else 34
        sheet = 0 if r[1] == 'night' else {'ca': 5, 'cb': 5, 'cc': 5, 'cd': 5}.get(r[0][:2], 0)
        f.write('%s %s %d %d %d %d %d %d %d %s %d %d\n' % (r[0], r[1], *c, *[int(float(x)) for x in r[20:24]], r[4], am, sheet))
sys.path.insert(0, os.environ.get('SH2CONV') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sh2conv')); from ui import load_tex
im = load_tex(D + '/etc/effect/fog.tex'); a = np.asarray(im.convert('RGBA'), float); v = a[..., 3] * a[..., :3].mean(2) / 255
v = np.asarray(Image.fromarray(v.astype('uint8')).resize((128, 128), Image.BOX), float); 
# seamless: towards the edges the picture fades into itself shifted by half its size, so what meets at the wrap was neighbours before
for ax in (0, 1):
    d = np.minimum(np.arange(128), 127 - np.arange(128)) / 40; w = np.clip(d, 0, 1); w = w * w * (3 - 2 * w); w = w[:, None] if ax == 0 else w[None]
    m = v.mean(); r = np.roll(v, 64, ax); v = m + ((v - m) * w + (r - m) * (1 - w)) / np.sqrt(w * w + (1 - w) ** 2)
for _ in range(7):                                         # soft: it is shown twice its size and has only some ten steps on the screen
    for ax in (0, 1): v = (np.roll(v, 1, ax) + 2 * v + np.roll(v, -1, ax)) / 4
lo, hi = np.percentile(v, 1), np.percentile(v, 99); g = np.random.default_rng(1).random((128, 128)); g = g - (np.roll(g, 1, 0) + np.roll(g, -1, 0) + np.roll(g, 1, 1) + np.roll(g, -1, 1)) / 4      # grain as large as one colour step of a 5-bit mixer (DeSmuME): no contour lines on the console (6 bits) or in emulators
q = np.clip((v - lo) / (hi - lo) * 11 + 2 + .5 + g * 3.2, 0, 15).astype('uint8'); open(N + '/pic/fogsheet.bin', 'wb').write(q.tobytes())
print('cameras %d, rooms %d, fog sheet %.0f..%.0f mean level %.1f' % (tot, len(rows), lo, hi, q.mean()))
