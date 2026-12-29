"""Polygon reduction to a DS budget: quadric-error half-edge collapse (Garland & Heckbert 1997).

Works on a triangle soup with per-corner UV and colour (the DS draws every corner with its own
TEXCOORD/COLOR anyway). Positions are welded first; edges on open borders or between different
materials, or where the corner UVs or vertex colours differ
on the two sides (atlas seams, hard baked-light edges), get extra constraint planes and may only
slide along themselves. When a vertex v is pulled onto u, the surviving corners at v get their UV
shifted by (uv_u - uv_v) and u's colour, from a removed triangle of the same material.
"""
import ctypes
import heapq
import os

import numpy as np


try:
    _OUT = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), '_fit.so')).outline
    _OUT.argtypes = [ctypes.c_void_p] + [ctypes.c_long] * 3 + [ctypes.c_void_p, ctypes.c_long] * 2 + [ctypes.c_double]
except (OSError, AttributeError):
    _OUT = None                          # not built: the same in numpy


def _cross(a, b):
    """np.cross for two single vectors: the same numbers, ten times faster"""
    a0, a1, a2 = a.tolist()
    b0, b1, b2 = b.tolist()
    return np.array((a1 * b2 - a2 * b1, a2 * b0 - a0 * b2, a0 * b1 - a1 * b0))


def weld(P, tol=0.002):
    """P (T,3,3) -> V (n,3), F (T,3) vertex ids."""
    q = np.round(P.reshape(-1, 3) / tol).astype(np.int64)
    _, first, inv = np.unique(q, axis=0, return_index=True, return_inverse=True)
    V = P.reshape(-1, 3)[first]
    return V, inv.reshape(-1, 3)


def _plane_q(a, b, c):
    n = _cross(b - a, c - a)
    ln = np.linalg.norm(n)
    if ln < 1e-12:
        return None, 0.0, None
    n = n / ln
    p = np.append(n, -np.dot(n, a))
    return np.outer(p, p), ln * 0.5, n


