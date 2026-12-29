"""Offline textured renderer (CPU): what a converted room should look like from one camera view.

Used for (1) previews to tell data problems from DS hardware problems, and (2) baking backdrops.
Shading model = the DS's: nearest texel (wrapped) x vertex colour, colour-0 cut-out, linear fog
with the engine's smoothstep curve. Rasterising is done by vis.c (hdk_render).
"""
import ctypes
import math

import numpy as np

from . import visibility


def decode_enc(e):
    """DS-encoded texture (textures.plan entry) -> RGBA uint8 (h, w, 4)."""
    w, h = e['w'], e['h']
    if e['fmt'] == 5:   # 4x4 compressed: the encoder keeps its own decoded picture
        out = np.full((h, w, 4), 255, np.uint8)
        out[..., :3] = e['preview']
        return out
    pal = np.frombuffer(e['pal'], '<u2')
    rgb = np.stack([(pal & 31), (pal >> 5) & 31, (pal >> 10) & 31], 1).astype(np.uint16) * 255 // 31
    raw = np.frombuffer(e['data'], np.uint8)
    if e['fmt'] == 3:   # 4 bpp, low nibble first
        idx = np.empty(len(raw) * 2, np.uint8)
        idx[0::2] = raw & 15
        idx[1::2] = raw >> 4
    else:
        idx = raw
    idx = idx[:w * h].reshape(h, w)
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = rgb[np.minimum(idx, len(rgb) - 1)]
    out[..., 3] = 255
    if e.get('cutout'):
        out[idx == 0, 3] = 0
    return out


def raster(P, view, W, H, skip=None, peel=None):
    lib = visibility._load()
    lib.hdk_render.restype = ctypes.c_int
    tri = np.ascontiguousarray(P, np.float32)
    vw = np.array(view, np.float32)
    ids = np.empty(W * H, np.int32)
    bb = np.empty(W * H * 2, np.float32)
    zz = np.empty(W * H, np.float32)
    sk = None if skip is None else np.ascontiguousarray(skip, np.uint8)
    lib.hdk_render(tri.ctypes.data_as(ctypes.c_void_p), None if sk is None else sk.ctypes.data_as(ctypes.c_void_p),
                   ctypes.c_int(len(P)), vw.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(W), ctypes.c_int(H),
                   ids.ctypes.data_as(ctypes.c_void_p), bb.ctypes.data_as(ctypes.c_void_p),
                   zz.ctypes.data_as(ctypes.c_void_p),
                   None if peel is None else np.ascontiguousarray(peel, np.float32).ctypes.data_as(ctypes.c_void_p))
    return ids.reshape(H, W), bb.reshape(H, W, 2), zz.reshape(H, W)


def shade(P, UV, C, tri_tex, texs, ids, bb, zz, fog=None, bg=(0, 0, 0)):
    """tri_tex: (T,) texture index per triangle (-1 none); texs: list of RGBA arrays. UV in texture repeats. fog = (rgb 0..255, start, end) in metres
    of camera distance. -> (H, W, 3) uint8, coverage mask"""
    H, W = ids.shape
    out = np.zeros((H, W, 3), np.float32)
    out[:] = bg
    hit = ids >= 0
    t = ids[hit]
    b0, b1 = bb[..., 0][hit], bb[..., 1][hit]
    b2 = 1 - b0 - b1
    uv = UV[t, 0] * b0[:, None] + UV[t, 1] * b1[:, None] + UV[t, 2] * b2[:, None]
    col = (C[t, 0, :3] * b0[:, None] + C[t, 1, :3] * b1[:, None] + C[t, 2, :3] * b2[:, None]) / 255.0
    rgb = np.ones((len(t), 3), np.float32)
    alpha = np.ones(len(t), bool)
    tk = tri_tex[t]
    for k in np.unique(tk):
        if k < 0:
            continue
        tex = texs[k]
        sel = tk == k
        h, w = tex.shape[:2]
        u = np.floor(uv[sel, 0] * w).astype(np.int64) % w
        v = np.floor(uv[sel, 1] * h).astype(np.int64) % h
        texel = tex[v, u]
        rgb[sel] = texel[:, :3] / 255.0
        alpha[sel] = texel[:, 3] >= 128           # same cut-out rule as the DS encoder (textures.py)
    px = rgb * col
    if fog is not None:
        frgb, fs, fe = fog
        d = 1.0 / np.maximum(zz[hit], 1e-6)
        f = np.clip((d - fs) / max(1e-3, fe - fs), 0, 1)
        f = f * f * (3 - 2 * f)
        px = px * (1 - f[:, None]) + np.array(frgb, np.float32)[None, :] / 255.0 * f[:, None]
    full = out.reshape(-1, 3)
    idx = np.flatnonzero(hit.reshape(-1))
    full[idx[alpha]] = np.clip(px[alpha] * 255, 0, 255)
    cover = np.zeros(H * W, bool)
    cover[idx[alpha]] = True
    return out.astype(np.uint8), cover.reshape(H, W)
