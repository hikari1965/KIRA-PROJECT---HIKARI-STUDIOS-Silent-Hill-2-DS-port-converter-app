"""trigrid.py : which triangles can touch a box? Buckets of 2 x 2 m on the ground plan, instead of looking at every triangle of a street for each polygon.
pick() returns a sorted list that holds every triangle whose box touches the asked box (and some more): the caller tests those exactly. GPL-3.0-or-later"""
import numpy as np
class Grid:
    def __init__(s, lo, hi, cell=2.0, big=64):
        s.c = cell; s.n = len(lo); a = np.floor(lo[:, [0, 2]] / cell).astype(np.int64); b = np.floor(hi[:, [0, 2]] / cell).astype(np.int64); m = (b - a + 1); k = m[:, 0] * m[:, 1]; s.big = np.flatnonzero(k > big); D = {}
        for i in np.flatnonzero(k <= big).tolist():
            for x in range(a[i, 0], b[i, 0] + 1):
                for z in range(a[i, 1], b[i, 1] + 1): D.setdefault((x, z), []).append(i)
        s.D = {q: np.array(v) for q, v in D.items()}
    def pick(s, lo, hi):
        x0, z0, x1, z1 = (int(np.floor(v / s.c)) for v in (lo[0], lo[2], hi[0], hi[2]))
        if (x1 - x0 + 1) * (z1 - z0 + 1) > 900: return np.arange(s.n)
        L = [s.D[q] for q in ((x, z) for x in range(x0, x1 + 1) for z in range(z0, z1 + 1)) if q in s.D]; return np.unique(np.concatenate([s.big] + L)).astype(int)
