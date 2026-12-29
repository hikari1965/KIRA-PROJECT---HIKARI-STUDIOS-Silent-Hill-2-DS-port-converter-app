"""Collision from render geometry (game-agnostic; no game collision files needed).

The room is cut into square cells (default 0.25 m). Each cell keeps:
  floors: heights of up-facing surfaces (normal.y > 0.6), merged within 0.15 m
  walls:  vertical spans [lo, hi] of steep surfaces (|normal.y| < 0.5), merged
The engine walks on the highest floor at most STEP above the feet and is blocked by a wall span
that overlaps [floor + 0.25, floor + 1.6].
"""
import numpy as np


def _samples(tri, spacing):
    a, b, c = tri
    m = max(np.linalg.norm(b - a), np.linalg.norm(c - a), np.linalg.norm(c - b))
    s = int(min(200, max(1, np.ceil(m / spacing))))
    i, j = np.meshgrid(np.arange(s + 1), np.arange(s + 1), indexing='ij')
    keep = (i + j) <= s
    u, v = i[keep] / s, j[keep] / s
    return a + u[:, None] * (b - a) + v[:, None] * (c - a)


def build(P, up_sign, cell=0.25, spacing=0.1):
    """P (T,3,3) metres room-local. up_sign: +1 if up-facing floors have +y normals with this winding."""
    lo = P.reshape(-1, 3).min(0)
    hi = P.reshape(-1, 3).max(0)
    x0, z0 = lo[0] - cell, lo[2] - cell
    nx = int(np.ceil((hi[0] - x0) / cell)) + 2
    nz = int(np.ceil((hi[2] - z0) / cell)) + 2
    floors = [[] for _ in range(nx * nz)]
    walls = [[] for _ in range(nx * nz)]
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    ln = np.linalg.norm(n, axis=1)
    ok = ln > 1e-9
    ny = np.zeros(len(P))
    ny[ok] = n[ok, 1] / ln[ok] * up_sign
    for t in np.nonzero(ok)[0]:
        kind = 'f' if ny[t] > 0.6 else ('w' if abs(ny[t]) < 0.5 else None)
        if kind is None:
            continue
        pts = _samples(P[t], spacing)
        cx = ((pts[:, 0] - x0) / cell).astype(int)
        cz = ((pts[:, 2] - z0) / cell).astype(int)
        ci = cz * nx + cx
        if kind == 'f':
            for c, y in zip(ci, pts[:, 1]):
                floors[c].append(y)
        else:
            order = np.argsort(ci)
            ci, ys = ci[order], pts[order, 1]
            cuts = np.nonzero(np.diff(ci))[0] + 1
            for grp_c, grp_y in zip(np.split(ci, cuts), np.split(ys, cuts)):
                walls[grp_c[0]].append((grp_y.min(), grp_y.max()))
    for i in range(nx * nz):
        if floors[i]:
            ys = sorted(floors[i])
            merged = [ys[0]]
            for y in ys[1:]:
                if y - merged[-1] < 0.15:
                    merged[-1] = y
                else:
                    merged.append(y)
            floors[i] = merged[:8]
        if walls[i]:
            sp = sorted(walls[i])
            m = [list(sp[0])]
            for a, b in sp[1:]:
                if a <= m[-1][1] + 0.05:
                    m[-1][1] = max(m[-1][1], b)
                else:
                    m.append([a, b])
            walls[i] = m[:8]
    return {'x0': x0, 'z0': z0, 'cell': cell, 'nx': nx, 'nz': nz, 'floors': floors, 'walls': walls}


def walkable(col, i, step=0.45):
    """Cells that have a floor and no wall in the body range above it."""
    out = []
    for f in col['floors'][i]:
        if not any(a < f + 1.6 and b > f + 0.25 for a, b in col['walls'][i]):
            out.append(f)
    return out
