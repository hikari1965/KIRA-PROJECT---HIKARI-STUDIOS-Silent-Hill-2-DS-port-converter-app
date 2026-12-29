"""HIKARI DEMAKE KIT - DS 4x4 compressed texture encoder (GBATEK "Texture Compression").

Per 4x4 block: 32-bit texel word (16 x 2-bit indices, row-major, low bits first) + 16-bit palette
index word (bits 0-13 palette offset in 4-byte units, bits 14-15 mode). Modes used here:
  2: four explicit colours (8 palette bytes)
  3: two colours + 5/8:3/8 and 3/8:5/8 mixes (4 palette bytes)       (opaque)
  1: two colours + their average + transparent (4 palette bytes)     (blocks with cut-out texels)
Palettes are shared between blocks with identical colour lists. Learned from Call of Duty 4 DS,
which stores 91% of its textures this way.
"""
import numpy as np


def _to15(c):
    c = np.clip(np.round(np.asarray(c, float) / 255 * 31), 0, 31).astype(int)
    return c


def _from15(c):
    return np.asarray(c, float) * 255 / 31


def _encode_block(px, alpha_cut):
    """px: (16,3) float RGB 0..255; alpha_cut: (16,) bool. -> (mode, colours15 list, idx16, err)"""
    opaque = ~alpha_cut
    pts = px[opaque] if opaque.any() else px
    mean = pts.mean(0)
    d = pts - mean
    if len(pts) > 1 and np.abs(d).max() > 1e-6:
        _, _, vt = np.linalg.svd(d, full_matrices=False)
        ax = vt[0]
    else:
        ax = np.array([1.0, 1.0, 1.0]) / np.sqrt(3)
    proj = d @ ax
    best = None
    for lo_q, hi_q in ((0, 100), (5, 95), (12, 88)):
        e0 = mean + ax * np.percentile(proj, lo_q)
        e1 = mean + ax * np.percentile(proj, hi_q)
        c0, c1 = _to15(e0), _to15(e1)
        f0, f1 = _from15(c0), _from15(c1)
        if alpha_cut.any():
            cand = np.array([f0, f1, (f0 + f1) / 2])
            mode = 1
        else:
            cand = np.array([f0, f1, (f0 * 5 + f1 * 3) / 8, (f0 * 3 + f1 * 5) / 8])
            mode = 3
        dist = ((px[:, None, :] - cand[None]) ** 2).sum(2)
        idx = dist.argmin(1)
        err = float(dist[np.arange(16), idx][opaque].sum())
        if alpha_cut.any():
            idx = np.where(alpha_cut, 3, idx)
        if best is None or err < best[3]:
            best = (mode, [tuple(c0), tuple(c1)], idx, err)
    if not alpha_cut.any() and best[3] > 16 * 20:      # try 4 explicit colours (k-means, 4 clusters)
        cent = np.array([px[np.argsort(px @ ax)[i]] for i in (1, 6, 10, 14)], float)
        for _ in range(6):
            lab = ((px[:, None, :] - cent[None]) ** 2).sum(2).argmin(1)
            for k in range(4):
                if (lab == k).any():
                    cent[k] = px[lab == k].mean(0)
        c15 = [_to15(c) for c in cent]
        cand = np.array([_from15(c) for c in c15])
        dist = ((px[:, None, :] - cand[None]) ** 2).sum(2)
        idx = dist.argmin(1)
        err = float(dist[np.arange(16), idx].sum())
        if err < best[3] * 0.8:
            best = (2, [tuple(c) for c in c15], idx, err)
    return best


