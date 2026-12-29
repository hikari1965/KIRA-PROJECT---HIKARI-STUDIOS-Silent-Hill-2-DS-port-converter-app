"""Backdrop: bake the far part of a room into one cylindrical panorama texture.

Geometry farther than `beyond` metres from every usable camera switch area (the play area) is
rendered from the play-area centre at eye height, at source texture quality, into a panorama
texture, then removed from the room. The engine draws it without fog, around the camera, before the
room. Uncovered texels are transparent (the fog/clear colour shows).

The texture is split into N panels of equal texture width; each panel covers its own azimuth range
and its own height range (tan(pitch) bottom/top). Panel boundaries follow the room cameras' needs:
directions seen by narrow (telephoto) cameras get more texels per degree, and each panel only covers
the heights its cameras can see. Each panel is rendered as one perspective view, resampled to exact
azimuth columns / tan(pitch) rows; cut-out textures are handled by depth peeling (up to 16 layers).
"""
import math

import numpy as np
from PIL import Image

from . import camera, render, textures


def far_mask(P, roads, beyond):
    rs = [r for r in roads if camera.usable(r)]
    # a triangle is far only when all three corners are (big near slopes must not be baked)
    pts = P.reshape(-1, 3)
    key = np.round(pts[:, [0, 2]] / 0.05).astype(np.int64)
    uk, inv = np.unique(key, axis=0, return_inverse=True)
    du = np.array([min(camera.rect_dist(r['switch'], x * 0.05, z * 0.05) for r in rs) for x, z in uk])
    return (du[inv.reshape(-1)].reshape(-1, 3) > beyond).all(1)


def centre(roads, P):
    rs = [r for r in roads if camera.usable(r)]
    pts = np.array([r['switch'][k] for r in rs for k in ('p0', 'p1', 'p2')])
    cx, cz = pts.mean(0)
    floor = float(np.median([min(r['switch']['y']) for r in rs]))
    return np.array([cx, floor + 1.7, cz])


def demand(views, span_start, span, nbins):
    """Per 1-degree bin over the span: needed texels per degree, and the tan(pitch) range seen."""
    d = views[:, 3:6] - views[:, 0:3]
    az = np.degrees(np.arctan2(d[:, 0], -d[:, 2]))
    pit = np.arctan2(d[:, 1], np.hypot(d[:, 0], d[:, 2]))
    vf = views[:, 6] / 2                                               # half vertical fov (rad)
    hf = np.degrees(np.arctan(np.tan(vf) * views[:, 7]))              # half horizontal fov (deg)
    dens = np.zeros(nbins)
    tlo = np.full(nbins, np.inf)
    thi = np.full(nbins, -np.inf)
    b = np.arange(nbins) + 0.5
    for a0, h, p, v in zip(az, hf, pit, vf):
        rel = np.mod(span_start + b - (a0 - h - 2), 360)
        cov = rel <= 2 * h + 4
        if not cov.any():
            continue
        dens[cov] = np.maximum(dens[cov], 256.0 / (2 * h))
        lo, hi = math.tan(max(-1.3, p - v - 0.05)), math.tan(min(1.3, p + v + 0.05))
        tlo[cov] = np.minimum(tlo[cov], lo)
        thi[cov] = np.maximum(thi[cov], hi)
    return dens, tlo, thi