def simplify(P, UV, C, M, G, target, border_weight=50.0, min_dot=0.2, log=None, uv_tol=0.01, col_tol=40, weld_tol=0.002, tol0=0.02, tol1=0.1, weight=None, bone=None, reach=None):
    """Returns reduced (P, UV, C, M, G). target = triangle count to reach (or the best it can do).
    weight: optional error multiplier per triangle (faces of characters keep more detail).
    bone (T,3), reach (nb,nb): figures. Corners of bones a and b may only share an edge up to reach[a, b] metres long: without it the reducer (which sees a
    straight leg) draws triangles from the hip to the foot past the knee, or from one leg to the other, and they show as soon as the figure moves."""
    T = len(P)
    if T <= target:
        return P, UV, C, M, G
    V, F = weld(P, weld_tol)
    F = F.copy()
    VBN = None
    if bone is not None:
        VBN = np.zeros(len(V), int); VBN[F.reshape(-1)] = np.asarray(bone).reshape(-1)
    UV = UV.copy()
    C = C.copy()
    nv = len(V)
    keyM = M * 4 + G
    alive = np.ones(T, bool)
    deg = (F[:, 0] == F[:, 1]) | (F[:, 1] == F[:, 2]) | (F[:, 0] == F[:, 2])
    alive[deg] = False

    Q = np.zeros((nv, 4, 4))
    vt = [set() for _ in range(nv)]
    normals = np.zeros((T, 3))
    for t in np.nonzero(alive)[0]:
        a, b, c = F[t]
        K, area, n = _plane_q(V[a], V[b], V[c])
        if K is None:
            alive[t] = False
            continue
        normals[t] = n
        K = K * area * (1.0 if weight is None else float(weight[t]))
        Q[a] += K
        Q[b] += K
        Q[c] += K
        vt[a].add(t)
        vt[b].add(t)
        vt[c].add(t)

    # border, material-seam, UV-seam and colour-seam constraints
    edges = {}
    for t in np.nonzero(alive)[0]:
        f = F[t]
        for k in range(3):
            e = (min(f[k], f[(k + 1) % 3]), max(f[k], f[(k + 1) % 3]))
            edges.setdefault(e, []).append(t)

    def corner(t, w):
        return int(np.nonzero(F[t] == w)[0][0])

    def seam(a, b, ts):
        if len(ts) == 1 or len({keyM[t] for t in ts}) > 1:
            return True
        if len({int(sum(F[t])) - a - b for t in ts}) == 1:      # all on the same three corners (front and back): an outer edge
            return True
        t0 = ts[0]
        for t1 in ts[1:]:
            d = (UV[t1, corner(t1, a)] - UV[t0, corner(t0, a)]) - (UV[t1, corner(t1, b)] - UV[t0, corner(t0, b)])
            if np.abs(d).max() > uv_tol:
                return True
            # corners must match exactly: a whole-repeat offset is still a seam (a collapse there
            # copies UVs from one repeat into the other and the triangle spans the texture edge,
            # sampling another part of the atlas: white wedges in ap01)
            off = UV[t1, corner(t1, a)] - UV[t0, corner(t0, a)]
            if np.abs(off).max() > uv_tol:
                return True
            for w in (a, b):
                if np.abs(C[t1, corner(t1, w)].astype(int) - C[t0, corner(t0, w)].astype(int)).max() > col_tol:
                    return True
        return False

    seam_edges = {e for e, ts in edges.items() if seam(e[0], e[1], ts)}
    for (a, b), ts in edges.items():
        if (a, b) in seam_edges:
            e = V[b] - V[a]
            el = np.linalg.norm(e)
            if el < 1e-9:
                continue
            for t in ts[:2]:
                n = _cross(e, normals[t])
                ln = np.linalg.norm(n)
                if ln < 1e-12:
                    continue
                n /= ln
                p = np.append(n, -np.dot(n, V[a]))
                K = np.outer(p, p) * border_weight * el * el
                Q[a] += K
                Q[b] += K

    # vertices on open borders or material seams: they may only move along such an edge
    on_border = np.zeros(nv, bool)
    border_edge = set()
    for (a, b) in seam_edges:
        if True:
            on_border[a] = on_border[b] = True
            border_edge.add((a, b))
    # an outline (open border, material / UV / light seam) may not move by more than `tol` when one of its vertices goes: without
    # this a room that is hard to reduce reached its target by cutting off wall corners (ap104 lost 17% of its surface)
    badj = {}
    for a, b in border_edge:
        badj.setdefault(a, set()).add(b)
        badj.setdefault(b, set()).add(a)
    tol = tol0

    gone = {}                            # outline edge -> the outline points already removed along it: all of them must stay within
                                         # `tol` of the new edge (a limit per step only lets an outline drift by metres)
    ek = lambda a, b: (a, b) if a < b else (b, a)
    NONE = np.zeros((0, 3))

    V = np.ascontiguousarray(V, np.float64)
    Vp = V.ctypes.data

    def outline_ok(u, v):
        if _OUT:
            a = gone.get(ek(u, v), NONE)
            ap, an = a.ctypes.data, len(a)
            for w in badj.get(v, ()):
                if w != u:
                    b = gone.get(ek(w, v), NONE)
                    if not _OUT(Vp, u, v, w, ap, an, b.ctypes.data, len(b), tol * tol):
                        return False
            return True
        pu, pv = V[u], V[v]
        uvp = gone.get(ek(u, v), NONE)
        for w in badj.get(v, ()):
            if w == u:
                continue
            e = V[w] - pu
            l2 = e @ e
            if l2 < 1e-12:
                return False
            pts = np.concatenate([uvp, gone.get(ek(w, v), NONE), pv[None]])
            s_ = np.clip((pts - pu) @ e / l2, 0.0, 1.0)
            d = pu + s_[:, None] * e - pts
            if (d * d).sum(1).max() > tol * tol:
                return False
        return True
    ver = np.zeros(nv, np.int64)
    dead_v = np.zeros(nv, bool)
    Vh = np.hstack([V, np.ones((nv, 1))])

    def cost(u, v):
        q = Q[u] + Q[v]
        cu = Vh[u] @ q @ Vh[u]   # keep u (remove v)
        cv = Vh[v] @ q @ Vh[v]   # keep v (remove u)
        if (min(u, v), max(u, v)) not in border_edge:
            if on_border[v]:
                cu = np.inf
            if on_border[u]:
                cv = np.inf
        return (cu, u, v) if cu <= cv else (cv, v, u)

    heap = []
    for (a, b) in edges:
        c, keep, rem = cost(a, b)
        if c == np.inf:
            continue
        heap.append((c, keep, rem, ver[keep], ver[rem]))
    heapq.heapify(heap)
    live = int(alive.sum())
    rejected = 0

    def uvd(t, uv, f):
        # signed texture area per world area: how the texture lies on the triangle
        a = uv[1] - uv[0]
        b = uv[2] - uv[0]
        wa = np.linalg.norm(_cross(V[f[1]] - V[f[0]], V[f[2]] - V[f[0]]))
        return (a[0] * b[1] - a[1] * b[0]) / max(wa, 1e-12)

    dens0 = np.array([uvd(t, UV[t], F[t]) for t in range(T)])

    def donor(t, k):
        """A collapsing (shared) triangle of t's material that maps v exactly as t does, or None."""
        for r in shared:
            if keyM[r] == keyM[t]:
                if np.abs(UV[r, int(np.nonzero(F[r] == v)[0][0])] - UV[t, k]).max() <= uv_tol:
                    return r
        return None
    waiting = []
    refused = []                         # merges refused in both directions: worth another look once the surroundings changed
    tried = set()
    last = live

    def other_way(u, v, vu, vv):
        """u <- v was refused: queue v <- u (once per state of the two vertices)."""
        tried.add((u, v, vu, vv))
        if (v, u, vv, vu) in tried:
            return False
        if on_border[u] and (min(u, v), max(u, v)) not in border_edge:
            return False
        q = Q[u] + Q[v]
        heapq.heappush(heap, (Vh[v] @ q @ Vh[v], v, u, vv, vu))
        return True
    while live > target and (heap or (waiting and tol < tol1) or (refused and live < last * 0.98)):
        if not heap and refused and live < last * 0.98:
            last = live
            tried.clear()
            heap = [h for h in refused if not dead_v[h[1]] and not dead_v[h[2]] and ver[h[1]] == h[3] and ver[h[2]] == h[4]]
            heapq.heapify(heap)
            refused = []
            continue
        if not heap:                     # nothing left at this tolerance: allow a little more and try the refused ones again
            tol *= 2.2
            heap = [h for h in waiting if not dead_v[h[1]] and not dead_v[h[2]] and ver[h[1]] == h[3] and ver[h[2]] == h[4]]
            heapq.heapify(heap)
            waiting = []
            continue
        c, u, v, vu, vv = heapq.heappop(heap)
        if dead_v[u] or dead_v[v] or ver[u] != vu or ver[v] != vv:
            continue
        if on_border[v] and (min(u, v), max(u, v)) not in border_edge:
            continue
        if on_border[v] and not outline_ok(u, v):
            waiting.append((c, u, v, vu, vv))
            if (v, u, vv, vu) not in tried:
                other_way(u, v, vu, vv)
            continue
        shared = [t for t in vt[v] if u in F[t]]
        if not shared:
            continue
        moved = [t for t in vt[v] if t not in shared]
        ok = True
        for t in moved:
            f = F[t].copy()
            f[f == v] = u
            n = _cross(V[f[1]] - V[f[0]], V[f[2]] - V[f[0]])
            ln = np.linalg.norm(n)
            if ln < 1e-10 or np.dot(n / ln, normals[t]) < min_dot:
                ok = False
                break
            if VBN is not None:
                j = int(np.nonzero(F[t] == v)[0][0]); far = False
                for w in (F[t, (j + 1) % 3], F[t, (j + 2) % 3]):
                    l1 = np.linalg.norm(V[w] - V[u]); r1 = reach[VBN[w], VBN[u]]
                    if l1 > r1 and l1 - r1 > np.linalg.norm(V[w] - V[v]) - reach[VBN[w], VBN[v]] + 1e-9: far = True
                if far:
                    ok = False
                    break
            # the texture must keep lying on the triangle as it did: the moved corner's new UV is
            # extrapolated from a shared triangle; if t is mapped differently (separate atlas strips
            # meeting only at a vertex) the texture stretches, flips or spans other atlas regions
            if dens0[t] != 0:
                k = int(np.nonzero(F[t] == v)[0][0])
                r = donor(t, k)
                if r is None:       # no shared triangle maps v like t does: charts meet at v only
                    ok = False
                    break
                uv = UV[t].copy()
                uv[k] = uv[k] + (UV[r, int(np.nonzero(F[r] == u)[0][0])] - UV[r, int(np.nonzero(F[r] == v)[0][0])])
                d = uvd(t, uv, f)
                if d * dens0[t] <= 0 or not (0.5 < d / dens0[t] < 2.0):
                    ok = False
                    break
                # t's own texture map, extended to u's position, must agree with the moved UV
                # (a chart shifted sideways keeps its area, so the density test alone misses it:
                # ap01 box top, 40 texels off -> pale triangles)
                o = [j for j in range(3) if j != k]
                e1, e2 = V[F[t, o[0]]] - V[F[t, k]], V[F[t, o[1]]] - V[F[t, k]]
                Gm = np.array([[e1 @ e1, e1 @ e2], [e1 @ e2, e2 @ e2]])
                if abs(np.linalg.det(Gm)) > 1e-18:
                    w = V[u] - V[F[t, k]]
                    ab = np.linalg.solve(Gm, [w @ e1, w @ e2])
                    pred = UV[t, k] + ab[0] * (UV[t, o[0]] - UV[t, k]) + ab[1] * (UV[t, o[1]] - UV[t, k])
                    if np.abs(pred - uv[k]).max() > 4 * uv_tol:
                        ok = False
                        break
        if not ok:
            rejected += 1
            if not other_way(u, v, vu, vv):
                refused.append((c, u, v, vu, vv))
            continue
        # apply
        for t in moved:
            k = int(np.nonzero(F[t] == v)[0][0])
            r = donor(t, k)
            if r is not None:
                ku = int(np.nonzero(F[r] == u)[0][0])
                kv = int(np.nonzero(F[r] == v)[0][0])
                UV[t, k] = UV[t, k] + (UV[r, ku] - UV[r, kv])
                C[t, k] = C[r, ku]
            F[t, k] = u
            n = _cross(V[F[t, 1]] - V[F[t, 0]], V[F[t, 2]] - V[F[t, 0]])
            normals[t] = n / max(np.linalg.norm(n), 1e-12)
            vt[u].add(t)
        for r in shared:
            alive[r] = False
            live -= 1
            for w in F[r]:
                vt[w].discard(r)
        if on_border[v]:   # border edges of v now start at u
            uvp = gone.pop(ek(u, v), NONE)
            for w in list(badj.get(v, ())):
                border_edge.discard((min(v, w), max(v, w)))
                badj[w].discard(v)
                if w != u:
                    pts = np.concatenate([gone.get(ek(u, w), NONE), uvp, gone.pop(ek(v, w), NONE), V[v][None]])
                    if len(pts) > 64:    # enough to describe the outline
                        pts = pts[np.linspace(0, len(pts) - 1, 64).astype(int)]
                    gone[ek(u, w)] = pts
                    border_edge.add((min(u, w), max(u, w)))
                    badj[w].add(u)
                    badj.setdefault(u, set()).add(w)
            badj.pop(v, None)
        dead_v[v] = True
        vt[v] = set()
        Q[u] += Q[v]
        ver[u] += 1
        nb = set()
        for t in vt[u]:
            nb.update(F[t])
        nb.discard(u)
        for w in nb:
            c2, keep, rem = cost(u, w)
            if c2 == np.inf:
                continue
            heapq.heappush(heap, (c2, keep, rem, ver[keep], ver[rem]))
    idx = np.nonzero(alive)[0]
    if log is not None:
        log['collapse_rejected'] = rejected
    return V[F[idx]], UV[idx], C[idx], M[idx], G[idx]
