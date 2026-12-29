#!/usr/bin/env python3
"""HIKARI DEMAKE KIT - full-size DS movies: any video FFmpeg reads -> NAME.hkm (HKM4: MPEG-1 pictures + a 256-colour palette and colour cube per scene).
Played by engine/source/movie.c + mpeg1.c on the sub engine (8-bit 256x192, banks H and I). GPL-3.0-or-later. Your own files only; nothing is shipped.
  hdkmpeg.py IN.bik OUT.hkm [--fps 15] [--q 4] [--maxrate 1800k]
File: 'HKM4', u16 w, h, fps, 0, u32 frames, u32 largest record; per picture u32 n (bit 31: colours come first), [palette 512, ut 512, vt 512, cube 16384], n bytes."""
import argparse, os, struct, subprocess, sys, tempfile, numpy as np

W, H = 256, 192
DIT = np.array([[0, 4, 1, 5], [6, 2, 7, 3], [1, 5, 0, 4], [7, 3, 6, 2]])

def rgb(y, u, v):
    y = (np.asarray(y, float) - 16) * 1.16438; u = np.asarray(u, float) - 128; v = np.asarray(v, float) - 128
    return np.stack(np.broadcast_arrays(y + 1.59603 * v, y - .39176 * u - .81297 * v, y + 2.01723 * u), -1).clip(0, 255)