def _encode_blocks(px, ac):
    """_encode_block for all blocks at once (about 60 times faster). px (N,16,3) float, ac (N,16) bool -> mode (N), colours (N,4,3) int, idx (N,16)"""
    n = len(px)
    N = np.arange(n)
    use = np.where(ac.all(1)[:, None], True, ~ac)               # nothing solid in the block: all of it counts
    cnt = use.sum(1)
    mean = (px * use[..., None]).sum(1) / cnt[:, None]
    d = (px - mean[:, None]) * use[..., None]
    _, vec = np.linalg.eigh(np.einsum('nki,nkj->nij', d, d))
    ax = vec[:, :, 2]
    flat = np.abs(d).max((1, 2)) <= 1e-6
    ax[flat] = 1 / np.sqrt(3)
    ax = ax * np.where(ax.sum(1) < 0, -1, 1)[:, None]
    proj = np.einsum('nkc,nc->nk', px - mean[:, None], ax)
    srt = np.sort(np.where(use, proj, np.inf), 1)

    def pct(q):
        x = (cnt - 1) * q / 100
        a = np.floor(x).astype(int)
        b = np.minimum(a + 1, cnt - 1)
        return srt[N, a] + (srt[N, b] - srt[N, a]) * (x - a)
    q15 = lambda c: np.clip(np.round(c / 255 * 31), 0, 31).astype(int)
    f15 = lambda c: c * 255.0 / 31
    has = ac.any(1)
    berr = np.full(n, np.inf)
    mode = np.where(has, 1, 3)
    cols = np.zeros((n, 4, 3), int)
    bidx = np.zeros((n, 16), int)
    for lo, hi in ((0, 100), (5, 95), (12, 88)):
        c0, c1 = q15(mean + ax * pct(lo)[:, None]), q15(mean + ax * pct(hi)[:, None])
        f0, f1 = f15(c0), f15(c1)
        cand = np.stack([f0, f1, np.where(has[:, None], (f0 + f1) / 2, (f0 * 5 + f1 * 3) / 8), (f0 * 3 + f1 * 5) / 8], 1)
        dist = ((px[:, :, None] - cand[:, None]) ** 2).sum(3)
        dist[has, :, 3] = np.inf
        idx = dist.argmin(2)
        err = (dist.min(2) * ~ac).sum(1)
        idx = np.where(ac, 3, idx)
        m = err < berr
        berr[m] = err[m]
        bidx[m] = idx[m]
        cols[m, 0], cols[m, 1] = c0[m], c1[m]
    k = np.nonzero(~has & (berr > 16 * 20))[0]                  # four explicit colours (k-means, 4 clusters)
    if len(k):
        X = px[k]
        o = np.argsort(np.einsum('nkc,nc->nk', X, ax[k]), 1)
        cent = np.stack([X[np.arange(len(k)), o[:, i]] for i in (1, 6, 10, 14)], 1)
        for _ in range(6):
            lab = ((X[:, :, None] - cent[:, None]) ** 2).sum(3).argmin(2)
            one = lab[:, :, None] == np.arange(4)
            c = one.sum(1)
            cent = np.where(c[..., None] > 0, np.einsum('nkj,nkc->njc', one, X) / np.maximum(c, 1)[..., None], cent)
        c15 = q15(cent)
        dist = ((X[:, :, None] - f15(c15)[:, None]) ** 2).sum(3)
        err = dist.min(2).sum(1)
        m = err < berr[k] * 0.8
        mode[k[m]] = 2
        cols[k[m]] = c15[m]
        bidx[k[m]] = dist.argmin(2)[m]
    return mode, cols, bidx


