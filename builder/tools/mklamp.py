#!/usr/bin/env python3
"""mklamp.py <install data> <out lamp.bin>: the flashlight on James' chest (pose 21 of lll_jms, two pieces on bone 3) for engine/kira/lamp.c, local only.
u16 triangles of the case, u16 of the lens; per triangle u16 colour, 3 x (s16 x, y, z) metres x 4096 in the bone's space. GPL-3.0-or-later."""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
import numpy as np, hdkchar_sh2 as H
G, out = sys.argv[1:3]; m = H.load_model(G + '/chr/jms/lll_jms.mdl'); pose = H.HAND_POSES[('lll_jms', len(m['prims']))]; parts = []
for i, p in enumerate(m['prims']):
    if pose.get(i) != 21: continue
    ci = H.prim_container(m, p); T = []
    for t in H.strips(m['idx'], p):
        P = np.array([m['pos'][v] for v in t]) * [1, -1, -1] / H.UNITS_PER_M; uv = np.array([m['uv'][v] for v in t])
        c = np.mean([H.sample(m, ci, uv.T @ w) for w in np.random.default_rng(1).dirichlet([1, 1, 1], 40)], 0)[:3]; T.append((P, c))
    parts.append(T)
parts.sort(key=len, reverse=True); mid = np.mean([P for T in parts for P, _ in T], (0, 1))      # the case has more triangles than the lens
b = struct.pack('<2H', len(parts[0]), len(parts[1]))
for T in parts:
    for P, c in T: b += struct.pack('<H9h', int(c[0]) >> 3 | int(c[1]) >> 3 << 5 | int(c[2]) >> 3 << 10, *np.round(((P - mid) * 1.25 + mid) * 4096).astype(int).ravel())      # a quarter larger: two pixels wide otherwise
open(out, 'wb').write(b); print('case %d, lens %d triangles, middle %s m, colours %s' % (len(parts[0]), len(parts[1]), mid.round(3), [np.mean([c for _, c in T], 0).astype(int).tolist() for T in parts]))
