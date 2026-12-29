"""HIKARI DEMAKE KIT - DS 4x4 compressed textures with a FIXED number of block palettes (tex4x4.py makes one per kind of block, which can fill the
palette memory; figures and other small things have to live with 1 or 2 KB). GPL-3.0-or-later.
The palettes are learned from the picture: every 4x4 block looks for the palette that suits it best, every palette moves to the colours of its blocks,
until it settles. Two shapes are tried, the better one is kept: palettes of 4 free colours (mode 2; blocks with cut-out texels use 3 of them, mode 0)
and palettes of 2 colours with two mixes between them (mode 3), twice as many in the same memory."""
import ctypes, os
import numpy as np
try: _C = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), '_fit.so')).fit; _C.restype = None
except OSError: _C = None                       # not built: the same in numpy, forty times slower

def _q(c): return np.clip(np.round(c / 255 * 31), 0, 31) * 255 / 31

def _blocks(a, h, w): return a.reshape(h // 4, 4, w // 4, 4, -1).swapaxes(1, 2).reshape(h * w // 16, 16, -1)

def _full(S, mode): return S if mode == 2 else np.stack([S[:, 0], S[:, 1], (S[:, 0] * 5 + S[:, 1] * 3) / 8, (S[:, 0] * 3 + S[:, 1] * 5) / 8], 1)

def _fit(B, cut, F, chunk=512):
    """per block: best palette, colour numbers, error (cut texels cost nothing; a block with cut texels may not use colour 3)"""
    if _C and len(F):
        B, F = np.ascontiguousarray(B, float), np.ascontiguousarray(F, float); cut = np.ascontiguousarray(cut, np.uint8); n = len(B); best = np.zeros(n, np.int64); ix = np.zeros((n, 16), np.int64); er = np.zeros(n); p = ctypes.c_void_p
        _C(B.ctypes.data_as(p), cut.ctypes.data_as(p), ctypes.c_long(n), F.ctypes.data_as(p), ctypes.c_long(len(F)), best.ctypes.data_as(p), ix.ctypes.data_as(p), er.ctypes.data_as(p)); return best, ix, er
    n = len(B); best = np.zeros(n, int); ix = np.zeros((n, 16), int); er = np.zeros(n); has = cut.any(1)
    for i in range(0, n, chunk):
        d = ((B[i:i + chunk, None, :, None] - F[None, :, None]) ** 2).sum(-1)                 # block, palette, texel, colour
        d[has[i:i + chunk], :, :, 3] = 1e9
        k = d.argmin(-1); e = np.where(cut[i:i + chunk, None], 0, np.take_along_axis(d, k[..., None], -1)[..., 0]).sum(-1)
        b = e.argmin(1); best[i:i + chunk] = b; er[i:i + chunk] = e[np.arange(len(b)), b]; ix[i:i + chunk] = k[np.arange(len(b)), b]
    return best, ix, er

def _train(B, cut, use, n, mode, rounds, rng):
    T = B[use]; C = cut[use]; m = np.where(C[..., None], np.nan, T); mean = np.nan_to_num(np.nanmean(m, 1)); d = np.where(C[..., None], 0, T - mean[:, None])
    ax = np.linalg.svd(d, full_matrices=False)[2][:, 0]; p = (d * ax[:, None]).sum(-1); lo, hi = p.min(1), p.max(1)
    sg = np.where(ax.sum(1) < 0, -1, 1); lo, hi = np.where(sg > 0, lo, hi), np.where(sg > 0, hi, lo)
    f = np.concatenate([mean + ax * lo[:, None], mean + ax * hi[:, None]], 1)                 # the two ends of every block's colours
    c = f[rng.choice(len(f), min(n, len(f)), replace=False)]
    for _ in range(8):
        a = ((f[:, None] - c[None]) ** 2).sum(-1).argmin(1)
        for k in range(len(c)):
            c[k] = f[a == k].mean(0) if (a == k).any() else f[rng.integers(len(f))]
    e0, e1 = c[:, :3], c[:, 3:]; S = np.stack([e0, e1], 1) if mode == 3 else np.stack([e0, e0 + (e1 - e0) / 3, e0 + (e1 - e0) * 2 / 3, e1], 1); S = _q(S)
    if len(S) < n: S = np.concatenate([S, np.zeros((n - len(S),) + S.shape[1:])])
    W = np.array([[1, 0], [0, 1], [5 / 8, 3 / 8], [3 / 8, 5 / 8]])
    for r in range(rounds):
        b, ix, er = _fit(T, C, _full(S, mode)); worst = np.argsort(-er); w = 0
        for k in range(len(S)):
            i = b == k
            if not i.any(): j = worst[w]; w += 1; o = T[j][~C[j]]; o = o[np.argsort(o.sum(1))]; S[k] = _q(o[np.linspace(0, len(o) - 1, S.shape[1]).astype(int)]); continue      # unused: give it to the worst block
            o = ~C[i]; t = T[i][o]; q = ix[i][o]
            if mode == 2:
                for z in range(4):
                    if (q == z).any(): S[k, z] = _q(t[q == z].mean(0))
            else:
                A = W[q]; g = A.T @ A + np.eye(2) * 1e-3; S[k] = _q(np.linalg.solve(g, A.T @ t + 1e-3 * S[k]))
    return S

def encode(rgba, w, h, cutout, colours=512, rounds=14, weight=None, seed=1):
    """-> dict(texel, index, pal: bytes; psnr; rgb: decoded picture). weight (h,w) bool: texels some triangle really uses (the rest is not learned)"""
    rng = np.random.default_rng(seed); B = _blocks(rgba[..., :3].astype(float), h, w); cut = _blocks((rgba[..., 3:] < 128) if cutout else np.zeros((h, w, 1), bool), h, w)[..., 0]
    use = ~cut.all(1)
    if weight is not None: use &= _blocks(weight[..., None], h, w)[..., 0].any(1)
    best = None
    for mode, n in ((2, colours // 4), (3, colours // 2)):
        if mode == 3 and cut.any(): continue
        S = _train(B, cut, np.nonzero(use)[0], n, mode, rounds, rng); b, ix, er = _fit(B, cut, _full(S, mode)); e = er[use].sum()
        if best is None or e < best[0]: best = (e, mode, S, b, ix)
    e, mode, S, b, ix = best; has = cut.any(1); ix = np.where(cut, 3, ix); s15 = np.round(S / 255 * 31).astype(int)
    texel = (ix.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1).astype('<u4'); md = np.where(has, 0, 2) if mode == 2 else np.full(len(b), 3); index = (b * (2 if mode == 2 else 1) | md << 14).astype('<u2')
    out = np.take_along_axis(_full(S, mode)[b], ix[..., None].repeat(3, -1), 1); out[cut] = 0; pic = out.reshape(h // 4, w // 4, 4, 4, 3).swapaxes(1, 2).reshape(h, w, 3)
    return dict(texel=texel.tobytes(), index=index.tobytes(), pal=(s15[..., 0] | s15[..., 1] << 5 | s15[..., 2] << 10).astype('<u2').tobytes(), psnr=10 * np.log10(255 ** 2 * 3 / max(1e-9, e / (use.sum() * 16))), rgb=pic, mode=mode, cut=cut.reshape(h // 4, w // 4, 4, 4).swapaxes(1, 2).reshape(h, w))
