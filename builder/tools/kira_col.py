#!/usr/bin/env python3
"""The game's own collision (.cld, as the 3DS port's pack holds it: .s3l) -> nitro:/col/<room>.kcl for engine/kira/col.c. GPL-3.0-or-later.
Install units (1/500 m, Y down) as s32. A street map also gets its neighbours' pieces near its box.
usage: kira_col.py <pack> <origins.json> <rooms dir> <out dir>"""
import json, os, struct, sys, glob
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
from hdk.readers import sh2pc
pack, orig, rooms, out = sys.argv[1:5]
O = {k: v for k, v in json.load(open(orig)).items() if isinstance(v, list)}
HAND = {'er01', 'ob01', 'ca04', 'ca11', 'ca12'}           # tuned by AKIRA on the mesh collision: they keep it
def s3l(r):
    p = glob.glob(os.path.join(pack, 'bg', '*', r + '.s3l'))
    if not p: return [], [], []
    d = open(p[0], 'rb').read(); m, v, nf, nw = struct.unpack_from('<4s3I', d); o = 16
    F = [struct.unpack_from('<9f', d, o + 36 * i) for i in range(nf)]; o += 36 * nf
    W = [struct.unpack_from('<6f2I', d, o + 32 * i) + (int(v >= 2),) for i in range(nw)]; o += 32 * nw; C = []
    if o + 4 <= len(d):
        n, = struct.unpack_from('<I', d, o)
        if n < 4096: C = [struct.unpack_from('<5f', d, o + 4 + 20 * i) for i in range(n)]
    return F, W, C
nr = tot = 0; os.makedirs(out, exist_ok=True); none = []
for f in sorted(os.listdir(rooms)):
    r = f[:-4]
    if not f.endswith('.hdr') or r not in O: continue
    F, W, C = s3l(r)
    if r == 'ru74': F, W, C = s3l('ru73')      # the roof on top of the last stairs: one collision file for both
    if r == 'ca11': F = F + s3l('ca10')[0] + s3l('ca14')[0]
    b = O[r]
    if sh2pc.in_grid(r) and r not in HAND:
        M = 12.0; X0, X1, Z0, Z1 = (b[3] - M) * 500, (b[4] + M) * 500, -(b[6] + M) * 500, -(b[5] - M) * 500
        hit = lambda xs, zs: min(xs) < X1 and max(xs) > X0 and min(zs) < Z1 and max(zs) > Z0
        for q, c in O.items():
            if q == r or q[:2] != r[:2] or not (sh2pc.in_grid(q) or q == 'cc61') or c[3] > b[4] + M or c[4] < b[3] - M or c[5] > b[6] + M or c[6] < b[5] - M: continue
            f2, w2, c2 = s3l(q)
            F += [t for t in f2 if hit(t[0::3], t[2::3])]; W += [w for w in w2 if hit((w[0], w[2]), (w[1], w[3]))]
            C += [k for k in c2 if hit((k[0],), (k[1],))]
    W = [w for w in W if w[6] != 2]
    if not F: none.append(r); continue
    d = struct.pack('<4s3I', b'KCL1', len(F), len(W), len(C))
    I = lambda v: [int(round(x)) for x in v]
    d += b''.join(struct.pack('<9i', *I(t)) for t in F) + b''.join(struct.pack('<7i', *I(w[:6]), w[8]) for w in W) + b''.join(struct.pack('<5i', *I(k)) for k in C)
    open(os.path.join(out, r + ('.kcp' if r in HAND else '.kcl')), 'wb').write(d); nr += 1; tot += len(d)
print('collision: %d rooms, %d KB; rooms without floors in the .cld (mesh collision stays): %s' % (nr, tot // 1024, ' '.join(none)))
