"""Textures to DS formats under a VRAM budget.

DS texture formats used (GBATEK "DS 3D Texture Formats"):
  3 = 16-colour paletted (4 bpp), 4 = 256-colour paletted (8 bpp), 5 = 4x4 compressed (opt-in:
  texel words + palette-index halfwords in `data`, block palettes in `pal`; tex4x4.py). Palette colour 0 can be made
  transparent (cutout alpha). Palettes are RGB15 and go to texture-palette VRAM.
Sizes are powers of two from 8 to 1024 per side.

Choice per texture:
  - size: start at min(source, max_size); while the total is over budget, halve the texture that
    has the most texels per square metre of world surface it covers (the least visible loss).
  - depth: 4 bpp if a 16-colour version is close enough to the 256-colour one (PSNR >= psnr_4bpp),
    else 8 bpp.
"""
import numpy as np
from PIL import Image

FMT_PAL16, FMT_PAL256, FMT_4X4 = 3, 4, 5
PAL_VRAM = 60 * 1024       # texture-palette VRAM the engine maps (bank E, 64 KB) minus a margin


def _pow2_floor(n):
    p = 8
    while p * 2 <= n:
        p *= 2
    return p


def shrink(rgba, w, h, cutout):
    """smaller picture. Pictures with clear texels: every 8x8 block keeps the share of solid texels it had (bars, rungs, wires and reeds thinner
    than a texel used to vanish, blinds let more light through), and colours come from the solid texels only (no fringe of the clear area's colour)"""
    H0, W0 = rgba.shape[:2]
    if w >= W0 and h >= H0:
        return np.asarray(Image.fromarray(rgba, 'RGBA').resize((w, h), Image.NEAREST))
    out = np.array(Image.fromarray(rgba, 'RGBA').resize((w, h), Image.LANCZOS))
    if not cutout:
        return out
    box = lambda a: np.asarray(Image.fromarray(a.astype(np.float32), 'F').resize((w, h), Image.BOX))
    solid = rgba[..., 3] >= 128
    A = box(solid)
    col = np.stack([box(rgba[..., c] * solid) for c in range(3)], -1) / np.maximum(A, 1e-4)[..., None]
    k = (A > 0.01) & (A < 0.99)                                  # inside solid parts the sharper filter stays
    out[k, :3] = np.clip(col[k], 0, 255)
    keep = np.zeros((h, w), bool)
    for y in range(0, h, 8):
        for x in range(0, w, 8):
            b = A[y:y + 8, x:x + 8]
            n = int(round(float(b.sum())))
            if n:
                keep[y:y + 8, x:x + 8].flat[np.argsort(-b, axis=None, kind='stable')[:n]] = True
    out[..., 3] = np.where(keep, 255, 0)
    return out


def _quantize(rgba, w, h, colors, cutout):
    a = shrink(rgba, w, h, cutout)
    opaque = a[:, :, 3] >= 128 if cutout else np.ones((h, w), bool)
    rgb = Image.fromarray(np.ascontiguousarray(a[:, :, :3]), 'RGB')
    n = colors - 1 if cutout else colors
    q = rgb.quantize(colors=n, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    idx = np.asarray(q).astype(np.int32)
    pal = np.array(q.getpalette()[:3 * n], np.int32).reshape(-1, 3)
    if len(pal) < n:
        pal = np.vstack([pal, np.zeros((n - len(pal), 3), np.int32)])
    if cutout:
        idx = np.where(opaque, idx + 1, 0)
        pal = np.vstack([[255, 0, 255], pal])
    recon = pal[idx]
    err = (recon - a[:, :, :3].astype(np.int32))[opaque]
    mse = float((err ** 2).mean()) if err.size else 0.0
    psnr = 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse)
    return idx.astype(np.uint8), pal, psnr


