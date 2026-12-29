"""Scene -> HDK room file (.hdr). The file layout is documented in DESIGN.md ("HDKR room file")."""
import json
import math
import os
import struct
import time

import numpy as np

from . import backdrop, camera, collision, decals, realcam, repair, simplify, textures, visibility

VERSION = 3
HEADER_SIZE = 160
ROAD_SIZE = 52

# GX command ids (GBATEK "DS 3D Geometry Commands")
CMD_COLOR, CMD_TEXCOORD, CMD_VTX16, CMD_BEGIN = 0x20, 0x22, 0x23, 0x40
VTX_CMD = CMD_COLOR | (CMD_TEXCOORD << 8) | (CMD_VTX16 << 16)   # 4th slot NOP
WORDS_PER_VTX = 5
# hardware-light lists (opts 'hwlight', header flags bit 1): the baked colour is the material
# EMISSION per vertex, plus a NORMAL for the DS lights (the torch = light 0, on the 3D hardware)
CMD_NORMAL, CMD_DIFAMB, CMD_SPEEMI = 0x21, 0x30, 0x31
VTX_CMD_HW = CMD_SPEEMI | (CMD_NORMAL << 8) | (CMD_TEXCOORD << 16) | (CMD_VTX16 << 24)


def rgb15(r, g, b):
    return (int(r) >> 3) | ((int(g) >> 3) << 5) | ((int(b) >> 3) << 10)


def _up_sign(P):
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    ln = np.linalg.norm(n, axis=1)
    ok = ln > 1e-9
    ny = np.zeros(len(P))
    ny[ok] = n[ok, 1] / ln[ok]
    horiz = np.abs(ny) > 0.9
    if not horiz.any():
        return 1
    y = P[:, :, 1].mean(1)
    med = np.median(y[horiz])
    low = horiz & (y <= med)
    s = (np.sign(ny[low]) * ln[low]).sum()
    return 1 if s >= 0 else -1


def _cm(v):
    # s16 cm: +-327 m. Camera road rectangles can reach far outside the room (cc41, cc61): clamp
    return max(-32768, min(32767, int(round(float(v) * 100))))


def _pair_quads(ts, Pq, P, UVt, cos_max=0.985, uv_tol=1.25):
    """Pair triangles of one chunk + material into DS quads (one polygon, 4 vertices: commercial DS
    levels are 67-81% quads). A pair shares an edge (same quantised corners, opposite winding), is
    nearly coplanar (normals within ~10 deg; the DS draws a quad as one flat-shaded span polygon), convex, and maps the texture with one affine map (the 4th
    corner's UV predicted from the first triangle within uv_tol texels). UVt: UVs in texels.
    -> (list of (t, k, s, j): t's edge k..k+1 = s's edge j+1..j, list of leftover triangles)"""
    edges = {}
    for t in ts:
        for k in range(3):
            a, b = tuple(Pq[t, k]), tuple(Pq[t, (k + 1) % 3])
            edges.setdefault((min(a, b), max(a, b)), []).append((t, k))
    nrm = np.cross(P[ts, 1] - P[ts, 0], P[ts, 2] - P[ts, 0])
    nl = np.linalg.norm(nrm, axis=1)
    nmap = {int(t): (nrm[i] / nl[i] if nl[i] > 1e-12 else None) for i, t in enumerate(ts)}
    used = set()
    quads = []
    cand = []      # every valid pair, then a greedy matching: triangles with the fewest options first
    for key, lst in edges.items():
        if len(lst) != 2:
            continue
        (t, k), (s, j) = lst
        t, s = int(t), int(s)
        if nmap[t] is None or nmap[s] is None:
            continue
        if tuple(Pq[s, j]) != tuple(Pq[t, (k + 1) % 3]):      # opposite winding on the shared edge
            continue
        if float(np.dot(nmap[t], nmap[s])) < cos_max:
            continue
        A, B, ot, os_ = P[t, k], P[t, (k + 1) % 3], P[t, (k + 2) % 3], P[s, (j + 2) % 3]
        n = nmap[t]

        def side(p, q, x):
            return float(np.dot(np.cross(q - p, x - p), n))
        if side(A, B, ot) * side(A, B, os_) >= 0 or side(ot, os_, A) * side(ot, os_, B) >= 0:
            continue
        if np.abs(UVt[t, k] - UVt[s, (j + 1) % 3]).max() > 0.5 or np.abs(UVt[t, (k + 1) % 3] - UVt[s, j]).max() > 0.5:
            continue
        e1, e2 = P[t, 1] - P[t, 0], P[t, 2] - P[t, 0]
        G = np.array([[e1 @ e1, e1 @ e2], [e1 @ e2, e2 @ e2]])
        if abs(np.linalg.det(G)) < 1e-18:
            continue
        ab = np.linalg.solve(G, [(os_ - P[t, 0]) @ e1, (os_ - P[t, 0]) @ e2])
        pred = UVt[t, 0] + ab[0] * (UVt[t, 1] - UVt[t, 0]) + ab[1] * (UVt[t, 2] - UVt[t, 0])
        if np.abs(pred - UVt[s, (j + 2) % 3]).max() > uv_tol:
            continue
        el = float(np.sum((Pq[t, k] - Pq[t, (k + 1) % 3]).astype(float) ** 2))
        cand.append((t, k, s, j, el))
    deg = {}
    for t, k, s, j, el in cand:
        deg[t] = deg.get(t, 0) + 1
        deg[s] = deg.get(s, 0) + 1
    for t, k, s, j, el in sorted(cand, key=lambda c: (min(deg[c[0]], deg[c[2]]), deg[c[0]] + deg[c[2]], -c[4])):
        if t in used or s in used:
            continue
        used.add(t)
        used.add(s)
        quads.append((t, k, s, j))
    return quads, [int(t) for t in ts if int(t) not in used]


def _hw_vertex(col, nrm, uv, pq, amb, prev=None):
    """SPE_EMI (baked colour x ambient as emission), NORMAL, TEXCOORD, then the position with the
    shortest exact DS command (Dementium sends 2/3 of its vertices as 1-word commands):
      VTX_DIFF (1 word) when every axis is within -512..511 steps of the previous vertex,
      VTX_XY / VTX_XZ / VTX_YZ (1 word) when one coordinate repeats, else VTX_16 (2 words).
    All are exact at the VTX_16 step, so nothing moves. prev: the previous vertex sent in this list
    (None at a list start: lists are called in any order). -> 5 or 6 words."""
    r, g, b = (int(x) for x in col[:3])
    em = rgb15(min(255, r * amb >> 7), min(255, g * amb >> 7), min(255, b * amb >> 7))
    nv = np.clip(np.round(nrm * 511), -511, 511).astype(int)
    nw = (int(nv[0]) & 0x3FF) | ((int(nv[1]) & 0x3FF) << 10) | ((int(nv[2]) & 0x3FF) << 20)
    s_ = int(np.clip(round(uv[0] * 16), -32768, 32767)) & 0xFFFF
    t_ = int(np.clip(round(uv[1] * 16), -32768, 32767)) & 0xFFFF
    head = CMD_SPEEMI | (CMD_NORMAL << 8) | (CMD_TEXCOORD << 16)
    x, y, z = (int(v) for v in pq)
    if prev is not None:
        px, py, pz = (int(v) for v in prev)
        dx, dy, dz = x - px, y - py, z - pz
        if all(-512 <= d <= 511 for d in (dx, dy, dz)):
            return [head | (0x28 << 24), em << 16, nw, s_ | (t_ << 16),
                    (dx & 0x3FF) | ((dy & 0x3FF) << 10) | ((dz & 0x3FF) << 20)]
        if z == pz:
            return [head | (0x25 << 24), em << 16, nw, s_ | (t_ << 16), (x & 0xFFFF) | ((y & 0xFFFF) << 16)]
        if y == py:
            return [head | (0x26 << 24), em << 16, nw, s_ | (t_ << 16), (x & 0xFFFF) | ((z & 0xFFFF) << 16)]
        if x == px:
            return [head | (0x27 << 24), em << 16, nw, s_ | (t_ << 16), (y & 0xFFFF) | ((z & 0xFFFF) << 16)]
    return [VTX_CMD_HW, em << 16, nw, s_ | (t_ << 16), (x & 0xFFFF) | ((y & 0xFFFF) << 16), z & 0xFFFF]


