#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: the item pictures of the PC game's own item menu -> items.bin for the DS item screen (engine/kira/itemscreen.c).
usage: mkitems.py INSTALL OUT     (local only: reads the user's install; GPL-3.0-or-later)
items.bin: "HKI1", u16 w, h, n, 0; 256 x u16 colours (0..47 free for the screen); n x u16 item -> picture (0xFFFF none); pictures w*h, 8 bit, 0 = clear.
Which picture is which item: matched by hand against the item models and names."""
import sys, struct, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
import numpy as np
from PIL import Image, ImageFilter
from hdk.readers.sh2pc import decode_dxt
A = [[12, 6, 8, 14, 15, 16, 4, 24, 13], [5, 7, 9, 65, 20, 18, 70, 57, 56, 55], [51, 52, 50, 60, 61, 59, 68, 67, 69, 64], [19, 66, 27, 44, 43, 48, 46, 38, 36],
     [28, 29, 37, 30, 45, 33, 42, 47, 26], [39, 31, 32, 35, 40, 34, 41, 21, 71, 76], [63, 74, 75, 54, 53, 1, 49, 0, 3, 25], [77, 72, 73, 2, 62, 58, 23, 22]]
B = [[84, 11, 10, 17, 79], [81, 80, 83, 82, 0], [0, 85]]
W, H = 48, 60
def sheet(path, n):
    b = open(path, 'rb').read(); return Image.fromarray(np.asarray(decode_dxt(b[0x50:], n, n, 3))).convert('RGBA')
def cut(strip, n):
    """a row of the sheet -> its n things: joined shapes, small stray pieces go to the nearest one"""
    al = np.asarray(strip)[..., 3] > 40; wide = np.asarray(Image.fromarray(al).convert('L').filter(ImageFilter.MaxFilter(7))) > 0; lab = np.zeros(al.shape, int); k = 0
    for y, x in zip(*np.nonzero(wide)):
        if lab[y, x]: continue
        k += 1; st = [(y, x)]; lab[y, x] = k
        while st:
            v, u = st.pop()
            for q in ((v + 1, u), (v - 1, u), (v, u + 1), (v, u - 1)):
                if 0 <= q[0] < al.shape[0] and 0 <= q[1] < al.shape[1] and wide[q] and not lab[q]: lab[q] = k; st.append(q)
    area = np.bincount(lab[al], minlength=k + 1); big = np.argsort(-area)[:n].tolist(); cx = {i: np.nonzero(al & (lab == i))[1].mean() for i in range(1, k + 1) if area[i]}
    owner = {i: i if i in big else min(big, key=lambda b: abs(cx[b] - cx[i])) for i in cx}; res = []
    for b in sorted(big, key=lambda b: cx[b]):
        m = np.isin(lab, [i for i in owner if owner[i] == b]); a = np.asarray(strip).copy(); a[~m] = 0; t = Image.fromarray(a); res.append(t.crop(t.getbbox()))
    return res
def main():
    root, out = sys.argv[1:3]; pic = {}
    for f, n, T in (('data/pic/etc/itemmenu.tex', 1024, A), ('data/pic/add/itemmenux.tex', 512, B)):
        im = sheet(os.path.join(root, f), n)
        for r, row in enumerate(T):
            for t, it in zip(cut(im.crop((0, r * 128, n, (r + 1) * 128)), len(row)), row):
                if not it: continue
                k = min((W - 4) / t.width, (H - 6) / t.height, .62); q = np.asarray(t).astype(float); a = q[..., 3:] / 255                # keep each thing's own size, only fit the big ones
                z = (max(1, round(t.width * k)), max(1, round(t.height * k))); pm = np.dstack([np.asarray(Image.fromarray((q[..., i] * a[..., 0]).astype('f4')).resize(z, Image.LANCZOS)) for i in range(3)]); al = np.asarray(Image.fromarray((a[..., 0]).astype('f4')).resize(z, Image.LANCZOS))
                full = np.zeros((H, W, 4)); x, y = (W - z[0]) // 2, (H - z[1]) // 2; full[y:y + z[1], x:x + z[0], :3] = np.clip(pm / np.maximum(al, .05)[..., None], 0, 255); full[y:y + z[1], x:x + z[0], 3] = al; pic[it] = full
    ids = sorted(pic); P = np.stack([pic[i] for i in ids]); on = P[..., 3] > .45; px = P[..., :3][on]; s = int(np.ceil(np.sqrt(len(px)))); sq = np.zeros((s * s, 3), 'u1'); sq[:len(px)] = px; sq[len(px):] = px[:s * s - len(px)]
    q = Image.fromarray(sq.reshape(s, s, 3)).quantize(208, method=Image.Quantize.MEDIANCUT, kmeans=3); pal = np.array(q.getpalette()[:624]).reshape(208, 3)
    flat = Image.fromarray(P[..., :3].astype('u1').reshape(-1, W, 3)); ix = np.asarray(flat.quantize(palette=q, dither=Image.Dither.FLOYDSTEINBERG)).reshape(-1, H, W) + 48; ix = np.where(on, ix, 0).astype('u1')
    n = 96; m = [0xFFFF] * n
    for k, i in enumerate(ids): m[i] = k
    p15 = [0] * 48 + [int(r) >> 3 | int(g) >> 3 << 5 | int(b) >> 3 << 10 for r, g, b in pal]
    open(out, 'wb').write(b'HKI1' + struct.pack('<4H', W, H, n, 0) + struct.pack('<256H', *p15) + struct.pack('<%dH' % n, *m) + ix.tobytes())
    print('%d pictures, %d KB; without: %s' % (len(ids), os.path.getsize(out) >> 10, [i for i in range(1, 86) if i not in pic]))
    if len(sys.argv) > 3:
        g = np.array([[0, 0, 0]] * 16 + pal.tolist(), 'u1')[ix]; k = -len(ids) % 15; g = np.concatenate([g, np.zeros((k, H, W, 3), 'u1')]); Image.fromarray(g.reshape(-1, 15, H, W, 3).swapaxes(1, 2).reshape(-1, 15 * W, 3)).resize((1440, len(g) // 15 * H * 2)).save(sys.argv[3])
main()