def colours(F):
    """F: pictures of one scene (n, H*3/2, W) -> palette (256 u16), ut, vt (256 u16), cube (16384 u8)"""
    Y = F[:, :H].astype(int); C = F[:, H:].reshape(len(F), 2, H // 2, W // 2).astype(int); tab, mid = [], []
    for c in (0, 1):
        lo, hi = np.percentile(C[:, c], [.05, 99.95]); hi = max(hi, lo + 15); q = np.clip(np.round((np.arange(256) - lo) / (hi - lo) * 15), 0, 15).astype(int); tab.append(q); mid.append(lo + np.arange(16) * (hi - lo) / 15)
    yy = (Y + np.tile(DIT, (H // 4, W // 4))) >> 2; up = lambda a: a.repeat(2, 1).repeat(2, 2)
    cell = up(tab[0][C[:, 0]]) * 1024 + up(tab[1][C[:, 1]]) * 64 + yy.clip(0, 63); cnt = np.bincount(cell.reshape(-1), minlength=16384).astype(float)
    i = np.arange(16384); T = rgb((i & 63) * 4 + 1.5 - 3.5, mid[0][i >> 10], mid[1][i >> 6 & 15]) * 31 / 255          # the dither adds 3.5 on average
    R = np.round(T).astype(int); k = R[:, 0] | R[:, 1] << 5 | R[:, 2] << 10; use = np.bincount(k, cnt, 32768); u = np.nonzero(use)[0]; w = np.array([1., 1.4, .8])
    p5 = lambda a: np.stack([a & 31, a >> 5 & 31, a >> 10 & 31], -1).astype(float)
    if len(u) > 256:
        X, g = p5(u) * w, use[u] ** .6; c = X[np.argsort(-g)[:64]]; d = ((X[:, None] - c[None]) ** 2).sum(2).min(1)
        while len(c) < 256: j = (d * g).argmax(); c = np.concatenate([c, X[j:j + 1]]); d = np.minimum(d, ((X - X[j]) ** 2).sum(1))
        for _ in range(12): a = ((X[:, None] - c[None]) ** 2).sum(2).argmin(1); s = np.bincount(a, g, 256); c = np.where(s[:, None] > 0, np.stack([np.bincount(a, g * X[:, q], 256) for q in range(3)], 1) / np.maximum(s, 1e-9)[:, None], c)
        pal = np.unique(np.round(c / w).clip(0, 31).astype(int) @ [1, 32, 1024])
    else: pal = u
    P = p5(pal) * w; cube = np.concatenate([((T[a:a + 1024, None] * w - P[None]) ** 2).sum(2).argmin(1) for a in range(0, 16384, 1024)]).astype('u1')
    return np.concatenate([pal, np.zeros(256 - len(pal), int)]).astype('<u2') | 0x8000, (tab[0] * 1024).astype('<u2'), (tab[1] * 64).astype('<u2'), cube

def show(f, col):
    """what the DS shows"""
    pal, ut, vt, cube = col; up = lambda a: a.repeat(2, 0).repeat(2, 1); c = f[H:].reshape(2, H // 2, W // 2); a = up(ut[c[0]].astype(int) + vt[c[1]]) + ((f[:H].astype(int) + np.tile(DIT, (H // 4, W // 4))) >> 2); p = pal[cube[a]].astype(int)
    return (np.stack([p & 31, p >> 5 & 31, p >> 10 & 31], -1) * 255 // 31).astype('u1')

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('src'); ap.add_argument('out'); ap.add_argument('--fps', type=int, default=15); ap.add_argument('--q', default='4'); ap.add_argument('--maxrate', default='1800k'); ap.add_argument('--preview')
    ap.add_argument('--ffmpeg', default=os.environ.get('FFMPEG', 'ffmpeg')); a = ap.parse_args(); t = tempfile.mkdtemp()
    vf = 'fps=%d,setpts=N/30/TB,scale=%d:%d:force_original_aspect_ratio=decrease:flags=lanczos,pad=%d:%d:(ow-iw)/2:(oh-ih)/2' % (a.fps, W, H, W, H)      # MPEG-1 has no 15 fps: the stream says 30, the file says the truth
    subprocess.run([a.ffmpeg, '-v', 'error', '-y', '-i', a.src, '-an', '-vf', vf, '-r', '30', '-pix_fmt', 'yuv420p', '-c:v', 'mpeg1video', '-q:v', a.q, '-maxrate', a.maxrate, '-bufsize', '900k', '-g', '150', '-bf', '0', '-mbd', 'rd', '-trellis', '2', '-cmp', '2', '-subcmp', '2', '-threads', '1', '-f', 'mpeg1video', t + '/v'], check=True)
    subprocess.run([a.ffmpeg, '-v', 'error', '-y', '-r', '30', '-i', t + '/v', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', t + '/y'], check=True)
    b = open(t + '/v', 'rb').read(); F = np.memmap(t + '/y', 'u1', 'r').reshape(-1, H * 3 // 2, W); at = []; i = b.find(b'\0\0\1\0')
    while i >= 0: at.append(i); i = b.find(b'\0\0\1\0', i + 4)
    n = min(len(at), len(F)); pics = [b[at[j]:at[j + 1] if j + 1 < len(at) else len(b)] for j in range(n)]
    s = F[:n, 4:H:8, 4::8].astype(int); d = np.r_[99, np.abs(s[1:] - s[:-1]).mean((1, 2))]; cuts = [0]
    for j in range(1, n):
        m = np.median(d[max(1, j - 8):j + 9])
        if (d[j] > 6 and d[j] > 3 * m and j - cuts[-1] >= 8) or j - cuts[-1] >= 300: cuts.append(j)
    cuts.append(n); out = []; big = 0; col = {}
    for q in range(len(cuts) - 1):
        k = np.unique(np.linspace(cuts[q], cuts[q + 1] - 1, 12).astype(int)); col[cuts[q]] = colours(np.array(F[k]))
    for j, p in enumerate(pics):
        p = p + b'\0' * (-len(p) % 4); r = struct.pack('<I', len(p) | (j in col) << 31) + (b''.join(x.tobytes() for x in col[j]) if j in col else b'') + p; out.append(r); big = max(big, len(p))
    open(a.out, 'wb').write(struct.pack('<4s4HII', b'HKM4', W, H, a.fps, 0, n, big) + b''.join(out))
    if a.preview:
        from PIL import Image; k = np.linspace(0, n - 1, 8).astype(int)[1:7]; c = [max(x for x in col if x <= j) for j in k]; Image.fromarray(np.concatenate([np.concatenate([show(np.array(F[j]), col[x]) for j, x in list(zip(k, c))[z:z + 3]], 1) for z in (0, 3)])).save(a.preview)
    for x in ('/v', '/y'): os.unlink(t + x)
    os.rmdir(t); print('%s: %d pictures at %d fps, %d scenes, %.2f MB, largest picture %d bytes' % (os.path.basename(a.out), n, a.fps, len(col), sum(map(len, out)) / 1e6, big))
if __name__ == '__main__': main()