def bake(P, UV, C, tri_tex, texs, far, roads, opts, fog_rgb, views=None, groups=None, log=print):
    """-> (encoded texture dict, info dict with 'panels' [(az0, az1, tan_lo, tan_hi)]) or (None, info).
    opts 'centre_road': paint from that camera road's median camera position (a backdrop is only
    right near the point it was painted from: pick the road of the room's main long shot)."""
    if far.sum() == 0:
        return None, {'far_tris': 0}
    c = centre(roads, P)
    cr = opts.get('centre_road')
    if cr is not None and views is not None and groups is not None and (groups == int(cr)).any():
        c = np.median(views[groups == int(cr), 0:3], axis=0).astype(float)
    Pf, UVf, Cf, Tf = P[far], UV[far], C[far], tri_tex[far]
    rel = Pf.reshape(-1, 3) - c
    az = np.degrees(np.arctan2(rel[:, 0], -rel[:, 2]))           # 0 = -z, 90 = +x (engine angle)
    tanp = rel[:, 1] / np.maximum(np.hypot(rel[:, 0], rel[:, 2]), 0.1)
    g_lo, g_hi = float(np.percentile(tanp, 0.5)), float(np.percentile(tanp, 99.8))
    # azimuth span: the smallest arc holding all far vertices (with a little margin)
    a = np.sort(np.mod(az, 360))
    gaps = np.diff(np.concatenate([a, a[:1] + 360]))
    g = int(np.argmax(gaps))
    start = float(a[(g + 1) % len(a)]) - 3
    span = min(360.0, 360 - float(gaps[g]) + 6)
    nb = int(math.ceil(span))
    if views is not None and len(views):
        dens, tlo, thi = demand(views, start, span, nb)
    else:
        dens, tlo, thi = np.zeros(nb), np.full(nb, np.inf), np.full(nb, -np.inf)
    floor_d = max(1.0, 0.25 * dens.max()) if dens.max() > 0 else 1.0
    dens = np.maximum(dens, floor_d)                                 # unseen directions still get a few texels
    tlo = np.where(np.isfinite(tlo), tlo, g_lo)
    thi = np.where(np.isfinite(thi), thi, g_hi)
    tlo, thi = np.maximum(tlo, g_lo), np.minimum(thi, g_hi)
    bad = thi <= tlo + 0.02
    tlo[bad], thi[bad] = g_lo, max(g_hi, g_lo + 0.05)
    N = int(opts.get('panels', 16))
    cum = np.concatenate([[0], np.cumsum(dens)])
    edges = [start]
    for i in range(1, N):
        k = int(np.searchsorted(cum, cum[-1] * i / N))
        edges.append(start + min(nb, max(1, k)) * span / nb)
    edges.append(start + span)
    edges = np.maximum.accumulate(np.array(edges))
    W = int(opts.get('w', 1024))
    H = int(opts.get('h', 256))
    SS = 2
    cw = W // N                                                       # texture columns per panel
    img = np.zeros((H * SS, W * SS, 4), np.uint8)
    panels = []
    for i in range(N):
        p0, p1 = float(edges[i]), float(edges[i + 1])
        if p1 - p0 < 0.25:
            p1 = p0 + 0.25
        b0, b1 = int((p0 - start) * nb / span), max(int((p0 - start) * nb / span) + 1, int(math.ceil((p1 - start) * nb / span)))
        tl, th = float(tlo[b0:b1].min()), float(thi[b0:b1].max())
        panels.append((p0, p1, tl, th))
        a0 = (p0 + p1) / 2
        half_deg = (p1 - p0) / 2
        half = math.tan(math.radians(half_deg)) * 1.05
        tmax = max(abs(tl), abs(th)) / math.cos(math.radians(half_deg)) * 1.03
        ocols, orows = cw * SS, H * SS
        vwpx = int(ocols * 1.3) + 2
        vh = int(min(4096, orows * 2 * tmax / max(0.02, th - tl) * 1.1)) + 2
        ar = math.radians(a0)
        tgt = c + np.array([math.sin(ar), 0, -math.cos(ar)])
        aspect = half / tmax
        peel, rgb, cover = None, None, None
        for _ in range(int(opts.get('peel', 16))):        # stacked cut-out cards (tree crowns) need many layers
            ids, bb, zz = render.raster(Pf, (*c, *tgt, 2 * math.atan(tmax), aspect, 0.1, 500.0), vwpx, vh, peel=peel)
            if not (ids >= 0).any():
                break
            lr, lc = render.shade(Pf, UVf, Cf, Tf, texs, ids, bb, zz)
            if rgb is None:
                rgb, cover = lr.copy(), lc.copy()
            else:
                fill = ~cover & lc
                rgb[fill] = lr[fill]
                cover |= lc
                if not fill.any() and not (~cover & (ids >= 0)).any():
                    break                                    # every hit pixel is solid: nothing left to peel
            peel = zz.copy()
            peel[ids < 0] = 0
        if rgb is None:
            continue
        col_az = p0 + (np.arange(ocols) + 0.5) / ocols * (p1 - p0) - a0
        x = np.tan(np.radians(col_az))
        px = np.clip(((x / half) + 1) * 0.5 * vwpx, 0, vwpx - 1).astype(int)
        rows_t = th - (np.arange(orows) + 0.5) / orows * (th - tl)
        y = rows_t[:, None] / np.cos(np.radians(col_az))[None, :]
        py = np.clip((1 - y / tmax) * 0.5 * vh, 0, vh - 1).astype(int)
        img[:, i * ocols:(i + 1) * ocols, :3] = rgb[py, px[None, :]]
        img[:, i * ocols:(i + 1) * ocols, 3] = np.where(cover[py, px[None, :]], 255, 0)
    haze = float(opts.get('haze', 0.35))
    f = img[..., :3].astype(np.float32) * (1 - haze) + np.array(fog_rgb, np.float32) * haze
    img[..., :3] = f.clip(0, 255).astype(np.uint8)
    out = np.array(Image.fromarray(img, 'RGBA').resize((W, H), Image.BOX))
    out[..., 3] = np.where(out[..., 3] >= 128, 255, 0)
    if opts.get('save'):
        Image.fromarray(out, 'RGBA').save(opts['save'])
    enc = textures.encode(out, W, H, True, force_bpp=4)
    info = {'far_tris': int(far.sum()), 'centre': [round(float(v), 2) for v in c], 'az_start': round(start, 1),
            'az_span': round(span, 1), 'w': W, 'h': H, 'bpp': 4, 'psnr': round(enc['psnr'], 1),
            'panels': [[round(p0, 2), round(p1, 2), round(tl, 4), round(th, 4)] for p0, p1, tl, th in panels]}
    widths = [p1 - p0 for p0, p1, _, _ in panels]
    log('  backdrop: %d far triangles -> %dx%d 4 bpp, %d panels over %.0f deg (%.1f-%.1f deg each), psnr %.1f' % (
        info['far_tris'], W, H, N, span, min(widths), max(widths), enc['psnr']))
    return enc, info
