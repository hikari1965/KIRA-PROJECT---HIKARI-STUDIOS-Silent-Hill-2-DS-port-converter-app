"""After the reduction: find source surfaces the reduced mesh no longer covers and put the source triangles back.

The reducer (simplify.py) bounds how far an outline moves per collapse, not in total, so on big maps an edge
can drift by metres: holes in the ground, posts without feet (SH2 ca15's gate). Both meshes are sampled into
a voxel set (0.2 m, one per facing direction); a source sample is covered when a reduced one of the same facing is in the
same or a touching voxel. Source triangles with enough uncovered area are added again, biggest first, up to a cap."""
import numpy as np
VOX = 0.2


def _samples(P, step):
    """points on the triangles about `step` apart -> (points, triangle index)"""
    a, e1, e2 = P[:, 0], P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]
    L = np.maximum(np.maximum(np.linalg.norm(e1, axis=1), np.linalg.norm(e2, axis=1)), np.linalg.norm(e1 - e2, axis=1))
    n = np.clip(np.ceil(L / step).astype(int), 1, 3000)
    for k in np.unique(n):
        t = np.nonzero(n == k)[0]
        i, j = np.meshgrid(np.arange(k), np.arange(k), indexing='ij')
        lo = i + j < k
        hi = i + j < k - 1
        u = np.concatenate([(i[lo] + 1 / 3) / k, (i[hi] + 2 / 3) / k])
        v = np.concatenate([(j[lo] + 1 / 3) / k, (j[hi] + 2 / 3) / k])
        m = max(1, 2000000 // len(u))
        for s in range(0, len(t), m):
            q = t[s:s + m]
            yield (a[q, None] + u[None, :, None] * e1[q, None] + v[None, :, None] * e2[q, None]).reshape(-1, 3), np.repeat(q, len(u))


def strays(src, red, step=0.25, cell=0.2, share=0.25):
    """reduced triangles that left the surface: a plain shell (same texture point everywhere) melted into sheets across the room. True = drop it;
    the repair that follows puts the source triangles back"""
    P1 = red[0]
    if not len(P1):
        return np.zeros(0, bool)
    e = np.linalg.norm(P1[:, [1, 2, 0]] - P1, axis=2).max(1)
    big = np.nonzero(e > 1.0)[0]
    if not len(big):
        return np.zeros(len(P1), bool)
    lo = src[0].reshape(-1, 3).min(0) - 2
    key = lambda g: (g[:, 0] << 40) | (g[:, 1] << 20) | g[:, 2]
    full = np.unique(np.concatenate([np.unique(key(np.floor((p - lo) / cell).astype(np.int64))) for p, _ in _samples(src[0], cell * .7)]))
    for sh in (1 << 40, 1 << 20, 1):                              # the cells next to the surface count too
        full = np.unique(np.concatenate([full - sh, full, full + sh]))
    out, tot = np.zeros(len(big)), np.zeros(len(big))
    for p, t in _samples(P1[big], step):
        k = key(np.floor((p - lo) / cell).astype(np.int64))
        near = full[np.minimum(np.searchsorted(full, k), len(full) - 1)] == k
        out += np.bincount(t[~near], minlength=len(big))
        tot += np.bincount(t, minlength=len(big))
    r = np.zeros(len(P1), bool)
    r[big[out > share * np.maximum(tot, 1)]] = True
    return r


def plain_strays(src, red, step=.12, cell=.12, share=.25):
    """the same for plain shells (no texture, or one texture point): each must stay near its OWN material's surface; a black sheet closing a window
    recess lies close enough to the shutters to pass the general check"""
    r = np.zeros(len(red[0]), bool)
    if not len(r): return r
    flat = lambda d: np.abs(d[1] - d[1][:, :1]).max((1, 2)) < 1e-4
    f0, f1 = flat(src), flat(red)
    for m in np.unique(red[3][f1]):
        a, b = f0 & (src[3] == m), np.nonzero(f1 & (red[3] == m))[0]
        if not a.any() or not len(b): continue
        lo = src[0].reshape(-1, 3).min(0) - 2; key = lambda g: (g[:, 0] << 40) | (g[:, 1] << 20) | g[:, 2]
        full = np.unique(np.concatenate([np.unique(key(np.floor((p - lo) / cell).astype(np.int64))) for p, _ in _samples(src[0][a], cell * .7)]))
        for sh in (1 << 40, 1 << 20, 1): full = np.unique(np.concatenate([full - sh, full, full + sh]))
        out, tot = np.zeros(len(b)), np.zeros(len(b))
        for p, t in _samples(red[0][b], step):
            k = key(np.floor((p - lo) / cell).astype(np.int64)); near = full[np.minimum(np.searchsorted(full, k), len(full) - 1)] == k
            out += np.bincount(t[~near], minlength=len(b)); tot += np.bincount(t, minlength=len(b))
        r[b[out > share * np.maximum(tot, 1)]] = True
    return r


def save_papers(P, UV, M, G, tex_of):
    """the red paper of a save point (25 cm, a hundred tiny triangles): the reducer melted it into the wall in a dozen rooms. -> True for its triangles"""
    r = np.zeros(len(P), bool); w = np.array([[1 / 3] * 3, [.6, .2, .2], [.2, .6, .2], [.2, .2, .6]])
    e = np.linalg.norm(P[:, [1, 2, 0]] - P, axis=2).max(1)
    for m in np.unique(M):
        k = np.nonzero((M == m) & (e < .35) & (G == 0))[0]
        a = tex_of(m) if len(k) else None
        if a is None: continue
        u = np.einsum('kij,ci->kcj', UV[k], w); c = a[np.floor(u[..., 1] * a.shape[0]).astype(int) % a.shape[0], np.floor(u[..., 0] * a.shape[1]).astype(int) % a.shape[1]].astype(int)
        r[k] = ((c[..., 0] > 90) & (c[..., 0] > 3 * c[..., 1]) & (c[..., 0] > 3 * c[..., 2])).sum(1) >= 3
    left = np.nonzero(r)[0]; out = np.zeros(len(P), bool); mid = P.mean(1)
    while len(left):
        g = left[:1]
        while True:                                               # everything red within a hand's width belongs together
            lo, hi = mid[g].min(0) - .12, mid[g].max(0) + .12; h = left[((mid[left] > lo) & (mid[left] < hi)).all(1)]
            if len(h) <= len(g): break
            g = h
        s = np.ptp(P[g].reshape(-1, 3), 0); ar = np.linalg.norm(np.cross(P[g][:, 1] - P[g][:, 0], P[g][:, 2] - P[g][:, 0]), axis=1).sum() / 2
        if len(g) >= 20 and s.max() < .42 and .02 < ar < .12: out[g] = True
        left = np.setdiff1d(left, g)
    return out


def _facing(P):
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    ax = np.abs(n).argmax(1)
    ln = np.linalg.norm(n, axis=1)
    return n / np.maximum(ln, 1e-12)[:, None], ax * 2 + (n[np.arange(len(n)), ax] < 0), ln / 2


def _keys(p, f, lo):
    g = np.floor((p - lo) / VOX).astype(np.int64) + 2
    return ((g[:, 0] << 38) | (g[:, 1] << 22) | g[:, 2] << 3) + f


def missing(P0, P1, skip=None):
    """uncovered area (m^2) of each source triangle"""
    lo = np.minimum(P0.reshape(-1, 3).min(0), P1.reshape(-1, 3).min(0))
    n1, _, _ = _facing(P1)
    have = []
    for p, t in _samples(P1, 0.12):
        for f in range(6):                          # a slanted surface counts for every direction it faces by more than 0.35
            w = n1[t, f // 2] * (1 - 2 * (f & 1)) > 0.35
            if w.any():
                have.append(np.unique(_keys(p[w], f, lo)))
        if len(have) > 60:
            have = [np.unique(np.concatenate(have))]
    have = np.unique(np.concatenate(have))
    _, f0, a0 = _facing(P0)
    bad, tot = np.zeros(len(P0)), np.zeros(len(P0))
    D = [(dx << 38) + (dy << 22) + (dz << 3) for dx in (-1, 0, 1) for dy in (-1, 0, 1) for dz in (-1, 0, 1)]
    for p, t in _samples(P0, 0.15):
        k = _keys(p, f0[t], lo)
        hit = np.zeros(len(k), bool)
        for d in D:
            q = np.nonzero(~hit)[0]
            if not len(q):
                break
            i = np.searchsorted(have, k[q] + d)
            hit[q] = have[np.minimum(i, len(have) - 1)] == k[q] + d
        tot += np.bincount(t, minlength=len(P0))
        bad += np.bincount(t[~hit], minlength=len(P0))
    out = a0 * bad / np.maximum(tot, 1)
    out[bad / np.maximum(tot, 1) < 0.25] = 0
    if skip is not None:
        out[skip] = 0
    return out


def floor_strips(P, n, P1, cell=0.08):
    """floor pulled away from the foot of a wall: strips narrower than the voxel test can see. Ground only, 0.08 m columns, a column or
    its neighbour within 0.3 m of height counts -> uncovered area (m^2) of each source triangle"""
    n1 = _facing(P1)[0]
    g0, g1 = np.nonzero(n[:, 1] > 0.6)[0], np.nonzero(n1[:, 1] > 0.6)[0]
    out = np.zeros(len(P))
    if not len(g0) or not len(g1):
        return out
    lo = np.minimum(P.reshape(-1, 3).min(0), P1.reshape(-1, 3).min(0))

    def key(p):
        a, h = np.floor((p[:, [0, 2]] - lo[[0, 2]]) / cell).astype(np.int64) + 2, np.floor((p[:, 1] - lo[1]) / 0.15).astype(np.int64) + 2
        return (a[:, 0] << 36) | (a[:, 1] << 14) | h
    have = np.unique(np.concatenate([np.unique(key(p)) for p, _ in _samples(P1[g1], cell * 0.7)]))
    bad, tot = np.zeros(len(g0)), np.zeros(len(g0))
    D = [(dx << 36) + (dz << 14) + dh for dh in (0, -1, 1, -2, 2) for dx in (0, -1, 1) for dz in (0, -1, 1)]
    for p, t in _samples(P[g0], cell):
        k = key(p)
        hit = np.zeros(len(k), bool)
        for d in D:
            q = np.nonzero(~hit)[0]
            if not len(q):
                break
            i = np.searchsorted(have, k[q] + d)
            hit[q] = have[np.minimum(i, len(have) - 1)] == k[q] + d
        tot += np.bincount(t, minlength=len(g0))
        bad += np.bincount(t[~hit], minlength=len(g0))
    f = bad / np.maximum(tot, 1)
    out[g0] = np.where(f > 0.2, f * _facing(P[g0])[2], 0)
    return out


def _one_layer(P, order, lo):
    """walk the triangles in this order and keep those not yet covered by the kept ones (stacked layers: one is enough)"""
    f = _facing(P)[1]
    pts, own = [], []
    for p, t in _samples(P[order], 0.15):
        pts.append(_keys(p, f[order][t], lo))
        own.append(t)
    pts, own = np.concatenate(pts), np.concatenate(own)
    k = np.argsort(own, kind='stable')
    pts, own = pts[k], own[k]
    cut = np.searchsorted(own, np.arange(len(order) + 1))
    D = [(dx << 38) + (dy << 22) + (dz << 3) for dx in (-1, 0, 1) for dy in (-1, 0, 1) for dz in (-1, 0, 1)]
    have, keep = set(), []
    for i, tri in enumerate(order):
        ks = pts[cut[i]:cut[i + 1]].tolist()
        # covered = the voxel itself is taken by an earlier layer (exact voxel, or the one above / below it)
        c = sum(1 for q in ks if q in have or q + D[10] in have or q + D[16] in have)
        if c < 0.7 * len(ks):
            keep.append(tri)
            have.update(ks)
    return np.array(keep, int)


def big_pieces(P, M, limit, most=20, least=.02):
    """small pieces of large triangles (a niche's dark back, a door panel, a sheet of paper): the reducer gains nothing there, but it pulled the back of an
    open box 29 cm forward, before the door in it (ap14), and dropped single panels (ap38). -> True for their triangles, largest first, at most `limit`"""
    if not len(P): return np.zeros(0, bool)
    q = np.round(P.reshape(-1, 3) * 500).astype(np.int64) @ np.array([1, 1 << 20, 1 << 40]); v = np.unique(np.column_stack([q, np.repeat(M, 3)]), axis=0, return_inverse=True)[1].reshape(-1, 3)
    l = np.arange(v.max() + 1)
    while True:                                                  # connected pieces: the smallest corner number spreads
        k = l.copy(); np.minimum.at(k, v.reshape(-1), np.repeat(l[v].min(1), 3)); k = k[k]
        if (k == l).all(): break
        l = k
    c = np.unique(l[v[:, 0]], return_inverse=True)[1].reshape(-1); n = np.bincount(c); A = np.bincount(c, np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2) / n
    o = np.argsort(-A); o = o[(n[o] <= most) & (A[o] > least)]; o = o[np.cumsum(n[o]) <= limit]; keep = np.zeros(len(n), bool); keep[o] = True
    return keep[c]


def clear_share(UV, M, alpha):
    """share of clear texels on each triangle. alpha: material -> bool picture (True = clear) or None"""
    r = np.array([[1, 1, 1], [4, 1, 1], [1, 4, 1], [1, 1, 4], [2, 2, .3], [.3, 2, 2], [2, .3, 2], [8, 1, 1], [1, 8, 1], [1, 1, 8], [4, 4, 1], [1, 4, 4], [4, 1, 4]], float)
    r /= r.sum(1, keepdims=True)
    out = np.zeros(len(UV))
    for m in np.unique(M):
        a = alpha(int(m))
        if a is None:
            continue
        k = M == m
        q = np.einsum('ij,njk->nik', r, UV[k])
        out[k] = a[np.floor(q[..., 1] * a.shape[0]).astype(int) % a.shape[0], np.floor(q[..., 0] * a.shape[1]).astype(int) % a.shape[1]].mean(1)
    return out


def repair(src, red, cap, core=None, min_area=0.004, log=lambda *a: None, thin=None):
    """src, red: (P, UV, C, M, G). -> red with the missing source surface, triangles added, area put back, area still missing.
    The missing patches are thinned to one layer and reduced on their own with a tight tolerance. Order under the cap: ground
    inside `core` (lo, hi: the map itself, not the strip of its neighbours), other ground, solid surfaces, leaves."""
    from . import simplify
    P, G = src[0], src[4]
    n, _, _ = _facing(P)
    leaf = G == 1
    if thin is None:
        m = np.maximum(missing(P, red[0]), floor_strips(P, n, red[0]))
    else:                                       # a layer of loose specks or leaves lying on the ground is no ground (SH2 ca13's gate, 2026-12-23)
        t0, t1 = thin(src), thin(red) | (red[4] == 1)
        full = red[0][~t1] if (~t1).any() else red[0]
        m = np.where(leaf, missing(P, red[0]), np.maximum(missing(P, full), floor_strips(P, n, full)))
        m[t0 & ~leaf] = 0
    ground = (n[:, 1] > 0.6) & ~leaf
    inside = np.ones(len(P), bool)
    if core is not None:
        lo, hi = core
        inside = (P[:, :, 0].min(1) < hi[0]) & (P[:, :, 0].max(1) > lo[0]) & (P[:, :, 2].min(1) < hi[2]) & (P[:, :, 2].max(1) > lo[2])
    rank = np.where(leaf, 3, np.where(ground, np.where(inside, 0, 1), 2))
    out, left_cap, back = [red], cap, 0.0
    lo0 = np.minimum(P.reshape(-1, 3).min(0), red[0].reshape(-1, 3).min(0))
    for r in range(4):
        i = np.nonzero((rank == r) & (m > (min_area if r < 2 else 0.03)))[0]
        if not len(i) or left_cap < 8:
            continue
        i = i[np.argsort(-m[i])]
        if r >= 2:
            i = i[:4 * left_cap]
        i = _one_layer(P, i, lo0)
        room = left_cap if r < 2 else left_cap // (1 if r == 2 else 4)
        part = tuple(s[i] for s in src)
        if len(i) > 40 and r < 3:
            part = simplify.simplify(*part, max(20, len(i) // 5), tol1=0.03, tol0=0.01)
        a = _facing(part[0])[2]
        if len(a) > room:
            j = np.argsort(-a)[:room]
            part, a = tuple(s[j] for s in part), a[j]
        out.append(part)
        left_cap -= len(a)
        back += float(a.sum())
        log('    repair class %d: %d source triangles -> %d (%.1f m2)' % (r, len(i), len(a), a.sum()))
    res = tuple(np.concatenate([o[k] for o in out]) for k in range(5))
    return res, len(res[0]) - len(red[0]), back, float(m.sum()) - back


# ---- repair by pictures: source and reduced room drawn from the game's own cameras (realcam.py) ------------------------------------
def _normals(P):
    return np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])


def _back(P, eye, n=None):
    return np.einsum('ij,ij->i', P[:, 0] - eye, _normals(P) if n is None else n) >= 0


def holes(P0, solid0, two0, P1, two1, views, fog, W=256, H=192, thin1=None):
    """fog = (A, B): visibility = A + B / distance. -> hole weight per source triangle, mean hole share of the picture"""
    from . import render
    per, tot = np.zeros(len(P0)), 0.0
    holes.worst = 0.0
    n0, n1 = _normals(P0), _normals(P1)
    for v in views:
        i0, _, z0 = render.raster(P0, v, W, H, skip=~solid0 | (_back(P0, v[:3], n0) & ~two0))
        i1, _, z1 = render.raster(P1, v, W, H, skip=(_back(P1, v[:3], n1) & ~two1) if thin1 is None else (_back(P1, v[:3], n1) & ~two1) | thin1)
        vis = np.clip(fog[0] + fog[1] * z0, 0, 1) * (i0 >= 0)
        d0, d1 = 1 / np.maximum(z0, 1e-6), 1 / np.maximum(z1, 1e-6)
        h = (vis > .1) & ((i1 < 0) | (d1 > d0 * 1.15 + .3))
        w = vis[h] * np.where(i1[h] < 0, 1.0, 0.5)              # nothing at all behind it is worse than a farther surface
        per += np.bincount(i0[h], w, len(P0))
        s_ = float(w.sum()) / (W * H)
        tot += s_
        if s_ > .02:                                             # a view that misses a whole wall counts for more than a speck in every view
            per += np.bincount(i0[h], w, len(P0)) * min(20, s_ * 200)
        holes.worst = max(holes.worst, s_)
    return per, tot / max(1, len(views))


def sheets(P, M, clear, area=4.0, least=.3):
    """clear: share of clear texels per triangle (one triangle says little: the sheet as a whole decides). -> triangles of large flat upright sheets with see-through pictures (chain-link fences, railings): connected, in one plane, together > area m2"""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); a = np.linalg.norm(n, axis=1) / 2; n = n / np.maximum(2 * a, 1e-9)[:, None]
    f = (clear > .08) & (np.abs(n[:, 1]) < .35)
    ids = np.flatnonzero(f); up = {int(i): int(i) for i in ids}

    def root(i):
        while up[i] != i:
            up[i] = up[up[i]]; i = up[i]
        return i
    q = np.round(P / .01).astype(np.int64); edge = {}
    for i in ids:
        for k in range(3):
            e = tuple(sorted((tuple(q[i, k]), tuple(q[i, (k + 1) % 3])))) + (int(M[i]),)
            for j in edge.setdefault(e, []):
                if abs(float(n[i] @ n[j])) > .985:
                    up[root(int(i))] = root(int(j))
            edge[e].append(int(i))
    tot, cl = {}, {}
    for i in ids: j = root(int(i)); tot[j] = tot.get(j, 0) + a[i]; cl[j] = cl.get(j, 0) + a[i] * clear[i]
    out = np.zeros(len(P), bool)
    for i in ids: j = root(int(i)); out[i] = tot[j] > area and cl[j] > least * tot[j]
    return out


def by_views(src, red, views, fog, cap, two, rounds=2, log=lambda *a: None, thin=None):
    """two: function M, G -> two-sided flags. -> red with the source triangles that close the visible holes (at most cap)"""
    from . import simplify
    if not len(views) or not len(red[0]):
        return red, 0, 0.0, 0.0
    first = None
    left, n0 = cap, len(red[0])
    for r in range(rounds + 1):
        per, share = holes(src[0], (src[4] == 0) if thin is None else (src[4] == 0) & ~thin(src), two(src[3], src[4]), red[0], two(red[3], red[4]), views, fog, thin1=None if thin is None else thin(red))
        first = share if first is None else first
        w0 = holes.worst if r == 0 else w0
        if r == rounds or left < 8 or (share < 0.0005 and holes.worst < .004):
            break
        i = np.argsort(-per)
        i = i[per[i] > max(4.0, 0.01 * min(400, len(views)))]
        if not len(i):
            break
        c = np.cumsum(per[i])
        i = i[:np.searchsorted(c, 0.985 * c[-1]) + 1]
        part = tuple(s[i[:6 * left]] for s in src)
        if len(part[0]) > 40 and r == 0:                         # a big lost patch comes back lightly reduced; what that loses again comes back whole
            part = simplify.simplify(*part, max(20, len(part[0]) // 3), tol1=0.03, tol0=0.01)
        if len(part[0]) > left:
            part = tuple(s[:left] for s in part) if r else tuple(s[np.argsort(-_facing(part[0])[2])[:left]] for s in part)
        left -= len(part[0])
        red = tuple(np.concatenate([a, b]) for a, b in zip(red, part))
    log('    by the real cameras (%d views): holes %.2f%% -> %.2f%% of the picture (worst view %.1f%% -> %.1f%%), %d triangles' % (len(views), first * 100, share * 100, w0 * 100, holes.worst * 100, len(red[0]) - n0))
    return red, len(red[0]) - n0, first, share


def by_look(src, red, views, fog, cap, two, texs, rounds=2, log=lambda *a: None, thin=None):
    """thin things in front of a wall (window blinds, a clock, what stands on a shelf) leave no hole when the reducer drops them: the wall is
    drawn instead. Both rooms are drawn with their textures; the source triangles behind clear differences of colour come back, most useful first.
    texs: material -> RGBA picture (None: plain)"""
    from . import render
    if not len(views) or not len(red[0]) or cap < 8:
        return red, 0
    W, H = 256, 192
    keys = sorted({int(m) for m in np.concatenate([src[3], red[3]])})
    pics, at = [], np.full(max(keys) + 1, -1)
    for k in keys:
        t = texs(k)
        if t is not None:
            s = max(1, max(t.shape[:2]) // 128)                  # about the size the DS gets: fine grain is no difference
            t = t[:t.shape[0] // s * s, :t.shape[1] // s * s]
            t = t.reshape(t.shape[0] // s, s, t.shape[1] // s, s, t.shape[2]).astype(np.float32).mean((1, 3)).astype(np.uint8)
            at[k] = len(pics)
            pics.append(t)

    def draw(r, v, skip):
        i, b, z = render.raster(r[0], v, W, H, skip=skip)
        c = r[2].copy(); c[at[r[3]] >= 0, :, :3] = 170               # evenly lit: in a dark room (ap38: light 10 of 255) nothing seemed to differ, and the torch showed the holes
        return i, z, render.shade(r[0], r[1], c, at[r[3]], pics, i, b, z)[0].astype(np.float32)

    def soft(a):                                                 # 3 x 3 mean: an edge moved by a pixel hardly counts
        for ax in (0, 1):
            a = (np.roll(a, 1, ax) + a + np.roll(a, -1, ax)) / 3
        return a
    views = views[np.linspace(0, len(views) - 1, min(len(views), 60)).astype(int)]
    solid0 = src[4] == 0 if thin is None else (src[4] == 0) & ~thin(src)
    first, n0, left, taken = None, len(red[0]), cap, np.zeros(len(src[0]), bool)
    two0 = two(src[3], src[4])
    base, depth, rows, z0s = [], [], [], {}
    for v in views:
        i0, z0, c0 = draw(src, v, ~solid0 | (_back(src[0], v[:3]) & ~two0))
        depth.append(z0); z0s[id(i0)] = z0
        base.append((i0, np.clip(fog[0] + fog[1] * z0, 0, 1) * (i0 >= 0), soft(c0)))
    for r in range(rounds + 1):
        per, share, two1 = np.zeros(len(src[0])), 0.0, two(red[3], red[4])
        t1 = (red[4] != 0) | (False if thin is None else thin(red))      # sheets of grime are left out on both sides (drawn solid here, every dirty wall seemed to differ: hp01)
        for v, (i0, vis, c0) in zip(views, base):
            i1, z1, c1 = draw(red, v, (_back(red[0], v[:3]) & ~two1) | t1)
            d = np.abs(soft(c1) - c0).max(2) / 255 * vis
            # the same surface at the same depth with its picture a little shifted is not missing: put back, the wall's own tiles were moved before the doors (hp01)
            same = (i0 >= 0) & (i1 >= 0) & (src[3][i0] == red[3][i1]) & (np.abs(1 / np.maximum(z0s[id(i0)], 1e-6) - 1 / np.maximum(z1, 1e-6)) < .04)
            h = (d > 0.09) & ~same
            per += np.bincount(i0[h], d[h], len(per))
            share += h.mean()
        share /= len(views)
        first = share if first is None else first
        if r == rounds or left < 8 or share < 0.004:
            break
        per[taken] = 0
        i = np.argsort(-per)
        i = i[per[i] > max(1.5, 0.02 * len(views))]
        i = i[:left if r else max(8, left * 2 // 3)]
        if not len(i):
            break
        taken[i] = True
        rows.append(i)
        left -= len(i)
        red = tuple(np.concatenate([a, b[i]]) for a, b in zip(red, src))
    if rows:
        red = _before_wall(src, red, np.concatenate(rows), n0, views, base, depth, draw, soft, two, thin, log)
        two1 = two(red[3], red[4])
        t1 = np.zeros(len(red[0]), bool) if thin is None else thin(red)
        share = sum((np.abs(soft(draw(red, v, (_back(red[0], v[:3]) & ~two1) | t1)[2]) - c0).max(2) / 255 * vis > .09).mean() for v, (i0, vis, c0) in zip(views, base)) / len(views)
    log('    by the look (%d views): different %.2f%% -> %.2f%% of the picture, %d triangles put back' % (len(views), first * 100, share * 100, len(red[0]) - n0))
    return red, len(red[0]) - n0


def _before_wall(src, red, ids, n0, views, base, depth, draw, soft, two, thin, log, most=.12):
    """the reduced wall may lie a few centimetres in front of what hangs on it (posters, signs, a clock): such a piece moves just before it. A piece
    = put-back triangles of one material that share corners and face the same way; it only stays moved where the picture got nearer to the source"""
    S, ms = src[0][ids], src[3][ids]
    n = np.cross(S[:, 1] - S[:, 0], S[:, 2] - S[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    par = list(range(len(ids)))

    def top(a):
        while par[a] != a:
            par[a] = par[par[a]]
            a = par[a]
        return a
    at = {}
    for t, tri in enumerate(np.round(S / .002).astype(np.int64).tolist()):
        for c in tri:
            for q in at.setdefault(tuple(c), []):
                if ms[q] == ms[t] and n[q] @ n[t] > .95:
                    par[top(q)] = top(t)
            at[tuple(c)].append(t)
    _, comp = np.unique([top(t) for t in range(len(ids))], return_inverse=True)
    row = np.full(len(src[0]), -1)
    row[ids] = np.arange(len(ids))
    nr = np.cross(red[0][:, 1] - red[0][:, 0], red[0][:, 2] - red[0][:, 0])
    nr /= np.maximum(np.linalg.norm(nr, axis=1, keepdims=True), 1e-12)
    two1 = two(red[3], red[4])
    t1 = (red[4] != 0) | (False if thin is None else thin(red))

    def look(r):
        need, err = [[] for _ in range(comp.max() + 1)], np.zeros(comp.max() + 1)
        for v, (i0, vis, c0), z0 in zip(views, base, depth):
            i1, z1, c1 = draw(r, v, (_back(r[0], v[:3]) & ~two1) | t1)
            h = i0 >= 0
            h[h] = row[i0[h]] >= 0
            q = row[i0[h]]
            err += np.bincount(comp[q], (np.abs(soft(c1) - c0).max(2) / 255 * vis)[h], len(err))
            j = i1[h]
            d0, d1 = 1 / np.maximum(z0[h], 1e-6), 1 / np.maximum(z1[h], 1e-6)
            off = np.abs(((S[q, 0] - v[:3]) * n[q]).sum(1)) * (d0 - d1) / np.maximum(d0, 1e-6)
            g = (j >= 0) & (j < n0) & (off > -.004) & (off < most)
            g[g] = (nr[j[g]] * n[q[g]]).sum(1) > .85
            for k in np.unique(comp[q[g]]):
                need[k].append(off[g][comp[q[g]] == k].max())
        return need, err
    need, e0 = look(red)
    up = np.array([np.quantile(x, .9) + .008 if x else 0. for x in need])
    if not (up > 0).any():
        return red

    def moved(up):
        P1 = red[0].copy()
        P1[n0:n0 + len(ids)] = S + (n * up[comp][:, None])[:, None]
        return (P1,) + tuple(red[1:])
    e1 = look(moved(up))[1]
    up[e1 > e0 * .97] = 0
    log('    %d pieces hung behind the reduced wall and moved before it (%d tried, at most %.1f cm)' % ((up > 0).sum(), sum(bool(x) for x in need), 100 * up.max()))
    return moved(up)


def decals_before(dec, red, src, log=lambda *a: None, most=.12, gap=.008, lift=0., sinks=True):
    """decals (posters, signs, stains) lie millimetres before the source wall; the reduced wall can stand centimetres further out and hide them. Each
    connected decal moves along its normal until it is just before the reduced wall, unless the source has something in front of it there too"""
    P = dec[0]
    if not len(P) or not len(red[0]):
        return dec

    def plane(Q):
        a, e1, e2 = Q[:, 0], Q[:, 1] - Q[:, 0], Q[:, 2] - Q[:, 0]
        n = np.cross(e1, e2)
        l = np.linalg.norm(n, axis=1)
        k = l > 1e-7
        return a[k], e1[k], e2[k], n[k] / l[k][:, None], Q[k].min(1) - .14, Q[k].max(1) + .14
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    B = np.array([[1, 1, 1], [6, 1, 1], [1, 6, 1], [1, 1, 6], [3, 3, 1], [1, 3, 3], [3, 1, 3]], float)
    B /= B.sum(1, keepdims=True)

    def front(tri, p, m, lo=-.012, hi=None):
        """distances along m from the points p to the faces that look the same way"""
        a, e1, e2, nn, b0, b1 = tri
        k = np.nonzero((b0 <= p.max(0)).all(1) & (b1 >= p.min(0)).all(1))[0]
        a, e1, e2, nn = a[k], e1[k], e2[k], nn[k]
        c = nn @ m
        k = c > .85
        out = np.full(len(p), -9.)
        if not k.any():
            return out
        a, e1, e2, nn, c = a[k], e1[k], e2[k], nn[k], c[k]
        t = ((a[None] - p[:, None]) * nn[None]).sum(-1) / c[None]
        near = (t > lo) & (t < (most if hi is None else hi))
        i, j = np.nonzero(near)
        q = p[i] + t[i, j][:, None] * m - a[j]
        dot = lambda x, y: (x * y).sum(-1)
        d11, d12, d22, d1, d2 = dot(e1[j], e1[j]), dot(e1[j], e2[j]), dot(e2[j], e2[j]), dot(q, e1[j]), dot(q, e2[j])
        det = np.maximum(d11 * d22 - d12 * d12, 1e-18)
        u, v = (d22 * d1 - d12 * d2) / det, (d11 * d2 - d12 * d1) / det
        k = (u > -.01) & (v > -.01) & (u + v < 1.01)
        np.maximum.at(out, i[k], t[i[k], j[k]])
        return out
    solid = red[4] == 0
    wall, orig = plane(red[0][solid]), plane(src[0][src[4] == 0])
    par = list(range(len(P)))

    def top(a):
        while par[a] != a:
            par[a] = par[par[a]]
            a = par[a]
        return a
    at = {}
    for t, tri in enumerate(np.round(P / .002).astype(np.int64).tolist()):
        for c in tri:
            for q in at.setdefault(tuple(c), []):
                if n[q] @ n[t] > .95:
                    par[top(q)] = top(t)
            at[tuple(c)].append(t)
    comp = np.array([top(t) for t in range(len(P))])
    need, sink = {}, {}
    for t in range(len(P)):
        p = B @ P[t]
        r, o = front(wall, p, n[t]), front(orig, p - lift * n[t], n[t])
        if sinks and ((o > .0045) & (o < .03)).any():          # the shadow of a poster: it lies between the wall and the poster, and the engine draws sheets some millimetres nearer: down to the wall
            w = front(orig, p - lift * n[t], n[t], -.03, .0005)      # what it lies on: 3 mm before that (the glass of a picture lies closer than 2 mm)
            sink.setdefault(comp[t], []).append(lift + ((-w[w > -.9].max() - .003) if (w > -.9).any() else 0.))
        g = (r > -.9) & (o < .0045) & (r > -gap)          # a poster 9 mm before its own shadow stays before it
        if g.any():
            need.setdefault(comp[t], []).append(float(r[g].max()) + gap)
    up = np.array([max(need.get(c, [0.])) for c in comp])
    dn = np.array([min(sink[c]) if c in sink and up[t] < .015 else 0. for t, c in enumerate(comp)])
    hid, tot = {}, {}                             # a big sheet of grime passes behind something somewhere: it only goes down if the reduced wall does not swallow it there
    for t in np.nonzero(dn > 0)[0]:
        p = B @ P[t]
        free = front(orig, p - lift * n[t], n[t]) < .0045
        r = front(wall, p - dn[t] * n[t], n[t], .0005)
        w = np.linalg.norm(np.cross(P[t][1] - P[t][0], P[t][2] - P[t][0])) / 14
        hid[comp[t]] = hid.get(comp[t], 0.) + w * (free & (r > -.9)).sum()
        tot[comp[t]] = tot.get(comp[t], 0.) + w * 7
    dn = np.array([d if d > 0 and hid[c] <= .04 * tot[c] else 0. for d, c in zip(dn, comp)])
    if (dn > 0).any():
        log('    decals: %d of %d triangles lie behind something in the original: put down on the wall' % ((dn > 0).sum(), len(P)))
        up = np.where(dn > 0, -dn, up)
    if not (np.abs(up) > .001).any():
        return dec
    log('    decals: %d of %d triangles stood behind the reduced wall, moved out by up to %.1f cm' % ((up > .001).sum(), len(P), 100 * up.max()))
    return (P + (n * up[:, None])[:, None],) + tuple(dec[1:])


def twins(T, S, tol=.05):
    """for each triangle T: does the source S hold a surface there that faces the same way / the other way? -> two masks"""
    def nrm(P):
        n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
        return n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)
    S = S[np.linalg.norm(np.cross(S[:, 1] - S[:, 0], S[:, 2] - S[:, 0]), axis=1) > 1e-7]
    a, u, v, n = S[:, 0], S[:, 1] - S[:, 0], S[:, 2] - S[:, 0], nrm(S)
    uu, uv, vv = (u * u).sum(1), (u * v).sum(1), (v * v).sum(1)
    D = np.maximum(uu * vv - uv * uv, 1e-14)
    lo, hi = S.min(1) - .1, S.max(1) + .1
    same, back = np.zeros(len(T), bool), np.zeros(len(T), bool)
    for i, (p, m) in enumerate(zip(T.mean(1), nrm(T))):
        k = np.nonzero((lo <= p).all(1) & (hi >= p).all(1))[0]
        if not len(k):
            continue
        w = p - a[k]
        wu, wv = (w * u[k]).sum(1), (w * v[k]).sum(1)
        b, g = (vv[k] * wu - uv[k] * wv) / D[k], (uu[k] * wv - uv[k] * wu) / D[k]
        f = n[k] @ m
        h = (np.abs((w * n[k]).sum(1)) < tol) & (b > -.08) & (g > -.08) & (b + g < 1.08) & (np.abs(f) > .9)
        same[i], back[i] = (f[h] > 0).any(), (f[h] < 0).any()
    return same, back


def trim_bright(src, views, texs, log=lambda *a: None, margin=0.14, bright=165):
    """daylight behind windows is a big white plane that reaches far behind the walls; every hairline seam of the walls then shows a white speck.
    Bright solid triangles are cut to the part some camera sees (plus margin); parts no camera sees go when others of the same material are seen"""
    from . import render
    P, UV, C, M, G = src
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    area = np.linalg.norm(n, axis=1) / 2
    lum = np.zeros(len(P))
    for m in np.unique(M[(G == 0) & (area > .05)]):
        k = (M == m) & (G == 0) & (area > .05)
        t = texs(int(m))
        c = C[k][:, :, :3].astype(float).mean((1, 2))
        if t is None:
            lum[k] = c
            continue
        q = UV[k].mean(1, keepdims=True) * .4 + UV[k] * .6
        lum[k] = t[np.floor(q[..., 1] * t.shape[0]).astype(int) % t.shape[0], np.floor(q[..., 0] * t.shape[1]).astype(int) % t.shape[1], :3].astype(float).mean((1, 2)) * c / 255
    b = lum > bright
    if not b.any() or not len(views) or b.mean() > .2:
        return src
    lo, hi = np.full((len(P), 3), 1e9), np.full((len(P), 3), -1e9)
    for v in views:
        i, bb, _ = render.raster(P, v, 256, 192, skip=(np.einsum('ij,ij->i', P[:, 0] - v[:3], n) >= 0) | (G != 0))
        h = (i >= 0) & b[np.maximum(i, 0)]
        nb = sum(np.roll(np.roll(h, y, 0), x, 1).astype(int) for y in (-1, 0, 1) for x in (-1, 0, 1))
        h &= nb >= 7                                  # an opening, not a glimpse through a seam: those must not count, they are what this step removes
        t = i[h]
        x = bb[h][:, :1] * P[t, 0] + bb[h][:, 1:2] * P[t, 1] + (1 - bb[h].sum(1))[:, None] * P[t, 2]
        np.minimum.at(lo, t, x)
        np.maximum.at(hi, t, x)
    seen = lo[:, 0] < 1e8
    some = np.isin(M, np.unique(M[b & seen]))
    keep, out = np.ones(len(P), bool), []
    cut = gone = 0
    for t in np.nonzero(b & some)[0]:
        if not seen[t]:
            keep[t] = False
            gone += 1
            continue
        a, z = lo[t] - margin, hi[t] + margin
        if (P[t] >= a).all() and (P[t] <= z).all():
            continue
        poly = [np.concatenate([P[t, i], UV[t, i], C[t, i].astype(float)]) for i in range(3)]
        for ax in range(3):
            for lim, sg in ((a[ax], 1), (z[ax], -1)):
                o = []
                for i, p in enumerate(poly):
                    q = poly[(i + 1) % len(poly)]
                    dp, dq = (p[ax] - lim) * sg, (q[ax] - lim) * sg
                    if dp >= 0:
                        o.append(p)
                    if (dp >= 0) != (dq >= 0):
                        o.append(p + (q - p) * (dp / (dp - dq)))
                poly = o
                if not poly:
                    break
            if not poly:
                break
        keep[t] = False
        cut += 1
        for i in range(1, len(poly) - 1):
            out.append((np.stack([poly[0], poly[i], poly[i + 1]]), M[t], G[t]))
    if cut or gone:
        log('    daylight planes: %d triangles cut to what the cameras see, %d never seen left out' % (cut, gone))
    was = np.nonzero(b & some)[0]
    far = [m for m in np.unique(M[was]) if (~keep[was[M[was] == m]]).mean() >= .4]             # sheets that ran on behind the walls: daylight, not a lamp or a sign
    if not out:
        return tuple(x[keep] for x in src)
    X = np.stack([o[0] for o in out])
    new = (X[..., :3], X[..., 3:5], np.clip(np.round(X[..., 5:]), 0, 255).astype(C.dtype), np.array([o[1] for o in out], M.dtype), np.array([o[2] for o in out], G.dtype))
    res = [np.concatenate([x[keep], y]) for x, y in zip(src, new)]; P = np.array(res[0], float)
    k = np.nonzero(np.concatenate([(b & some)[keep], np.ones(len(out), bool)]) & np.isin(res[3], far))[0]
    if len(k):                    # it lies a centimetre or two behind the wall: too close for the depth test. It is only a white backdrop: 15 cm further out
        f = np.cross(P[k, 1] - P[k, 0], P[k, 2] - P[k, 0]); _, at = np.unique(np.round(P[k].reshape(-1, 3), 3), axis=0, return_inverse=True); at = at.reshape(-1); N = np.zeros((at.max() + 1, 3))
        np.add.at(N, at, np.repeat(f, 3, 0)); N /= np.linalg.norm(N, axis=1)[:, None] + 1e-12; P[k] -= .15 * N[at].reshape(-1, 3, 3); res[0] = P.astype(src[0].dtype)
        log('    daylight planes: %d triangles moved 15 cm behind the wall' % len(k))
    return tuple(res)


def copies(P, UV, T, two=None, tol_uv=6.0, gap=.012, big_first=True, info=None):
    """a surface that is there twice: a source triangle put back over a reduced one (same plane, same texture, same mapping). The picture is the same but
    the corners are not, so the torch lights the two differently and they fight in dark stripes. True = wholly covered by others that stay: drop it.
    UV in texels (tol_uv the same). info: dict that receives 'part', the triangles still covered in part (share per triangle)."""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); a = np.linalg.norm(n, axis=1) / 2; n = n / (2 * a[:, None] + 1e-12)
    two = np.zeros(len(P), bool) if two is None else two
    drop = np.zeros(len(P), bool); part = np.zeros(len(P)); lo = P.min(1) - gap; hi = P.max(1) + gap
    k = 9; i, j = np.meshgrid(np.arange(k), np.arange(k), indexing='ij'); m = i + j < k
    B = np.stack([(i[m] + .12) / (k - 1 + .36), (j[m] + .12) / (k - 1 + .36)], 1); B = np.concatenate([B, 1 - B.sum(1, keepdims=True)], 1)      # 45 points, close to the edges too
    ok = a > 1e-6
    for t in np.unique(T):
        ids = np.nonzero((T == t) & ok)[0]
        if len(ids) < 2: continue
        near = {}
        for x in ids[np.argsort(-a[ids] if big_first else a[ids])]:
            c = ids[(~drop[ids]) & (ids != x) & (two[ids] == two[x])]
            c = c[(lo[c] <= hi[x]).all(1) & (hi[c] >= lo[x]).all(1)]
            if not len(c): continue
            c = c[(n[c] @ n[x] > .999) & (np.abs(((P[c].mean(1) - P[x].mean(0)) * n[x]).sum(1)) < gap * 1.5)]
            if not len(c): continue
            q = B @ P[x]; uq = B @ UV[x]; A = P[c, 0]; e1 = P[c, 1] - A; e2 = P[c, 2] - A
            d = q[None] - A[:, None]; d11 = (e1 * e1).sum(1); d12 = (e1 * e2).sum(1); d22 = (e2 * e2).sum(1); de = d11 * d22 - d12 * d12 + 1e-18
            p1 = np.einsum('cqk,ck->cq', d, e1); p2 = np.einsum('cqk,ck->cq', d, e2)
            v = (d22[:, None] * p1 - d12[:, None] * p2) / de[:, None]; w = (d11[:, None] * p2 - d12[:, None] * p1) / de[:, None]
            off = np.abs(np.einsum('cqk,ck->cq', d, n[c])); ins = (v > -.004) & (w > -.004) & (v + w < 1.004) & (off < gap)
            uv = UV[c, 0][:, None] + v[..., None] * (UV[c, 1] - UV[c, 0])[:, None] + w[..., None] * (UV[c, 2] - UV[c, 0])[:, None]
            ins &= (np.abs(uv - uq[None]) < tol_uv).all(2); s = ins.any(0).mean()
            if s == 1: drop[x] = True
            elif s > 0: part[x] = s
    if info is not None: info['part'] = part * ~drop
    return drop


def _overlap(P0, UV0, T0, P1, UV1, T1, tol_uv, gap=.012):
    """share of each triangle of 0 lying under triangles of 1 (same plane, texture and mapping), and which of 1 lie under any of 0"""
    f = lambda P: np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    n0, n1 = f(P0), f(P1); a0 = np.linalg.norm(n0, axis=1) + 1e-12; a1 = np.linalg.norm(n1, axis=1) + 1e-12; n0 = n0 / a0[:, None]; n1 = n1 / a1[:, None]
    k = 9; i, j = np.meshgrid(np.arange(k), np.arange(k), indexing='ij'); m = i + j < k
    B = np.stack([(i[m] + .12) / (k - 1 + .36), (j[m] + .12) / (k - 1 + .36)], 1); B = np.concatenate([B, 1 - B.sum(1, keepdims=True)], 1)
    share = np.zeros(len(P0)); hit = np.zeros(len(P1), bool); lo0, hi0, lo1, hi1 = P0.min(1) - gap, P0.max(1) + gap, P1.min(1) - gap, P1.max(1) + gap
    for t in np.intersect1d(T0, T1):
        o = np.nonzero((T1 == t) & (a1 > 1e-7))[0]
        for x in np.nonzero((T0 == t) & (a0 > 1e-7))[0]:
            c = o[(lo1[o] <= hi0[x]).all(1) & (hi1[o] >= lo0[x]).all(1)]
            if len(c): c = c[(n1[c] @ n0[x] > .999) & (np.abs(((P1[c].mean(1) - P0[x].mean(0)) * n0[x]).sum(1)) < gap * 1.5)]
            if not len(c): continue
            q = B @ P0[x]; uq = B @ UV0[x]; A = P1[c, 0]; e1 = P1[c, 1] - A; e2 = P1[c, 2] - A; d = q[None] - A[:, None]
            d11 = (e1 * e1).sum(1); d12 = (e1 * e2).sum(1); d22 = (e2 * e2).sum(1); de = d11 * d22 - d12 * d12 + 1e-18
            p1 = np.einsum('cqk,ck->cq', d, e1); p2 = np.einsum('cqk,ck->cq', d, e2); v = (d22[:, None] * p1 - d12[:, None] * p2) / de[:, None]; w = (d11[:, None] * p2 - d12[:, None] * p1) / de[:, None]
            ins = (v > .002) & (w > .002) & (v + w < .998) & (np.abs(np.einsum('cqk,ck->cq', d, n1[c])) < gap)
            uv = UV1[c, 0][:, None] + v[..., None] * (UV1[c, 1] - UV1[c, 0])[:, None] + w[..., None] * (UV1[c, 2] - UV1[c, 0])[:, None]
            ins &= (np.abs(uv - uq[None]) < tol_uv).all(2); share[x] = ins.any(0).mean(); hit[c[ins.any(1)]] = True
    return share, hit


def _shares(P, UV, M, r, s, tol_uv):
    """share of the triangles r under another one of s, or the other one under it, whichever is more"""
    out = np.zeros(len(r)); at = np.full(len(P), -1); at[r] = np.arange(len(r)); B = np.array([[.34, .33], [.8, .1], [.1, .8], [.1, .1], [.45, .45], [.1, .45], [.45, .1], [.2, .2], [.6, .2], [.2, .6]]); B = np.concatenate([B, 1 - B.sum(1, keepdims=True)], 1)
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12; lo, hi = P.min(1) - .012, P.max(1) + .012; isr = np.zeros(len(P), bool); isr[r] = True
    def under(x, c):
        q = B @ P[x]; uq = B @ UV[x]; A = P[c, 0]; e1 = P[c, 1] - A; e2 = P[c, 2] - A; d = q[None] - A[:, None]
        d11 = (e1 * e1).sum(1); d12 = (e1 * e2).sum(1); d22 = (e2 * e2).sum(1); de = d11 * d22 - d12 * d12 + 1e-18
        p1 = np.einsum('cqk,ck->cq', d, e1); p2 = np.einsum('cqk,ck->cq', d, e2); v = (d22[:, None] * p1 - d12[:, None] * p2) / de[:, None]; w = (d11[:, None] * p2 - d12[:, None] * p1) / de[:, None]
        ins = (v > .004) & (w > .004) & (v + w < .996) & (np.abs(np.einsum('cqk,ck->cq', d, n[c])) < .012)
        uv = UV[c, 0][:, None] + v[..., None] * (UV[c, 1] - UV[c, 0])[:, None] + w[..., None] * (UV[c, 2] - UV[c, 0])[:, None]
        return (ins & (np.abs(uv - uq[None]) < tol_uv).all(2)).mean(1)
    for t in np.unique(M[r]):
        o = s[M[s] == t]
        for x in o:
            c = o[(o != x) & (isr[o] | isr[x])]; c = c[(lo[c] <= hi[x]).all(1) & (hi[c] >= lo[x]).all(1)]
            if len(c): c = c[(n[c] @ n[x] > .999) & (np.abs(((P[c].mean(1) - P[x].mean(0)) * n[x]).sum(1)) < .018)]
            if not len(c): continue
            f = under(x, c)
            if isr[x]: out[at[x]] = max(out[at[x]], f.max())
            k = c[isr[c]]; out[at[k]] = np.maximum(out[at[k]], f[isr[c]])
    return out


def one_surface(src, red, cap=600, tol_uv=6 / 256., rounds=6, log=lambda *a: None):
    """where source triangles were put back over reduced ones the surface is there twice (see copies). The big reduced triangle goes and the source
    triangles it stood for come in, until each surface is made of one kind only: they fit edge to edge, and their corners carry the torch light."""
    P, UV, C, M, G = [np.array(x) for x in red]; key = lambda P, M: [tuple(np.round(np.sort(p.reshape(3, 3).view([('', p.dtype)] * 3), axis=0).view(p.dtype).ravel(), 4)) + (int(m),) for p, m in zip(np.ascontiguousarray(P), M)]
    ks = key(np.array(src[0], float), src[3]); have = set(ks); index = {}
    for i, k in enumerate(ks): index.setdefault(k, i)
    kr = key(np.array(P, float), M); own = np.array([k in have for k in kr]); added = dropped = 0; inn = {k for k in kr if k in have}
    sm = src[4] == 0; skip = set()
    for _ in range(rounds):
        # any two that share a surface: the one that is not a source triangle goes, both when neither is
        r = np.nonzero(~own & (G == 0))[0]; s = np.nonzero(G == 0)[0]
        if not len(r): break
        a = _shares(P, UV, M, r, s, tol_uv); bad = a > .02
        if not bad.any(): break
        xs, qs = [], []; room_ = cap - added
        for m in sorted(np.unique(M[r[bad]]), key=lambda m: -bad[M[r] == m].sum()):              # a material that does not fit the cap stays as it is
            x = r[bad & (M[r] == m)]; q = np.nonzero(sm & (src[3] == m))[0]; q = q[[ks[i] not in inn for i in q]] if len(q) else q
            if len(q): sh, _h = _overlap(np.array(src[0], float)[q], src[1][q], src[3][q], P[x], UV[x], M[x], tol_uv); q = q[sh > .02]
            if len(q) > room_:
                if m not in skip: log('    one surface: material %d left (%d triangles wanted)' % (m, len(q)))
                skip.add(m); continue
            room_ -= len(q); xs.append(x); qs.append(q)
        if not xs: break
        x = np.concatenate(xs); q = np.concatenate(qs).astype(int)
        for i in q: inn.add(ks[i])
        keep = np.ones(len(P), bool); keep[x] = False; added += len(q); dropped += len(x)
        P, UV, C, M, G = [np.concatenate([z[keep], np.asarray(y)[q]]) for z, y in zip((P, UV, C, M, G), src)]; own = np.concatenate([own[keep], np.ones(len(q), bool)])
    log('    one surface: %d reduced triangles out, %d source triangles in' % (dropped, added))
    return P, UV, C, M, G


def lost_parts(src, red, cap=400, near=.05, most=40, least=.04, log=lambda *a: None):
    """loose pieces (a board on a window, a sign) the reducer ate whole: put back as they were, the largest area per triangle first.
    A piece = source triangles of one material joined by their corners; it is lost when no more than a fifth of its triangles' middles lie on a reduced triangle of that material."""
    P, UV, C, M, G = src; add = []; R, RM = np.asarray(red[0], float), red[3]
    for m in np.unique(M[G == 0]):
        q = np.nonzero((M == m) & (G == 0))[0]; k = np.round(np.asarray(P, float)[q].reshape(-1, 3), 3)
        _, v = np.unique(k, axis=0, return_inverse=True); v = v.reshape(-1, 3); lab = np.arange(v.max() + 1)
        while True:
            lo = lab[v].min(1); new = lab.copy(); np.minimum.at(new, v.ravel(), np.repeat(lo, 3))
            if (new == lab).all(): break
            lab = new
        part = lab[v[:, 0]]; r = R[RM == m]; T = np.asarray(P, float)[q]; ar = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1) / 2
        n_ = np.cross(r[:, 1] - r[:, 0], r[:, 2] - r[:, 0]) if len(r) else np.zeros((0, 3)); l_ = np.linalg.norm(n_, axis=1); r = r[l_ > 1e-9]; n_ = n_[l_ > 1e-9] / l_[l_ > 1e-9][:, None]
        for p in np.unique(part):
            i = np.nonzero(part == p)[0]
            if len(i) > most or ar[i].sum() < least: continue
            hit = 0.
            for t in i:
                c = T[t].mean(0); b = np.nonzero((np.abs(((c - r[:, 0]) * n_).sum(1)) < near) & (r.min(1) - near < c).all(1) & (r.max(1) + near > c).all(1))[0]
                for j in b:                                        # inside, seen along the triangle's own normal
                    e = [np.dot(np.cross(r[j, (z + 1) % 3] - r[j, z], c - r[j, z]), n_[j]) for z in range(3)]
                    if min(e) > -1e-4: hit += ar[t]; break
            if hit < .2 * ar[i].sum(): add.append((ar[i].sum() / len(i), ar[i].sum(), q[i]))
    add.sort(key=lambda a: -a[0]); take = []; n = 0
    for _, a, i in add:
        if n + len(i) <= cap: take.append(i); n += len(i)
    log('    lost parts: %d pieces eaten whole, %d put back (%d triangles)' % (len(add), len(take), n))
    if not take: return red
    i = np.concatenate(take); return tuple(np.concatenate([np.asarray(x), np.asarray(y)[i]]) for x, y in zip(red, src))
