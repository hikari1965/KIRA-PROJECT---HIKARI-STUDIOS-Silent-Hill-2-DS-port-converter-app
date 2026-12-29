"""Which triangles the room cameras can see (C helper vis.c, built on first use).

For every walkable cell and every usable road whose switch area holds it (or the nearest road when
none does), the camera view is computed (camera.py) for 8 facings (1 for fixed-angle roads) and
rendered as a triangle-ID buffer at 2x DS resolution with a field of view 12 degrees wider than the
road's. Result: seen[road, triangle].
"""
import ctypes
import math
import os
import subprocess

import numpy as np

from . import camera

HERE = os.path.dirname(os.path.abspath(__file__))
_lib = None


def _load():
    global _lib
    if _lib is None:
        src = os.path.join(HERE, 'vis.c')
        so = os.path.join(HERE, '_vis.so')
        if not os.path.exists(so):
            subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-o', so, src], check=True)
        _lib = ctypes.CDLL(so)
        _lib.hdk_vis.restype = ctypes.c_int
    return _lib


def views_for(roads, walk, far, max_pos=240, margin_deg=12.0):
    """walk: list of (x, y, z) walkable cell centres. -> (views V x 10, group V) """
    per = [[] for _ in roads]
    for (x, y, z) in walk:
        hits = [i for i, r in enumerate(roads) if camera.usable(r) and camera.inside(r['switch'], x, z, y)]
        if not hits:
            i = camera.pick(roads, x, y, z)
            hits = [i] if i >= 0 else []
        for i in hits:
            per[i].append((x, y, z))
    views, group = [], []
    for i, pts in enumerate(per):
        if not pts:
            continue
        step = max(1, len(pts) // max_pos)
        r = roads[i]
        fov = camera.fovy(r) + math.radians(margin_deg)
        angles = [0.0] if r['move'] == 2 else [k * math.pi / 4 for k in range(8)]
        for (x, y, z) in pts[::step]:
            for a in angles:
                e, t = camera.view(r, x, y, z, a)
                cd = math.floor(math.dist(e, t) * 2 + 1) / 2     # fog is measured from the walker (engine: 0.5 m steps)
                views.append((*e, *t, fov, 4 / 3, r.get('near', 0.1), far + cd))
                group.append(i)
    return np.array(views, np.float32).reshape(-1, 10), np.array(group, np.int32)


def seen(P, transparent, roads, walk, far, W=512, H=384):
    """P: (T,3,3) triangles. -> (seen bool [R, T], views per road)"""
    lib = _load()
    T, R = len(P), len(roads)
    views, group = views_for(roads, walk, far)
    out = np.zeros((R, T), np.uint8)
    if len(views) and T:
        tri = np.ascontiguousarray(P, np.float32)
        tr = np.ascontiguousarray(transparent, np.uint8)
        rc = lib.hdk_vis(tri.ctypes.data_as(ctypes.c_void_p), tr.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(T),
                         views.ctypes.data_as(ctypes.c_void_p), group.ctypes.data_as(ctypes.c_void_p),
                         ctypes.c_int(len(views)), ctypes.c_int(W), ctypes.c_int(H),
                         out.ctypes.data_as(ctypes.c_void_p))
        if rc:
            raise MemoryError('hdk_vis')
    return out.astype(bool), np.bincount(group, minlength=R) if len(group) else np.zeros(R, int)


def poly_counts(P, roads, walk, far, weight=None):
    """Per road: the most DS polygons (front-facing, on screen) any of its views produces, using the
    road's real field of view (no margin). -> int array [R]"""
    lib = _load()
    lib.hdk_count.restype = ctypes.c_int
    views, group = views_for(roads, walk, far, margin_deg=0.0)
    R = len(roads)
    out = np.zeros(R, int)
    if not len(views) or not len(P):
        return out
    tri = np.ascontiguousarray(P, np.float32)
    cnt = np.zeros(len(views), np.int32)
    wt = None if weight is None else np.ascontiguousarray(weight, np.float32)
    lib.hdk_count(tri.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(P)), views.ctypes.data_as(ctypes.c_void_p),
                  ctypes.c_int(len(views)), cnt.ctypes.data_as(ctypes.c_void_p),
                  None if wt is None else wt.ctypes.data_as(ctypes.c_void_p))
    for r in range(R):
        s = group == r
        if s.any():
            out[r] = int(cnt[s].max())
    return out


def seen_from(P, transparent, views, W=512, H=384):
    """seen by any of these views (V x 10)"""
    out = np.zeros((1, len(P)), np.uint8)
    if len(views) and len(P):
        tri, tr = np.ascontiguousarray(P, np.float32), np.ascontiguousarray(transparent, np.uint8)
        v, g = np.ascontiguousarray(views, np.float32), np.zeros(len(views), np.int32)
        if _load().hdk_vis(tri.ctypes.data_as(ctypes.c_void_p), tr.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(P)), v.ctypes.data_as(ctypes.c_void_p),
                           g.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(v)), ctypes.c_int(W), ctypes.c_int(H), out.ctypes.data_as(ctypes.c_void_p)):
            raise MemoryError('hdk_vis')
    return out[0].astype(bool)


def count_from(P, views, weight=None):
    """DS polygons (facing the camera, on screen) in each of these views"""
    cnt = np.zeros(len(views), np.int32)
    if len(views) and len(P):
        lib = _load(); lib.hdk_count.restype = ctypes.c_int
        tri, v = np.ascontiguousarray(P, np.float32), np.ascontiguousarray(views, np.float32)
        wt = None if weight is None else np.ascontiguousarray(weight, np.float32)
        lib.hdk_count(tri.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(P)), v.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(v)),
                      cnt.ctypes.data_as(ctypes.c_void_p), None if wt is None else wt.ctypes.data_as(ctypes.c_void_p))
    return cnt


def worth(P, two, views, fog, most=300):
    """pixels (256x192, weighted by the fog) a triangle fills in the views that show it; 0 = never seen"""
    from . import render
    v = np.asarray(views)[np.linspace(0, len(views) - 1, min(most, len(views))).astype(int)]
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    s, c = np.zeros(len(P)), np.zeros(len(P))
    for w in v:
        i, _, z = render.raster(P, w, 256, 192, skip=(np.einsum('ij,ij->i', P[:, 0] - w[:3], n) >= 0) & ~two)
        h = i >= 0
        q = np.bincount(i[h], np.clip(fog[0] + fog[1] * z[h], 0, 1), len(P))
        s += q
        c += q > 0
    return s / np.maximum(c, 1)