def _quad_strips(quads, Pq, UVt, C, CN):
    """Chain quads into DS quad strips. A quad (t, k, s, j) has cyclic corners
    c0=t.k, c1=s.opp, c2=t.k+1, c3=t.opp. A strip sends (c0, c1) then (c3, c2) per quad; the next quad
    must start with the directed edge c3->c2 and match those two corners exactly (texel UV, colour,
    normal), because a strip vertex is ONE vertex for the DS. -> list of strips (lists of corner
    4-tuples, each corner (tri, k))."""
    def corners(q):
        t, k, s, j = q
        return [(t, k), (s, (j + 2) % 3), (t, (k + 1) % 3), (t, (k + 2) % 3)]

    def same(a, b):
        return (tuple(Pq[a]) == tuple(Pq[b]) and np.abs(UVt[a] - UVt[b]).max() < 0.06
                and tuple(C[a][:3]) == tuple(C[b][:3]) and float(np.dot(CN[a], CN[b])) > 0.999)
    cs = [corners(q) for q in quads]
    by_edge = {}
    for qi, c in enumerate(cs):
        for e in range(4):
            by_edge.setdefault((tuple(Pq[c[e]]), tuple(Pq[c[(e + 1) % 4]])), []).append((qi, e))
    used = [False] * len(cs)
    strips = []
    for q0 in range(len(cs)):
        if used[q0]:
            continue
        used[q0] = True
        strip = [cs[q0]]
        while True:
            cur = strip[-1]
            nxt = None
            for qi, e in by_edge.get((tuple(Pq[cur[3]]), tuple(Pq[cur[2]])), []):
                if used[qi]:
                    continue
                r = cs[qi][e:] + cs[qi][:e]          # rotate: r0 -> r1 is the shared edge c3 -> c2
                if same(r[0], cur[3]) and same(r[1], cur[2]):
                    nxt = (qi, r)
                    break
            if nxt is None or len(strip) >= 64:
                break
            used[nxt[0]] = True
            strip.append(nxt[1])
        strips.append(strip)
    return strips


def merge_twins(P, UV, C, M, G, materials):
    """A leaf card is stored twice, front and back (same three corners, turned round). Keep one and give it a two-sided copy of its
    material: half the polygons, and the reducer sees the card's true outline (two triangles on an edge looked like an inner edge, so
    whole cards and patches of ground were shrunk to nothing)."""
    q = np.round(P * 500).astype(np.int64) @ np.array([1, 1 << 20, 1 << 40])
    _, inv, cnt = np.unique(np.sort(q, axis=1), axis=0, return_inverse=True, return_counts=True)
    inv = inv.reshape(-1)
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    keep = np.ones(len(P), bool)
    M = M.copy()
    first, two = {}, {}
    for i in np.nonzero(cnt[inv] > 1)[0]:
        g = (int(inv[i]), int(M[i]))
        j = first.get(g)
        if j is None:
            first[g] = i
            continue
        d = float(n[i] @ n[j])
        if d > 0 and np.abs(UV[i] - UV[j]).max() > 1e-3:      # a second layer with its own picture position
            continue
        keep[i] = False
        if d < 0:
            m = g[1]
            if m not in two:
                md = dict(materials[m]) if m < len(materials) else {'texture': None, 'rgba': (255, 255, 255, 255)}
                md['two_sided'] = True
                materials.append(md)
                two[m] = len(materials) - 1
            M[j] = two[m]
    return P[keep], UV[keep], C[keep], M[keep], G[keep], int((~keep).sum())