def _rgb15(pal):
    p = ((np.asarray(pal, int) * 31 + 127) // 255).clip(0, 31)
    return (p[:, 0] | (p[:, 1] << 5) | (p[:, 2] << 10)).astype('<u2')


def encode(rgba, w, h, cutout, psnr_4bpp=30.0, force_bpp=None, use4x4=False):
    """-> dict(fmt, w, h, data bytes, pal bytes, psnr). use4x4: also try the DS 4x4 compressed
    format (tex4x4.py) and keep it when clearly better: >= 2 dB over 16 colours, or >= 35 dB and
    smaller than 256 colours."""
    base = _encode_pal(rgba, w, h, cutout, psnr_4bpp, force_bpp)
    if not use4x4 or force_bpp or w < 8 or h < 8:
        return base
    from . import tex4x4
    img = shrink(rgba, w, h, cutout)
    e4 = tex4x4.encode(img, w, h, cutout)
    b4 = len(e4['texel']) + len(e4['index'])
    bb = len(base['data'])
    if (base['fmt'] == FMT_PAL16 and e4['psnr'] >= base['psnr'] + (-1.0 if w * h >= 64 * 64 else 2.0)) or \
       (base['fmt'] == FMT_PAL256 and e4['psnr'] >= 35.0 and b4 + len(e4['pal']) < bb + len(base['pal'])):
        return {'fmt': FMT_4X4, 'w': w, 'h': h, 'data': e4['texel'] + e4['index'], 'pal': e4['pal'],
                'psnr': e4['psnr'], 'cutout': cutout, 'alt': base,
                'preview': np.clip(e4['rgb'], 0, 255).astype(np.uint8)}
    return base


def _encode_soft(rgba, w, h):
    """DS format A3I5: 32 colours, 8 levels of opacity"""
    al = rgba[..., 3:].astype(np.float32) / 255
    pm = np.concatenate([rgba[..., :3] * al, rgba[..., 3:]], 2)
    t = np.stack([np.asarray(Image.fromarray(pm[..., c].astype(np.float32)).resize((w, h), Image.BOX)) for c in range(4)], -1)
    al = t[..., 3:] / 255
    rgb = np.where(al > .004, t[..., :3] / np.maximum(al, .004), 0).clip(0, 255)
    op = al[..., 0] > .06
    flat = rgb[op] if op.any() else np.zeros((1, 3))
    q = Image.fromarray(flat.reshape(1, -1, 3).astype(np.uint8)).quantize(32, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = np.array((q.getpalette() + [0] * 96)[:96], int).reshape(32, 3)
    idx = np.zeros((h, w), int)
    if op.any():
        idx[op] = np.asarray(q).reshape(-1)
    a3 = np.clip(np.round(al[..., 0] * 7), 0, 7).astype(int)
    return {'fmt': 1, 'w': w, 'h': h, 'data': (idx | a3 << 5).astype(np.uint8).tobytes(), 'pal': _rgb15(pal).tobytes(), 'psnr': 30.0,
            'cutout': False, 'decal': True, 'preview': rgb.astype(np.uint8)}


def _encode_pal(rgba, w, h, cutout, psnr_4bpp=30.0, force_bpp=None):
    cand = []
    if force_bpp in (None, 4):
        cand.append((FMT_PAL16,) + _quantize(rgba, w, h, 16, cutout))
    if force_bpp in (None, 8) and not (force_bpp is None and cand[0][3] >= psnr_4bpp):
        cand.append((FMT_PAL256,) + _quantize(rgba, w, h, 256, cutout))
    fmt, idx, pal, psnr = cand[-1]
    if fmt == FMT_PAL16:
        flat = idx.reshape(-1)
        data = (flat[0::2] | (flat[1::2] << 4)).astype(np.uint8).tobytes()
        pal = np.vstack([pal, np.zeros((16 - len(pal), 3), np.int32)]) if len(pal) < 16 else pal
    else:
        data = idx.tobytes()
        pal = np.vstack([pal, np.zeros((256 - len(pal), 3), np.int32)]) if len(pal) < 256 else pal[:256]
    return {'fmt': fmt, 'w': w, 'h': h, 'data': data, 'pal': _rgb15(pal).tobytes(), 'psnr': psnr,
            'cutout': cutout}


def tex_bytes(w, h, bpp):
    return w * h * bpp // 8


def plan(sources, coverage, budget, max_size=128, psnr_4bpp=30.0, log=print, alpha_keys=None, use4x4=False, soft=()):
    """sources: {key: rgba (h,w,4)}; coverage: {key: world m^2}; -> {key: encoded dict}."""
    sizes = {}
    softs = {id(sources[k]) for k in soft}
    hard = globals()['encode']
    for k, img in sources.items():
        h, w = img.shape[:2]
        m = min(max_size, 128) if k in soft else max_size
        sizes[k] = [min(_pow2_floor(w), m), min(_pow2_floor(h), m)]
    cut = {k: bool((img[:, :, 3] < 128).mean() > 0.01) and (alpha_keys is None or k in alpha_keys)
           for k, img in sources.items()}

    def encode(rgba, w, h, *a, **o):
        return _encode_soft(rgba, w, h) if id(rgba) in softs else hard(rgba, w, h, *a, **o)

    def enc_all():
        return {k: encode(sources[k], sizes[k][0], sizes[k][1], cut[k], psnr_4bpp, use4x4=use4x4) for k in sources}

    out = enc_all()
    for _ in range(64):
        total = sum(len(e['data']) + len(e['pal']) for e in out.values())
        if total <= budget:
            break
        # halve the texture with the most texels per m^2 covered
        best, bk = None, None
        for k in sources:
            w, h = sizes[k]
            if w * h <= 16 * 16:
                continue
            dens = (w * h) / max(coverage.get(k, 0.0), 0.05)
            if best is None or dens > best:
                best, bk = dens, k
        if bk is None:
            break
        w, h = sizes[bk]
        if w >= h:
            sizes[bk][0] //= 2
        if h >= w:
            sizes[bk][1] //= 2
        out[bk] = encode(sources[bk], sizes[bk][0], sizes[bk][1], cut[bk], psnr_4bpp, use4x4=use4x4)
    # 4x4 palettes are large: keep all palettes inside the engine's palette VRAM
    # (water filling: small palettes stay whole, all larger ones get the same share; before, the largest fell back to 16 colours)
    big = {k: len(e['pal']) for k, e in out.items() if e['fmt'] == FMT_4X4}
    room = PAL_VRAM - sum(len(e['pal']) for e in out.values() if e['fmt'] != FMT_4X4)
    if sum(big.values()) > room:
        from . import tex4x4
        left, cap = room, 0
        for i, n in enumerate(sorted(big.values())):
            cap = left // (len(big) - i)
            if n > cap: break
            left -= n
        cap = cap // 16 * 16
        for k, n in big.items():
            if n <= cap: continue
            w, h = out[k]['w'], out[k]['h']
            e4 = tex4x4.encode(shrink(sources[k], w, h, cut[k]), w, h, cut[k], colours=cap // 2)
            log('    picture %s: %d -> %d colours, %.1f dB (16 colours: %.1f)' % (k, n // 2, len(e4['pal']) // 2, e4['psnr'], out[k]['alt']['psnr']))
            if e4['psnr'] < out[k]['alt']['psnr']: out[k] = out[k]['alt']; continue
            out[k] = dict(out[k], data=e4['texel'] + e4['index'], pal=e4['pal'], psnr=e4['psnr'], preview=np.clip(e4['rgb'], 0, 255).astype(np.uint8))
    return out