def _limit(px, ac, mode, cols, colours):
    """the same blocks with at most `colours` palette colours: the block palettes are grouped (weighted k-means on the sorted colours), then every block
    takes the best of its six nearest groups. -> mode, cols, idx"""
    four = mode == 2; out_c = cols.astype(float).copy(); idx = np.zeros((len(px), 16), int); used = 0
    ua = np.unique(cols[~four, :2].reshape(-1, 6), axis=0); ub = np.unique(cols[four].reshape(-1, 12), axis=0)
    want = 2 * len(ua) + 4 * len(ub)
    for f, u, z in ((~four, ua, 2), (four, ub, 4)):
        if not f.any(): continue
        n = max(1, int(colours * (z * len(u) / want)) // z); B = np.nonzero(f)[0]
        X, inv, cnt = np.unique(cols[f, :z].reshape(-1, 3 * z), axis=0, return_inverse=True, return_counts=True); X = X.astype(float); inv = inv.reshape(-1)
        if len(X) > n:
            c = X[np.argsort(-cnt, kind='stable')[:n]].copy(); far = ((X[:, None] - c[None, :1]) ** 2).sum(2)[:, 0]; rng = np.random.default_rng(1)      # spread the starts: half the most used, half drawn by distance
            h = n // 2
            if n - h > 0:
                d = np.full(len(X), np.inf)
                for a in range(0, h, 64): d = np.minimum(d, ((X[:, None] - c[None, a:min(a + 64, h)]) ** 2).sum(2).min(1))
                d = np.where(np.isfinite(d), d, far) * cnt; nz = np.count_nonzero(d)
                if nz: s = rng.choice(len(X), min(n - h, nz), replace=False, p=d / d.sum()); c = np.concatenate([c[:h], X[s]])
            for _ in range(12):
                a = np.concatenate([((X[i:i + 512, None] - c[None]) ** 2).sum(2).argmin(1) for i in range(0, len(X), 512)])
                w = np.bincount(a, cnt, len(c)); c = np.where(w[:, None] > 0, np.stack([np.bincount(a, cnt * X[:, q], len(c)) for q in range(X.shape[1])], 1) / np.maximum(w, 1)[:, None], c)
            c = np.unique(np.round(c), axis=0)
        else: c = X
        S = c.reshape(-1, z, 3); F = S * 255.0 / 31
        near = np.concatenate([np.argsort(((X[i:i + 512, None] - c[None]) ** 2).sum(2), 1)[:, :6] for i in range(0, len(X), 512)])[inv]
        P_ = px[B]; A_ = ac[B]; has = A_.any(1); best = np.full(len(B), np.inf)
        for q in range(near.shape[1]):
            p = F[near[:, q]]
            cand = p if z == 4 else np.stack([p[:, 0], p[:, 1], np.where(has[:, None], (p[:, 0] + p[:, 1]) / 2, (p[:, 0] * 5 + p[:, 1] * 3) / 8), (p[:, 0] * 3 + p[:, 1] * 5) / 8], 1)
            d = ((P_[:, :, None] - cand[:, None]) ** 2).sum(3)
            if z == 2: d[has, :, 3] = np.inf
            i = d.argmin(2); e = (d.min(2) * ~A_).sum(1); m = e < best
            best[m] = e[m]; idx[B[m]] = np.where(A_[m], 3, i[m]); out_c[B[m], :z] = S[near[m, q]]
    return mode, np.round(out_c).astype(int), idx


def encode(rgba, w, h, cutout=False, colours=None):
    """rgba (h,w,4) uint8 with w,h multiples of 4 -> dict(texel bytes, index bytes, palette bytes,
    psnr, decoded rgb)"""
    img = rgba[..., :3].astype(float)
    cut = (rgba[..., 3] < 128) if cutout else np.zeros((h, w), bool)
    blk = lambda a: a.reshape(h // 4, 4, w // 4, 4, *a.shape[2:]).swapaxes(1, 2).reshape(-1, 16, *a.shape[2:])
    mode, cols, idx = _encode_blocks(blk(img), blk(cut))
    if colours: mode, cols, idx = _limit(blk(img), blk(cut), mode, cols, colours)
    pal, pal_pos, off = [], {}, np.zeros(len(mode), int)
    for j, (m, c) in enumerate(zip(mode.tolist(), cols.tolist())):
        key = tuple(map(tuple, c[:4 if m == 2 else 2]))
        if key not in pal_pos:
            pal_pos[key] = len(pal)                             # two or four colours: every start is 4-byte aligned
            pal.extend(key)
        off[j] = pal_pos[key] // 2
    texel = (idx.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1).astype('<u4')
    index = ((off & 0x3FFF) | (mode << 14)).astype('<u2')
    f = cols * 255.0 / 31
    m3, m1 = mode == 3, mode == 1
    f[m3, 2], f[m3, 3] = (f[m3, 0] * 5 + f[m3, 1] * 3) / 8, (f[m3, 0] * 3 + f[m3, 1] * 5) / 8
    f[m1, 2], f[m1, 3] = (f[m1, 0] + f[m1, 1]) / 2, 0
    out = f[np.arange(len(f))[:, None], idx].reshape(h // 4, w // 4, 4, 4, 3).swapaxes(1, 2).reshape(h, w, 3)
    opaque = ~cut
    mse = float(((out - img) ** 2).mean(2)[opaque].mean()) if opaque.any() else 0.0
    psnr = 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse)
    p15 = np.array([(c[0] | (c[1] << 5) | (c[2] << 10)) for c in pal], '<u2')
    return {'texel': texel.tobytes(), 'index': index.tobytes(), 'pal': p15.tobytes(), 'psnr': psnr, 'rgb': out}