def convert(scene, out_path, opts, log=print):
    t0 = time.time()
    P, UV, C, M, G = scene.flatten()
    raw = P.copy()                                 # every surface as the game stores it, for the front/back question at the end
    (P, UV, C, M, G), dec = decals.split(P, UV, C, M, G)
    if opts.get('merge_twins', True):
        P, UV, C, M, G, ntw = merge_twins(P, UV, C, M, G, scene.materials)
        if ntw:
            log('  %s: %d front/back twins drawn as one two-sided triangle' % (scene.name, ntw))
    # untextured materials: the source draws vertex colour x material colour; the DS list only
    # carries vertex colour, so fold the material colour in here (ob01's untextured backing panel
    # is material grey 178 over white vertices and came out pure white)
    for mi, md in enumerate(scene.materials):
        if md.get('texture') is None and tuple(md.get('rgba', (255,) * 4)[:3]) != (255, 255, 255):
            sel = M == mi
            if sel.any():
                C = C.copy() if not C.flags.writeable else C
                mc = np.array(md['rgba'][:3], np.float64) / 255.0
                C[sel, :, :3] = np.clip(np.round(C[sel, :, :3] * mc), 0, 255).astype(C.dtype)
    # untextured surfaces (in SH2 rooms: rare backing panels the source hides in fog/darkness) take
    # the average colour of the textured surfaces within 4 m, so they read as the room around them
    if opts.get('edge_panels', True) and len(P):
        lo_, hi_ = P.reshape(-1, 3).min(0), P.reshape(-1, 3).max(0)
        notex = np.array([m >= len(scene.materials) or scene.materials[m].get('texture') is None for m in M])
        onb = np.zeros(len(P), bool)
        for ax in (0, 2):
            onb |= (np.abs(P[:, :, ax] - lo_[ax]) < 0.05).all(1) | (np.abs(P[:, :, ax] - hi_[ax]) < 0.05).all(1)
        edge = notex
        if scene.name[0] != 'c':                                  # indoors a black panel is black in the game too (behind windows, round the room)
            edge = edge & ~np.isin(M, [i for i, m in enumerate(scene.materials) if m.get('texture') is None and sum(m['rgba'][:3]) == 0])
        if edge.any():
            tmean = {}
            texd = ~notex
            cen = P.mean(1)
            for i in np.flatnonzero(edge):
                near = texd & (np.linalg.norm(cen - cen[i], axis=1) < 4.0)
                if not near.any():
                    continue
                cols = []
                for m in np.unique(M[near]):
                    k = scene.materials[m]['texture']
                    if k not in tmean:
                        tmean[k] = scene.texture_rgba(k)[..., :3].reshape(-1, 3).mean(0)
                    vc = C[near & (M == m), :, :3].reshape(-1, 3).mean(0) / 255.0
                    cols += [tmean[k] * vc] * int((near & (M == m)).sum())
                C[i, :, :3] = np.clip(np.mean(cols, axis=0), 0, 255).astype(C.dtype)
            log('  %s: %d untextured triangles recoloured from their surroundings' % (scene.name, int(edge.sum())))
    orig_tris = len(P)
    orig_verts = scene.vert_count()
    if orig_tris == 0:
        raise ValueError(scene.name + ': no geometry')
    lo, hi = P.reshape(-1, 3).min(0), P.reshape(-1, 3).max(0)
    origin = (lo + hi) / 2
    if opts.get('origin') is not None:          # keep another room's frame (merged tiles keep the main room's coordinates)
        origin = np.array(opts['origin'], dtype=float)
    P = P - origin
    up = _up_sign(P)
    flipped = up < 0
    if flipped:
        P, UV, C = P[:, [0, 2, 1]], UV[:, [0, 2, 1]], C[:, [0, 2, 1]]
        dec = (dec[0][:, [0, 2, 1]], dec[1][:, [0, 2, 1]], dec[2][:, [0, 2, 1]], dec[3], dec[4])
    dec, dec_enc = decals.prepare(scene, (dec[0] - origin, *dec[1:]), log) if len(dec[0]) else (None, None)

    # collision from the full-detail geometry
    solid = G != 2
    ext = P.reshape(-1, 3).max(0) - P.reshape(-1, 3).min(0)
    cell = opts.get('cell') or (0.25 if ext[0] * ext[2] < 1500 else 0.5)   # big outdoor areas: 0.5 m cells
    col = collision.build(P[solid], 1, cell=cell)

    # camera roads (room-local) and the walkable floor points they are sampled from
    roads = []
    for r in scene.roads:
        r = dict(r)
        for k in ('switch', 'road'):
            a = r[k]
            r[k] = {'p0': (a['p0'][0] - origin[0], a['p0'][1] - origin[2]),
                    'p1': (a['p1'][0] - origin[0], a['p1'][1] - origin[2]),
                    'p2': (a['p2'][0] - origin[0], a['p2'][1] - origin[2]),
                    'y': (a['y'][0] - origin[1], a['y'][1] - origin[1])}
        if r['move'] == 4 and r.get('origin'):
            r['origin'] = (r['origin'][0] - origin[0], r['origin'][1] - origin[2])
        roads.append(r)
    walk_pts = []
    for i in range(col['nx'] * col['nz']):
        for f in collision.walkable(col, i):
            walk_pts.append((col['x0'] + (i % col['nx'] + 0.5) * col['cell'], f,
                             col['z0'] + (i // col['nx'] + 0.5) * col['cell']))
    # per-road minimum camera distance (config "cam_min_dist": {road index: metres}): the walker may
    # not get closer to that road's camera (invisible wall: a full-height wall span in the collision
    # cell), and the road's near plane becomes 0.6 x that distance, so what sits between the camera
    # and the walker (walls, posts at the lens) is not drawn and not converted.
    cmd = {int(k): float(v) for k, v in (opts.get('cam_min_dist') or {}).items()}
    blocked = 0
    if cmd and roads:
        for ri, dmin in cmd.items():
            if 0 <= ri < len(roads):
                roads[ri]['near'] = max(0.15, 0.6 * dmin)
        for i in range(col['nx'] * col['nz']):
            fls = collision.walkable(col, i)
            if not fls:
                continue
            x = col['x0'] + (i % col['nx'] + 0.5) * col['cell']
            z = col['z0'] + (i // col['nx'] + 0.5) * col['cell']
            for f in fls:
                ri = camera.pick(roads, x, f, z)
                if ri in cmd:
                    e, t = camera.view(roads[ri], x, f, z, 0.0)
                    if math.dist(e, t) < cmd[ri]:
                        col['walls'][i].append((f + 0.1, f + 2.5))
                        blocked += 1
        walk_pts = []
        for i in range(col['nx'] * col['nz']):
            for f in collision.walkable(col, i):
                walk_pts.append((col['x0'] + (i % col['nx'] + 0.5) * col['cell'], f,
                                 col['z0'] + (i // col['nx'] + 0.5) * col['cell']))
        log('  %s: camera minimum distance: %d floor cells closed' % (scene.name, blocked))
    use_cams = bool(roads) and any(camera.usable(r) for r in roads) and bool(walk_pts)
    far = opts.get('fog_end', 14.0) + 0.5
    cam_info = {'roads': len(roads), 'usable_roads': sum(camera.usable(r) for r in roads)}
    # backdrop: bake the far part into one panorama and remove it from the room
    bd_enc, bd_info = None, None
    bdo = opts.get('backdrop')
    if bdo and use_cams:
        farm = backdrop.far_mask(P, roads, float(bdo.get('beyond', 5.0)))
        if farm.any():
            mats0 = scene.materials
            keys0 = sorted({mats0[m]['texture'] for m in set(int(x) for x in M[farm])
                            if m < len(mats0) and mats0[m]['texture'] is not None}, key=str)
            kix = {k: i for i, k in enumerate(keys0)}
            texs0 = [scene.texture_rgba(k) for k in keys0]
            ttex = np.array([kix.get(mats0[m]['texture'], -1) if m < len(mats0) else -1 for m in M], np.int64)
            fogc = tuple(int(v) * 255 // 31 for v in opts.get('fog', (14, 14, 15)))
            bdo = dict(bdo)
            bdo.setdefault('save', out_path[:-4] + '_backdrop.png')    # stays next to the room (local)
            bviews, bgroups = visibility.views_for(roads, walk_pts, far)
            bd_enc, bd_info = backdrop.bake(P, UV, C, ttex, texs0, farm, roads, bdo, fogc, views=bviews,
                                            groups=bgroups, log=log)
            keep = ~farm
            P, UV, C, M, G = P[keep], UV[keep], C[keep], M[keep], G[keep]

    # drop what no room camera can see, before reduction (the triangle budget goes to seen surfaces)
    if use_cams and opts.get('cam_cull', True):
        sv, nviews = visibility.seen(P, G == 1, roads, walk_pts, far)
        keep = sv.any(0)
        cam_info.update(views=int(nviews.sum()), unseen_dropped=int((~keep).sum()))
        if keep.any():
            P, UV, C, M, G = P[keep], UV[keep], C[keep], M[keep], G[keep]
        log('  %s: cameras see %d of %d triangles (%d views)' % (scene.name, int(keep.sum()), len(keep),
                                                                 int(nviews.sum())))

    holes_ = {}

    def clear_(m):                          # clear texels of a material's picture (the game cuts alpha 0 in solid parts too, see below)
        if m not in holes_:
            k = scene.materials[m]['texture'] if m < len(scene.materials) else None
            a = scene.texture_rgba(k)[..., 3] == 0 if k in scene.textures else None
            holes_[m] = a if a is not None and a.mean() >= .02 else None
        return holes_[m]
    thin = lambda r: (r[4] == 0) & (repair.clear_share(r[1], r[3], clear_) > .45)
    # the game's own cameras (realcam.py): drop what they never see of the neighbours' strip, and later repair what they see missing
    rviews, two = None, (lambda m, g: np.array([md.get('two_sided', False) for md in scene.materials] + [False])[np.minimum(m, len(scene.materials))] | (g == 1))
    if opts.get('real_views') and walk_pts:
        w = np.array(walk_pts)
        core = opts.get('core') and [np.array(v) - origin for v in opts['core']]
        if core:
            w = w[(w[:, 0] >= core[0][0]) & (w[:, 0] <= core[1][0]) & (w[:, 2] >= core[0][2]) & (w[:, 2] <= core[1][2])]
        rid = opts.get('room') or scene.name
        rfog = realcam.fog(rid)
        rviews = realcam.views(opts['game'], rid, origin, w, rfog[2] + .5,
                               max_pos=int(opts.get('view_spots', 60)), margin_deg=0.0)
        blo, bhi = (P.reshape(-1, 3).min(0) + origin, P.reshape(-1, 3).max(0) + origin) if not core else (np.array(opts['core'][0]), np.array(opts['core'][1]))
        sviews = realcam.scenes(origin, blo, bhi, rfog[2] + .5)
        if len(sviews):
            log('  %s: %d views of staged scenes' % (scene.name, len(sviews)))
            rviews = np.concatenate([rviews, sviews]) if len(rviews) else sviews
        # what is thrown away and what is mended is judged from many more spots: 60 left out the corners of a piece (ca25: half a wall missing there)
        mviews = realcam.views(opts['game'], rid, origin, w, rfog[2] + .5, max_pos=int(opts.get('mend_spots', 260)), margin_deg=0.0) if len(rviews) else rviews
        if len(sviews) and len(mviews): mviews = np.concatenate([mviews, sviews])
        if core and len(rviews):
            wide = mviews.copy(); wide[:, 6] += math.radians(14)
            out = (P[:, :, 0].max(1) < core[0][0]) | (P[:, :, 0].min(1) > core[1][0]) | (P[:, :, 2].max(1) < core[0][2]) | (P[:, :, 2].min(1) > core[1][2])
            sv = visibility.seen_from(P, G == 1, wide, 320, 240)
            t_ = thin((P, UV, C, M, G))
            if t_.any():                        # specks lying on the ground do not hide the ground
                n_ = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
                sv |= (n_[:, 1] > .6 * np.linalg.norm(n_, axis=1)) & ~t_ & (G == 0) & visibility.seen_from(P, (G == 1) | t_, wide, 320, 240)
            log('  %s: neighbours: %d triangles, the cameras see %d of them' % (scene.name, int(out.sum()), int((out & sv).sum())))
            k = ~out | sv
            P, UV, C, M, G = P[k], UV[k], C[k], M[k], G[k]
            if len(dec[0]) if dec else False:
                dv = visibility.seen_from(np.concatenate([dec[0]]), np.ones(len(dec[0]), bool), wide, 320, 240)
                do = (dec[0][:, :, 0].max(1) < core[0][0]) | (dec[0][:, :, 0].min(1) > core[1][0]) | (dec[0][:, :, 2].max(1) < core[0][2]) | (dec[0][:, :, 2].min(1) > core[1][2])
                dec = tuple(x[~do | dv] for x in dec)
    tex_of = lambda m: scene.texture_rgba(scene.materials[m]['texture']) if m < len(scene.materials) and scene.materials[m]['texture'] in scene.textures else None
    if rviews is not None and len(rviews) and scene.name[0] not in 'co':
        P, UV, C, M, G = repair.trim_bright((P, UV, C, M, G), rviews, tex_of, log=log)
    (P, UV, C, M, G), switched = decals.split_parts(scene, P, UV, C, M, G)      # pieces the story switches skip the reducer (it ate the small ones)
    # small pieces with see-through pictures (posters, signs, a clock, a grille) skip the reducer too: among thousands of wall triangles it dropped them all
    hung, src = None, None
    few = [m for m in set(M[G == 1].tolist()) if (M == m).sum() <= (300 if scene.name[0] in 'co' else 3000)]      # indoors also the big sheets of grime and shade (hp01): reduced with the walls they sank behind them
    k = np.isin(M, few) & (G == 1)
    if k.any() and opts.get('reduce', True):
        hung = decals.reduce_parts((P[k], UV[k], C[k], M[k], G[k]))
        P, UV, C, M, G = P[~k], UV[~k], C[~k], M[~k], G[~k]
        log('  %s: %d see-through pieces kept beside the reducer (%d triangles)' % (scene.name, len(few), len(hung[0])))
    fence_src = P[:0]
    if opts.get('reduce', True):                  # chain-link fences and railings: large flat sheets the reducer would gnaw to zigzags
        k = repair.sheets(P, M, (G == 0) * repair.clear_share(UV, M, clear_)); fence_src = P[k]
        if k.any():
            f_ = decals.reduce_parts((P[k], UV[k], C[k], M[k], G[k])); n_ = int(k.sum())
            P, UV, C, M, G = P[~k], UV[~k], C[~k], M[~k], G[~k]
            hung = f_ if hung is None else tuple(np.concatenate([a_, b_]) for a_, b_ in zip(hung, f_))
            log('  %s: fences kept beside the reducer: %d -> %d triangles' % (scene.name, n_, len(f_[0])))
    k = repair.save_papers(P, UV, M, G, tex_of) if opts.get('reduce', True) else np.zeros(len(P), bool)
    if k.any():
        pap = (P[k], UV[k], C[k], M[k], G[k]); P, UV, C, M, G = P[~k], UV[~k], C[~k], M[~k], G[~k]
        small_ = simplify.simplify(*pap, 48, border_weight=80.0, tol0=.002, tol1=.01); ar_ = lambda p: np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1).sum()
        if ar_(small_[0]) < .93 * ar_(pap[0]) or ar_(small_[0]) > 1.1 * ar_(pap[0]): small_ = pap
        log('  %s: save paper kept (%d of %d triangles)' % (scene.name, len(small_[0]), int(k.sum())))
        hung = small_ if hung is None else tuple(np.concatenate([a_, b_]) for a_, b_ in zip(hung, small_))
    # polygon reduction
    target = opts.get('max_tris', 3000)
    if scene.name[0] not in 'co' and scene.name != 'er01': target = max(target, min(int(len(P) * float(opts.get('keep_share', .38))), 8000))       # big rooms need more (hp01: 20,000 triangles, 900 of them on the screen)
    info = {}
    if opts.get('reduce', True) and len(P) > target:
        UV = UV.copy(); UV[np.isin(M, [i for i, m in enumerate(scene.materials) if m.get('texture') is None])] = 0
        src = (P, UV, C, M, G)
        bp = repair.big_pieces(P, M, int(target * float(opts.get('big_share', 0.12 if scene.name[0] not in 'co' else 0))))
        whole_ = tuple(x[bp] for x in src); rest_ = tuple(x[~bp] for x in src)
        P, UV, C, M, G = simplify.simplify(*rest_, target - int(bp.sum()), log=info, tol1=float(opts.get('tol1', 0.1)))
        if bp.any():
            log('  %s: %d triangles of small plain pieces kept as they are' % (scene.name, int(bp.sum())))
            P, UV, C, M, G = (np.concatenate([a_, b_]) for a_, b_ in zip((P, UV, C, M, G), whole_))
        st = repair.strays(src, (P, UV, C, M, G), **({} if scene.name[0] in 'co' else dict(step=.12, cell=.12, share=.08)))
        st |= repair.plain_strays(src, (P, UV, C, M, G))
        if st.any():
            ms = np.unique(M[st])
            log('  %s: %d reduced triangles had left the surface: dropped (materials %s)' % (scene.name, int(st.sum()), ms.tolist()))
            P, UV, C, M, G = P[~st], UV[~st], C[~st], M[~st], G[~st]
        if opts.get('repair', True):          # put back what the reducer lost (holes in the ground, posts without feet)
            (P, UV, C, M, G), nrep, arep, aleft = repair.repair(src, (P, UV, C, M, G), int(target * float(opts.get('repair_share', 0.15))),
                                                              core=opts.get('core') and [np.array(v) - origin for v in opts['core']], log=log, thin=thin)
            log('  %s: repair: %d source triangles put back (%.1f m2; %.1f m2 left out)' % (scene.name, nrep, arep, aleft))
        if opts.get('lost_parts', True): P, UV, C, M, G = repair.lost_parts(src, (P, UV, C, M, G), int(opts.get('lost_cap', 400)), log=log)
        if rviews is not None and len(rviews):
            P, UV, C, M, G = repair.by_views(src, (P, UV, C, M, G), mviews, opts.get('view_fog', rfog[:2]), int(opts.get('view_cap', 1500)), two, rounds=3, log=log, thin=thin)[0]
            if int(opts.get('look_cap', 700 if scene.name[0] not in 'co' else 0)): P, UV, C, M, G = repair.by_look(src, (P, UV, C, M, G), rviews, opts.get('view_fog', rfog[:2]), int(opts.get('look_cap', max(900, target // 4))), two,
                                            lambda m: scene.texture_rgba(scene.materials[m]['texture']) if m < len(scene.materials) and scene.materials[m]['texture'] in scene.textures else None, rounds=int(opts.get('look_rounds', 5)), log=log, thin=thin)[0]
        if opts.get('repair', True) and scene.name[0] not in 'co':          # indoors the torch lights the corners: no wall may be there twice
            P, UV, C, M, G = repair.one_surface(src, (P, UV, C, M, G), int(opts.get('one_cap', 1000)), log=log)
            if rviews is not None and len(rviews): P, UV, C, M, G = repair.by_views(src, (P, UV, C, M, G), mviews, opts.get('view_fog', rfog[:2]), 300, two, rounds=1, log=log, thin=thin)[0]
        if dec:
            dec = repair.decals_before(dec, (P, UV, C, M, G), src, log=log, lift=.006)
        if hung:
            hung = repair.decals_before(hung, (P, UV, C, M, G), src, log=log, sinks=False)
    extra = ([decals.reduce_parts(switched)] if len(switched[0]) else []) + ([dec] if dec else []) + ([hung] if hung else [])
    if extra:
        P, UV, C, M, G = (np.concatenate([a] + [e[i] for e in extra]) for i, a in enumerate((P, UV, C, M, G)))
    if src is not None and len(P):                 # last look over everything: nothing may cut through the room
        whole = [src[0], fence_src] + ([switched[0]] if len(switched[0]) else [])
        st = repair.strays((np.concatenate(whole),), (P,), **({} if scene.name[0] in 'co' else dict(step=.12, cell=.12, share=.3))) & (G == 0)
        if st.any():
            log('  %s: %d triangles still away from the surface: dropped' % (scene.name, int(st.sum())))
            P, UV, C, M, G = P[~st], UV[~st], C[~st], M[~st], G[~st]
    if src is not None and len(P):                 # source triangles put back over a reduced one: the same surface twice, lit differently (dark dashes)
        st = repair.copies(P, UV * 256., M, G == 1, big_first=False)
        if st.any():
            log('  %s: %d second copies of a surface dropped' % (scene.name, int(st.sum())))
            P, UV, C, M, G = P[~st], UV[~st], C[~st], M[~st], G[~st]
    if src is not None and opts.get('split_sides', True):      # sheets seen from the front only get lists of their own (tools/oneside.py marks whole lists)
        k = np.nonzero((G != 0) | np.array([m < len(scene.materials) and bool(scene.materials[m].get('two_sided')) for m in M], bool))[0]
        r_ = raw - origin
        sa, ba = repair.twins(P[k], r_[:, [0, 2, 1]] if flipped else r_)
        one = k[sa & ~ba]
        rest = set(M[k[~(sa & ~ba)]].tolist())
        n_ = 0
        for m in sorted(set(M[one].tolist()) & rest):
            if m < len(scene.materials):
                scene.materials.append(dict(scene.materials[m]))
                q = one[M[one] == m]
                M[q] = len(scene.materials) - 1
                n_ += len(q)
        log('  %s: %d of %d see-through triangles show their front only (%d in lists of their own)' % (scene.name, len(one), len(k), n_))
    log('  %s: %d -> %d triangles (%.1fs)' % (scene.name, orig_tris, len(P), time.time() - t0))

    # textures: coverage per texture key in m^2
    area = 0.5 * np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1)
    mats = scene.materials
    cover = {}
    for t, m in enumerate(M):
        k = mats[m]['texture'] if m < len(mats) else None
        if k is not None and k != decals.KEY:
            cover[k] = cover.get(k, 0.0) + area[t]
    used = [k for k in scene.textures if k in cover]
    sources = {k: scene.texture_rgba(k) for k in used}
    orig_tex_bytes = sum(s.shape[0] * s.shape[1] * 4 for s in sources.values())
    # shadows and stains in the transparent group: real translucency (a cut-out would show them as dark panels with hard edges). They get a picture of
    # their own, cut to the part they use, also when solid things share the sheet
    soft = set()
    UV = UV.copy(); M = np.array(M).copy()
    for k in list(sources):
        ids = [i for i, m in enumerate(mats) if m['texture'] == k]
        t1 = np.isin(M, ids) & (G == 1)
        if not t1.any(): continue
        src = sources[k]; h_, w_ = src.shape[:2]
        s_ = (np.arange(8) + .5) / 8; bu, bv = np.meshgrid(s_, s_); in_ = bu + bv < 1; bu, bv = bu[in_], bv[in_]
        uv_ = UV[t1][:, 0, None] * (1 - bu - bv)[None, :, None] + UV[t1][:, 1, None] * bu[None, :, None] + UV[t1][:, 2, None] * bv[None, :, None]
        al_ = src[np.floor(uv_[..., 1] * h_).astype(int) % h_, np.floor(uv_[..., 0] * w_).astype(int) % w_, 3].astype(int); ar_ = np.repeat(area[t1][:, None], al_.shape[1], 1)
        if (ar_ * ((al_ > 24) & (al_ < 230))).sum() <= .25 * max((ar_ * (al_ > 8)).sum(), 1e-9): continue
        nk = '%s soft' % (k,); lo_, hi_ = UV[t1].reshape(-1, 2).min(0), UV[t1].reshape(-1, 2).max(0); wh = np.array([w_, h_]); pic = src
        if (lo_ > -1e-3).all() and (hi_ < 1 + 1e-3).all():                    # not tiled: only the used part, two texels of margin
            p0 = np.floor(lo_ * wh - 2).clip(0, wh - 8).astype(int); p1 = np.minimum(np.ceil(hi_ * wh + 2).astype(int), wh); p1 = np.maximum(p1, p0 + 8)
            pic = src[p0[1]:p1[1], p0[0]:p1[0]]; UV[t1] = (UV[t1] * wh - p0) / (p1 - p0)
        sources[nk] = np.ascontiguousarray(pic).copy(); cover[nk] = float(area[t1].sum()); soft.add(nk)
        for m in ids:
            q = t1 & (M == m)
            if q.any(): md = dict(mats[m]); md['texture'] = nk; mats.append(md); M[q] = len(mats) - 1
        if np.isin(M, ids).any(): cover[k] = max(cover[k] - cover[nk], .01)
        else: del sources[k]
        log('  %s: soft overlay %s, %d triangles, %dx%d of %dx%d' % (scene.name, k, int(t1.sum()), pic.shape[1], pic.shape[0], w_, h_))
    # alpha only matters on transparent-group geometry (opaque textures often keep other data in alpha)
    alpha_keys = {mats[m]['texture'] for m in set(int(x) for x in M[G == 1]) if m < len(mats)}
    # ...except that the game cuts every map texel whose alpha is exactly 0, in the solid pass too (alpha test GREATER, reference 0:
    # 3DS port main.c, PC 0x5b4f10); every other alpha is drawn solid there
    for k, src in list(sources.items()):
        if k in soft: continue
        z = src[..., 3] == 0
        if k not in alpha_keys and z.mean() >= 0.02:
            src = src.copy()
            src[..., 3] = np.where(z, 0, 255)
            sources[k] = src
            alpha_keys.add(k)
    # the backdrop may use 64 KB of the 128 KB the room budget normally leaves free (512 KB banks A-D)
    bd_bytes = max(0, len(bd_enc['data']) - 64 * 1024) if bd_enc else 0
    enc = textures.plan(sources, cover, opts.get('vram', 384 * 1024) - bd_bytes - (len(dec_enc['data']) if dec_enc else 0), opts.get('max_tex', 128),
                        opts.get('psnr_4bpp', 30.0), log, alpha_keys=alpha_keys, use4x4=bool(opts.get('tex4x4')), soft=soft)
    if bd_enc:
        enc['__backdrop__'] = bd_enc      # last texture record; not used by any material
    if dec_enc:
        enc[decals.KEY] = dec_enc
    tex_keys = list(enc)
    tex_index = {k: i for i, k in enumerate(tex_keys)}

    # materials actually used
    mat_ids = sorted(set(int(m) for m in M))
    mat_index = {m: i for i, m in enumerate(mat_ids)}
    mat_rec = []
    for m in mat_ids:
        md = mats[m] if m < len(mats) else {'texture': None, 'rgba': (255, 255, 255, 255)}
        tex = tex_index.get(md['texture'], -1)
        transparent = bool((G[M == m] == 1).any())
        alpha = 31
        if transparent and not (tex >= 0 and (enc[tex_keys[tex]]['cutout'] or enc[tex_keys[tex]].get('decal'))) and not md.get('decal'):
            alpha = 20
        r, g, b, _ = md['rgba']
        mat_rec.append((tex, alpha, (1 if transparent or md.get('two_sided') else 0), rgb15(r, g, b), md.get('part', 0)))

    # per-corner normals AFTER reduction: smooth across welded corners whose faces differ by less
    # than the crease angle (45 deg); hard edges keep their own face normal
    fn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    fl = np.linalg.norm(fn, axis=1, keepdims=True)
    fn = fn / np.maximum(fl, 1e-12)
    keyp = np.round(P.reshape(-1, 3) / 0.002).astype(np.int64)
    _, vid = np.unique(keyp, axis=0, return_inverse=True)
    vid = vid.reshape(-1)
    corner_fn = np.repeat(fn, 3, axis=0)
    corner_w = np.repeat(fl[:, 0], 3)
    order = np.argsort(vid, kind='stable')
    cuts = np.nonzero(np.diff(vid[order]))[0] + 1
    CN = np.zeros((len(P) * 3, 3))
    for grp in np.split(order, cuts):
        f = corner_fn[grp]
        w = corner_w[grp]
        sim = (f @ f.T) > 0.707
        acc = (sim * w[None, :]) @ f
        CN[grp] = acc / np.maximum(np.linalg.norm(acc, axis=1, keepdims=True), 1e-12)
    CN = CN.reshape(-1, 3, 3)

    # position scale: units of 1/2^shift metres in s16
    maxabs = max(float(np.abs(P).max()), 0.01)
    shift = int(min(8, math.floor(math.log2(32000.0 / maxabs))))
    v1w = opts.get('vtx10', True)          # compact (1-word) vertex commands in hardware-light lists
    Pq = Pk = np.round(P * (1 << shift)).astype(np.int64).clip(-32768, 32767)

    # chunks: XZ grid
    csz = opts.get('chunk', 4.0)
    cent = P.mean(1)
    cx = np.floor(cent[:, 0] / csz).astype(int)
    cz = np.floor(cent[:, 2] / csz).astype(int)
    chunks, batches = [], []
    small = np.zeros(len(P), bool)             # under 3 pixels in the original cameras (or never seen): the engine draws these lists last
    if rviews is not None and len(rviews) > 3:
        t_ = thin((P, UV, C, M, G)); w_ = visibility.worth(P, two(M, G), rviews, rfog)
        if t_.any() and not t_.all():           # what lies under loose specks is seen all the same
            w_[~t_] = visibility.worth(P[~t_], two(M, G)[~t_], rviews, rfog)
        small = w_ < 3
        log('  %s: %d of %d triangles hardly show' % (scene.name, int(small.sum()), len(small)))
    n_quads = 0
    hw = bool(opts.get('hwlight'))
    n_strips = n_strip_q = 0
    hw_amb = int(opts.get('ambient', 160))     # baked into the emission (the CPU path scales at run time)
    in_quad = np.zeros(len(P), bool)
    tri_chunk = np.zeros(len(P), np.int32)
    words = []
    base = []
    norms = []
    for key in sorted(set(zip(cx, cz))):
        sel = np.nonzero((cx == key[0]) & (cz == key[1]))[0]
        tri_chunk[sel] = len(chunks)
        pts = P[sel].reshape(-1, 3)
        c = (pts.min(0) + pts.max(0)) / 2
        rad = float(np.linalg.norm(pts - c, axis=1).max())
        b_first = len(batches)
        q_before = n_quads
        pieces = []
        for m, few in sorted(set(zip(M[sel], small[sel]))):       # what fills the picture and what hardly shows never share a list
            allts = sel[(M[sel] == m) & (small[sel] == few)]
            mi = mat_index[int(m)]
            tex = mat_rec[mi][0]
            tsz = np.array((enc[tex_keys[tex]]['w'], enc[tex_keys[tex]]['h']) if tex >= 0 else (8, 8), float)
            quads, singles = (_pair_quads(allts, Pk, P, UV * tsz, cos_max=math.cos(math.radians(opts.get('quad_deg', 10.0)))) if opts.get('quads', True)
                              else ([], list(allts)))
            n_quads += len(quads)
            for q in quads:
                in_quad[q[0]] = in_quad[q[2]] = True
            for k in range(0, len(quads), 256):     # small batches: lighting and budget granularity
                pieces.append((m, quads[k:k + 256], True))
            for k in range(0, len(singles), 256):
                pieces.append((m, singles[k:k + 256], False))
        for m, ts, isq in pieces:
            mi = mat_index[int(m)]
            tex = mat_rec[mi][0]
            tw, th = (enc[tex_keys[tex]]['w'], enc[tex_keys[tex]]['h']) if tex >= 0 else (8, 8)
            start = len(words)
            vfirst = len(base)
            prev = None     # last vertex sent in this list (compact vertex commands)
            if hw:      # diffuse white (the torch colour comes from the light), no ambient
                words += [CMD_DIFAMB, 0x7FFF]
            if hw and isq and opts.get('strips', True):
                uvt = UV * np.array([tw, th], float)
                for strip in _quad_strips(ts, Pq, uvt, C, CN):
                    seq = [strip[0][0], strip[0][1]]
                    for qc in strip:
                        seq += [qc[3], qc[2]]
                    uv = np.array([uvt[qc] for qc in seq])
                    uv = uv - np.floor(uv.min(0) / np.array([tw, th])) * np.array([tw, th])
                    words += [CMD_BEGIN, 3]                 # GL_QUAD_STRIP
                    n_strip_q += len(strip)
                    n_strips += 1
                    for ci, (t, k) in enumerate(seq):
                        words += _hw_vertex(C[t, k], CN[t, k], uv[ci], Pq[t, k], hw_amb, prev if v1w else None)
                        prev = Pq[t, k]
                        base.append(rgb15(*C[t, k][:3]))
                        n = np.clip(np.round(CN[t, k] * 127), -127, 127).astype(int)
                        norms.append((n[0] & 255) | ((n[1] & 255) << 8) | ((n[2] & 255) << 16))
                batches.append((mi, len(ts) | 0xC000, start, len(words) - start, vfirst))
                continue
            words += [CMD_BEGIN, 1 if isq else 0]          # BEGIN_VTXS, GL_QUADS / GL_TRIANGLES
            for item in ts:
                if isq:     # (t, k, s, j): A=t.k, s's opposite corner, B=t.k+1, t's opposite corner
                    t, k0, s2, j0 = item
                    corners = [(t, k0), (s2, (j0 + 2) % 3), (t, (k0 + 1) % 3), (t, (k0 + 2) % 3)]
                    off = UV[t, k0] - UV[s2, (j0 + 1) % 3]
                    uvn = np.array([UV[c] + (off if c[0] == s2 else 0) for c in corners])
                else:
                    corners = [(item, 0), (item, 1), (item, 2)]
                    uvn = UV[item]
                uv = uvn * np.array([tw, th])
                uv = uv - np.floor(uv.min(0) / np.array([tw, th])) * np.array([tw, th])
                # a polygon inside one tile that pokes a few texels past its edge (reduction moved a
                # corner): the DS wraps those texels to the far side of an atlas (ap01 door frame).
                # Pull it back inside; real repeats (span over 3/4 of the tile) are left alone.
                for ax, sz in ((0, tw), (1, th)):
                    lo_, hi_ = uv[:, ax].min(), uv[:, ax].max()
                    if hi_ > sz and hi_ - sz <= 6 and hi_ - lo_ < sz * 0.75:
                        uv[:, ax] = np.minimum(uv[:, ax], sz - 0.5)
                for ci, (t, k) in enumerate(corners):
                    r, g, b, _ = (int(x) for x in C[t, k])
                    col15 = rgb15(r, g, b)
                    s_ = int(np.clip(round(uv[ci, 0] * 16), -32768, 32767)) & 0xFFFF
                    t_ = int(np.clip(round(uv[ci, 1] * 16), -32768, 32767)) & 0xFFFF
                    x, y, z = (int(v) & 0xFFFF for v in Pq[t, k])
                    n = np.clip(np.round(CN[t, k] * 127), -127, 127).astype(int)
                    if hw:
                        words += _hw_vertex(C[t, k], CN[t, k], uv[ci], Pq[t, k], hw_amb, prev if v1w else None)
                        prev = Pq[t, k]
                    else:
                        words += [VTX_CMD, col15, s_ | (t_ << 16), x | (y << 16), z]
                    base.append(col15)
                    norms.append((n[0] & 255) | ((n[1] & 255) << 8) | ((n[2] & 255) << 16))
            batches.append((mi, len(ts) | (0x8000 if isq else 0), start, len(words) - start, vfirst))
        # chunk polygons (a quad = 1): the engine's send budget models polygon/vertex RAM
        chunks.append((tuple(_cm(v) for v in c), _cm(rad) + 1, b_first, len(batches) - b_first,
                       len(sel) - (n_quads - q_before), 0))

    # per road: the chunks its views can see (after reduction)
    mask_words = (len(chunks) + 31) // 32
    road_masks = []
    if use_cams:
        # with the game's own camera in charge these masks only serve the stand-in camera off the roads: everything allowed (it cost 40 % of the time)
        sv2 = np.ones((len(roads), len(P)), bool) if rviews is not None and len(rviews) > 3 else visibility.seen(P, G == 1, roads, walk_pts, far)[0]
        for ri in range(len(roads)):
            m = np.zeros(mask_words * 32, bool)
            m[np.unique(tri_chunk[sv2[ri]])] = True
            road_masks.append(m)
        cam_info['chunks_seen_avg'] = round(float(np.mean([m.sum() for m in road_masks])), 1) if road_masks else 0
        # triangles each road's chunks send (upper bound: the frustum cuts some); the DS draws at most
        # 2048 polygons / 6144 vertices per frame, and a road over that loses whole chunks (holes)
        ctris = np.array([c[4] for c in chunks] + [0] * (mask_words * 32 - len(chunks)))
        road_sent = [int(ctris[m].sum()) for m, r in zip(road_masks, roads) if camera.usable(r)]
        cam_info['road_sent_max'] = max(road_sent) if road_sent else 0
        # the real limit: polygons that face the camera and are on screen (what fills polygon RAM;
        # vertex RAM ~3 per polygon). Measured on the DS (er01): estimate tracks hw polygons.
        if rviews is not None and len(rviews):
            wq, t2 = np.where(in_quad, 0.5, 1.0), two(M, G)
            n = visibility.count_from(np.concatenate([P, P[t2][:, [0, 2, 1]]]), rviews, np.concatenate([wq, wq[t2]]))
            cam_info['real_polys'] = [int(np.median(n)), int(np.percentile(n, 90)), int(n.max())]
            log('  %s: polygons in the real cameras: middle %d, 9 of 10 under %d, most %d' % (scene.name, *cam_info['real_polys']))
        pc = (visibility.poly_counts(P, roads, walk_pts, far, np.where(in_quad, 0.5, 1.0))   # a quad = 1 polygon
              if int(opts.get('road_polys', 1800)) < 9000 else np.zeros(0))
        worst = int(pc.max()) if len(pc) else 0
        cam_info['road_polys_max'] = worst
        cam_info['road_polys'] = [int(v) for v in pc]
        limit = int(opts.get('road_polys', 1800))
        if worst > limit * 1.05 and opts.get('_pass', 0) < 3 and len(P) > 300:
            new = max(300, int(len(P) * (limit / worst) ** 1.1 * 0.97))
            log('  %s: a camera draws %d polygons (limit %d): reducing to %d and converting again' % (
                scene.name, worst, limit, new))
            o2 = dict(opts)
            o2['max_tris'] = new
            o2['_pass'] = opts.get('_pass', 0) + 1
            return convert(scene, out_path, o2, log)

    # DS texture coordinates as stored (per triangle shifted near 0, s16 in 1/16 texel): how many
    # triangles overflow (> 2048 texels across) and get clamped = texture glitches
    tri_tex = np.array([mat_rec[mat_index[int(m)]][0] for m in M], np.int64) if len(M) else np.zeros(0, np.int64)
    tsize = np.array([[enc[tex_keys[k]]['w'], enc[tex_keys[k]]['h']] if k >= 0 else [8, 8] for k in tri_tex],
                     float).reshape(-1, 2)
    uvt = UV * tsize[:, None, :]
    uvt = uvt - np.floor(uvt.min(1, keepdims=True) / tsize[:, None, :]) * tsize[:, None, :]
    uv_over = int((np.abs(uvt) * 16 > 32767).any((1, 2)).sum())
    UVds = np.clip(uvt, -32768 / 16, 32767 / 16) / tsize[:, None, :]
    if opts.get('preview') and (use_cams or os.environ.get('HDK_ORBIT') == '1' or os.environ.get('HDK_FOCUS')):
        from . import render
        pass
        from PIL import Image
        texs = [render.decode_enc(enc[k]) for k in tex_keys]
        fogc = tuple(int(v) * 255 // 31 for v in opts.get('fog', (14, 14, 15)))
        plist = opts['preview']
        if plist == 'roads':      # one view per usable road: the walkable point nearest its switch centre
            plist = []
            WP = np.array(walk_pts)
            for r in roads:
                if not camera.usable(r):
                    plist.append(None)
                    continue
                sw = r['switch']
                cxz = (np.array(sw['p0']) + np.array(sw['p2'])) / 2
                k = int(np.argmin(np.hypot(WP[:, 0] - cxz[0], WP[:, 2] - cxz[1])))
                ex, _, ez = camera.view(r, WP[k, 0], WP[k, 1], WP[k, 2], 0.0)[0]
                plist.append((WP[k, 0], WP[k, 1], WP[k, 2], math.atan2(WP[k, 0] - ex, -(WP[k, 2] - ez))))
        if os.environ.get('HDK_FOCUS'):             # four views around one scene point (x,y,z in metres): HDK_FOCUS=-42.7,-0.8,5.2
            fx_, fy_, fz_ = (float(v) for v in os.environ['HDK_FOCUS'].split(','))
            for gi in range(4):
                ang = gi * math.pi / 2
                e = (fx_ + 7.0 * math.sin(ang), fy_ + 3.5, fz_ + 7.0 * math.cos(ang)); t = (fx_, fy_ + 1.0, fz_)
                ids, bb, zz = render.raster(P, (*e, *t, 0.9, 4 / 3, 0.15, 40.0), 256, 192)
                img, _ = render.shade(P, UVds, C, tri_tex, texs, ids, bb, zz, fog=(fogc, 30.0, 40.0), bg=fogc)
                Image.fromarray(img).resize((512, 384), Image.NEAREST).save(os.path.join(opts.get('preview_dir', '.'), '%s_focus%d.png' % (scene.name, gi)))
            plist = []
        if os.environ.get('HDK_ORBIT') == '1' and not os.environ.get('HDK_FOCUS'):     # survey views: oblique shots from above a 3x3 grid over the walkable area
            WP = np.array(walk_pts); lo, hi = WP.min(0), WP.max(0)
            for gi, (u, v) in enumerate([(a, b) for b in (0.17, 0.5, 0.83) for a in (0.17, 0.5, 0.83)]):
                cx, cz = lo[0] + (hi[0] - lo[0]) * u, lo[2] + (hi[2] - lo[2]) * v
                k = int(np.argmin(np.hypot(WP[:, 0] - cx, WP[:, 2] - cz))); cy = WP[k, 1]
                e = (WP[k, 0], cy + 9.0, WP[k, 2] + 11.0); t = (WP[k, 0], cy + 1.0, WP[k, 2] - 2.0)
                ids, bb, zz = render.raster(P, (*e, *t, 0.9, 4 / 3, 0.15, 60.0), 256, 192)
                img, _ = render.shade(P, UVds, C, tri_tex, texs, ids, bb, zz, fog=(fogc, 40.0, 60.0), bg=fogc)
                Image.fromarray(img).resize((512, 384), Image.NEAREST).save(os.path.join(opts.get('preview_dir', '.'), '%s_orbit%d.png' % (scene.name, gi)))
                log('  orbit %d at (%.1f %.1f %.1f)' % (gi, e[0], e[1], e[2]))
            plist = []
        for pi, pv in enumerate(plist):
            if pv is None:
                continue
            px, py, pz, pa = pv
            ri = camera.pick(roads, px, py, pz)
            e, t = camera.view(roads[ri], px, py, pz, pa)
            cd = math.floor(math.dist(e, t) * 2) / 2
            fs, fe = opts.get('fog_start', 3.0) + cd, opts.get('fog_end', 14.0) + cd
            ids, bb, zz = render.raster(P, (*e, *t, camera.fovy(roads[ri]), 4 / 3, 0.15, fe + 0.5), 256, 192)
            img, _ = render.shade(P, UVds, C, tri_tex, texs, ids, bb, zz, fog=(fogc, fs, fe), bg=fogc)
            path = os.path.join(opts.get('preview_dir', '.'), '%s_preview%d.png' % (scene.name, pi))
            Image.fromarray(img).resize((512, 384), Image.NEAREST).save(path)
            if opts.get('preview_dump'):      # debugging: triangle ids per pixel + the room arrays
                np.save(path[:-4] + '_ids.npy', ids)
                if pi == 0 or not os.path.exists(path[:-4].rsplit('_preview', 1)[0] + '_dump.npz'):
                    np.savez(path[:-4].rsplit('_preview', 1)[0] + '_dump.npz', P=P, UV=UVds, C=C, tri_tex=tri_tex,
                             tsize=tsize)
            log('  preview %s (road %d, eye %s)' % (path, ri, tuple(round(v, 2) for v in e)))

    # spawn: the walkable cell with the most clearance (distance to the nearest non-walkable cell),
    # facing the direction with the longest free run; cameras go to the corners of the walkable area
    nx, nz = col['nx'], col['nz']
    wgrid = np.full((nz, nx), np.nan)
    for i in range(nx * nz):
        fl = collision.walkable(col, i)
        if fl:
            wgrid[i // nx, i % nx] = fl[0]
    ok = ~np.isnan(wgrid)
    walk = [(col['x0'] + (ix + 0.5) * col['cell'], wgrid[iz, ix], col['z0'] + (iz + 0.5) * col['cell'])
            for iz, ix in zip(*np.nonzero(ok))]
    spawn_angle = 0
    if walk:
        dist = np.where(ok, 10 ** 6, 0).astype(np.int64)
        for _ in range(2):   # two-pass chamfer distance transform
            for iz in range(nz):
                for ix in range(nx):
                    if dist[iz, ix]:
                        m = dist[iz, ix]
                        if iz:
                            m = min(m, dist[iz - 1, ix] + 1)
                        if ix:
                            m = min(m, dist[iz, ix - 1] + 1)
                        dist[iz, ix] = m
            for iz in range(nz - 1, -1, -1):
                for ix in range(nx - 1, -1, -1):
                    if dist[iz, ix]:
                        m = dist[iz, ix]
                        if iz < nz - 1:
                            m = min(m, dist[iz + 1, ix] + 1)
                        if ix < nx - 1:
                            m = min(m, dist[iz, ix + 1] + 1)
                        dist[iz, ix] = m
        iz, ix = np.unravel_index(np.argmax(dist), dist.shape)
        sp = np.array([col['x0'] + (ix + 0.5) * col['cell'], wgrid[iz, ix], col['z0'] + (iz + 0.5) * col['cell']])
        best = -1
        for k in range(8):   # angle 0 = facing -z, increasing clockwise seen from above (+x at 90 deg)
            a = k * math.pi / 4
            ddx, ddz = math.sin(a), -math.cos(a)
            run = 0
            while True:
                jx = int(round(ix + ddx * (run + 1)))
                jz = int(round(iz + ddz * (run + 1)))
                if not (0 <= jx < nx and 0 <= jz < nz) or not ok[jz, jx]:
                    break
                run += 1
            if run > best:
                best, spawn_angle = run, k * 4096
        W = np.array(walk)
        wl, wh = W.min(0), W.max(0)
    else:
        sp = np.array([0.0, lo[1] - origin[1], 0.0])
        wl, wh = P.reshape(-1, 3).min(0), P.reshape(-1, 3).max(0)
    ceil_y = min(float(sp[1]) + 2.4, float(P[:, :, 1].max()) - 0.15)
    cams = []
    inset = 0.4
    if walk and (wh[0] - wl[0]) * (wh[2] - wl[2]) > 400:
        # big areas: a grid of camera nodes (every 8 m) over walkable cells, 3 m above the floor
        Wa = np.array(walk)
        for gx in np.arange(wl[0] + 2, wh[0], 8.0):
            for gz in np.arange(wl[2] + 2, wh[2], 8.0):
                d = np.hypot(Wa[:, 0] - gx, Wa[:, 2] - gz)
                k = int(np.argmin(d))
                if d[k] < 2.0 and len(cams) < 96:
                    cams.append(((Wa[k, 0], Wa[k, 1] + 3.0, Wa[k, 2]), (Wa[k, 0], Wa[k, 1] + 1.0, Wa[k, 2] + 1)))
    if not cams:
        for ax, az in ((wl[0] + inset, wl[2] + inset), (wh[0] - inset, wl[2] + inset),
                       (wl[0] + inset, wh[2] - inset), (wh[0] - inset, wh[2] - inset),
                       ((wl[0] + wh[0]) / 2, wl[2] + inset), ((wl[0] + wh[0]) / 2, wh[2] - inset)):
            cams.append(((ax, ceil_y, az), (sp[0], sp[1] + 1.0, sp[2])))

    # ------------------------------------------------------------- pack
    fog = opts.get('fog', (14, 14, 15))
    body = bytearray()

    def align():
        while len(body) % 4:
            body.append(0)

    def put(b):
        align()
        o = HEADER_SIZE + len(body)
        body.extend(b)
        return o

    mat_off = put(b''.join(struct.pack('<hBBHH', t, a, f, c, pt) for t, a, f, c, pt in mat_rec))
    chunk_off = put(b''.join(struct.pack('<3hHHHHH', *c, r, bf, bc, min(nt, 65535), v10)
                             for c, r, bf, bc, nt, v10 in chunks))
    batch_off = put(b''.join(struct.pack('<HHIII', mi, nt, s, n, vf) for mi, nt, s, n, vf in batches))
    list_off = put(np.array(words, '<u4').tobytes())
    base_off = put(np.array(base, '<u2').tobytes())
    put(np.array(norms, '<u4').tobytes())     # normals: s8 x, y, z, pad per vertex, right after base (4-aligned)
    # collision
    pool = []
    cells = []
    for i in range(col['nx'] * col['nz']):
        first = len(pool)
        fl = col['floors'][i]
        wa = col['walls'][i]
        pool += [_cm(y) for y in fl]
        for a, b in wa:
            pool += [_cm(a), _cm(b)]
        cells.append(struct.pack('<I', first | (len(fl) << 24) | (len(wa) << 28)))
    col_off = put(struct.pack('<hhHHHH', _cm(col['x0']), _cm(col['z0']), _cm(col['cell']), col['nx'], col['nz'], 0)
                  + b''.join(cells) + np.array(pool, '<i2').tobytes())
    cam_off = put(b''.join(struct.pack('<6h', *(_cm(v) for v in p), *(_cm(v) for v in t)) for p, t in cams))
    # camera roads (DESIGN.md "Camera roads") and their chunk masks
    def ang(a):
        return int(round(a / (2 * math.pi) * 32768)) & 0xFFFF

    road_recs = []
    for ri, r in enumerate(roads if use_cams else []):
        rec = b''
        for k in ('switch', 'road'):
            a = r[k]
            rec += struct.pack('<8h', *(_cm(v) for v in (*a['p0'], *a['p1'], *a['p2'])),
                               _cm(min(a['y'])), _cm(max(a['y'])))
        rec += struct.pack('<BBBB', r['move'], camera.PRIO.get(r['type'], 0), r['size'],
                           min(255, int(round(r.get('near', 0.0) * 10))))     # near plane, 0.1 m (0 = default)
        rec += struct.pack('<hhHHhH', _cm(min(3.0, max(0.0, r['watch_up']))), _cm(r.get('up', 0.0)),
                           ang(r.get('pitch', 0.0)), ang(r.get('yaw', 0.0)), _cm(min(300.0, r.get('dist', 0.0))),
                           ang(camera.fovy(r)))
        rec += struct.pack('<I', ri * mask_words)
        assert len(rec) == ROAD_SIZE
        road_recs.append(rec)
    road_off = put(b''.join(road_recs))
    mask_bits = b''
    for m in (road_masks if road_recs else []):
        bits = m.reshape(-1, 32).astype(np.uint64) << np.arange(32, dtype=np.uint64)   # chunk w*32+j = bit j of word w
        mask_bits += bits.sum(1).astype('<u4').tobytes()
    mask_off = put(mask_bits)
    bd_off = put(b''.join(struct.pack('<HHhh', int(round(p0 / 360 * 32768)) & 0xFFFF, int(round(p1 / 360 * 32768)) & 0xFFFF,
                                      int(max(-32767, min(32767, tl * 4096))), int(max(-32767, min(32767, th * 4096))))
                          for p0, p1, tl, th in (bd_info['panels'] if bd_enc else [])))
    ds_tex = sum(len(e['data']) for e in enc.values())
    ds_pal = sum(len(e['pal']) for e in enc.values())
    stats = [orig_tris, orig_verts, len(sources), orig_tex_bytes, len(P), len(base), ds_tex, ds_pal,
             scene.dropped_tris, len(chunks), len(batches), 1 if flipped else 0, 0, 0, 0, 0]
    stats_off = put(struct.pack('<16I', *stats))
    # texture records, then the pixel blob last (the engine frees it after the VRAM upload)
    tex_rec_off = put(b'\0' * (16 * len(tex_keys)))
    align()
    pixel_off = HEADER_SIZE + len(body)
    recs = []
    for k in tex_keys:
        e = enc[k]
        d_off = put(e['data'])
        p_off = put(e['pal'])
        recs.append(struct.pack('<HHBBHII', e['w'], e['h'], e['fmt'], 2 if e.get('decal') else 1 if e['cutout'] else 0,
                                len(e['pal']) // 2, d_off, p_off))
    o = tex_rec_off - HEADER_SIZE
    body[o:o + 16 * len(recs)] = b''.join(recs)
    align()
    size = HEADER_SIZE + len(body)
    bbmin = [_cm(v) for v in P.reshape(-1, 3).min(0)]
    bbmax = [_cm(v) for v in P.reshape(-1, 3).max(0)]
    hdr = struct.pack('<4sHHI24s3h3hB3BHHBB3hhH', b'HDKR', VERSION, HEADER_SIZE, size,
                      scene.name.encode()[:23], *bbmin, *bbmax, shift, *fog,
                      _cm(opts.get('fog_start', 3.0)), _cm(opts.get('fog_end', 14.0)),
                      opts.get('ambient', 160), 1 | (2 if opts.get('hwlight') else 0), _cm(sp[0]), _cm(sp[1]), _cm(sp[2]), spawn_angle, 0)
    hdr += struct.pack('<17I', tex_rec_off, len(tex_keys), mat_off, len(mat_rec), chunk_off, len(chunks),
                       batch_off, len(batches), list_off, len(words), base_off, len(base), col_off, cam_off,
                       len(cams), stats_off, pixel_off)
    hdr += struct.pack('<3I', road_off, len(road_recs), mask_off)
    # backdrop: texture index (-1 none), panel count, panel table offset
    hdr += struct.pack('<hHII', tex_index['__backdrop__'] if bd_enc else -1,
                       len(bd_info['panels']) if bd_enc else 0, bd_off, 0)
    assert len(hdr) == HEADER_SIZE, len(hdr)
    with open(out_path, 'wb') as f:
        f.write(hdr + bytes(body))
    rep = {
        'room': scene.name, 'source': scene.source,
        'orig_tris': orig_tris, 'orig_verts': orig_verts, 'orig_textures': len(sources),
        'orig_tex_bytes_rgba8': orig_tex_bytes, 'dropped_decal_tris': scene.dropped_tris,
        'ds_tris': len(P), 'ds_quads': n_quads, 'ds_strips': n_strips, 'ds_strip_quads': n_strip_q, 'ds_polys': len(P) - n_quads, 'ds_verts': len(base), 'reduction': round(orig_tris / max(1, len(P)), 2),
        'ds_tex_bytes': ds_tex, 'ds_pal_bytes': ds_pal,
        'tex': [{'w': e['w'], 'h': e['h'], 'bpp': 4 if e['fmt'] == 3 else 8, 'psnr': round(e['psnr'], 1),
                 'cutout': e['cutout']} for e in enc.values()],
        'chunks': len(chunks), 'batches': len(batches), 'file_bytes': size,
        'ram_after_upload': pixel_off, 'winding_flipped': flipped, 'pos_shift': shift,
        'collision_cells': col['nx'] * col['nz'], 'walkable_cells': len(walk),
        'size_m': [round(float(v), 2) for v in (hi - lo)], 'seconds': round(time.time() - t0, 1),
        'collapse_rejected': info.get('collapse_rejected', 0),
        'cameras': cam_info, 'backdrop': bd_info, 'cells_closed_by_camera': blocked, 'uv_overflow_tris': uv_over,
        'fog': list(fog), 'fog_start': opts.get('fog_start', 3.0), 'fog_end': opts.get('fog_end', 14.0),
    }
    with open(out_path + '.json', 'w') as f:
        json.dump(rep, f, indent=1)
    return rep
