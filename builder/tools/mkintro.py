#!/usr/bin/env python3
"""Start-up pictures of Project KIRA -> OUTDIR/intro.hin (sun + HIKARI lettering, black on white) and OUTDIR/logo.hin (the publisher's logo from the
user's own install). Sun, timing and lettering follow Sources/Intro.swift of the HIKARI app (AKIRA's own hand lettering); STUDIOS and presents are written
in the same strokes. GPL-3.0-or-later.   usage: mkintro.py <install data dir> OUTDIR
Format: 'HIN1', u16 frames, u16 frames per second, u32 offset[frames+1], then per frame 16 x BGR555 and runs: byte = colour << 4 | n (n 1..14; 15 = 15 + next byte;
0 = u16 length follows), 256x192 pixels."""
import sys, os, struct, math
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter')); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw
import numpy as np
FPS, SS = 30, 4
S1 = [[(.06,.06),(-.04,1.2)],[(.46,-.12),(.5,.94)],[(.03,.6),(.5,.5)],[(.69,.46),(.7,1)],[(.64,.31),(.76,.24)],[(.9,.36),(.89,1)],[(1.21,.46),(.9,.74),(1.24,.8)],
      [(1.3,1.14),(1.43,.42),(1.8,.4),(1.8,1)],[(1.4,.7),(1.8,.7)],[(1.96,1),(1.96,.46),(2.33,.46),(2.33,.68),(1.97,.72),(2.4,1)],[(2.56,.46),(2.52,1)],[(2.42,.44),(2.6,.38)]]
S2 = [[(.04,0),(.04,1)],[(.48,0),(.48,1)],[(.04,.55),(.48,.55)],[(.7,.44),(.7,1)],[(.7,.24),(.7,.29)],[(.9,.3),(.9,1)],[(1.22,.44),(.9,.72),(1.24,1)],
      [(1.42,1),(1.42,.44),(1.8,.44),(1.8,1)],[(1.42,.72),(1.8,.72)],[(1.98,1),(1.98,.44),(2.36,.44),(2.36,.7),(1.98,.7),(2.38,1)],[(2.56,.44),(2.56,1)],[(2.56,.24),(2.56,.29)]]
T, B, M, W = .44, 1, .72, .38
GL = {'S': (W, [[(W,T),(0,T),(0,M),(W,M),(W,B),(0,B)]]), 'T': (.42, [[(0,T),(.42,T)],[(.21,T),(.21,B)]]), 'U': (W, [[(0,T),(0,B),(W,B),(W,T)]]),
      'D': (W, [[(0,T),(.24,T),(W,.58),(W,.86),(.24,B),(0,B),(0,T)]]), 'i': (0, [[(0,T),(0,B)],[(0,.24),(0,.29)]]), 'O': (W, [[(0,T),(W,T),(W,B),(0,B),(0,T)]]),
      'P': (W, [[(0,B),(0,0),(W,0),(W,.5),(0,.5)]]), 'Z': (W, [[(W,0),(0,0),(0,.5),(W,.5),(W,B),(0,B)]]), 'R': (.4, [[(0,B),(0,T),(W,T),(W,.7),(0,.7),(.4,B)]]),
      'E': (W, [[(W,T),(0,T),(0,B),(W,B)],[(0,M),(.32,M)]]), 'N': (W, [[(0,B),(0,T),(W,B),(W,T)]]),
      'p': (W, [[(0,1.45),(0,T),(W,T),(W,B),(0,B)]]), 'r': (.28, [[(0,B),(0,T),(.28,T)]]), 'e': (W, [[(0,M),(W,M),(W,T),(0,T),(0,B),(W,B)]]),      # lower case
      's': (W, [[(W,T),(0,T),(0,M),(W,M),(W,B),(0,B)]]), 'n': (W, [[(0,B),(0,T),(W,T),(W,B)]]), 't': (.3, [[(.12,.16),(.12,B),(.3,B)],[(0,T),(.3,T)]])}
def word(t):
    x, o = 0, []
    for c in t:
        if c == ' ': x += .34; continue
        w, st = GL[c]; o += [[(x + a, b) for a, b in s] for s in st]; x += w + .2
    return o, x - .2
def strokes(dr, st, cx, cy, unit, midx, midy, width, reveal, col):
    shown = reveal * len(st); w = width * SS
    for i, s in enumerate(st):
        part = min(1, max(0, shown - i))
        if part <= 0: break
        P = [((cx + (x - midx) * unit) * SS, (cy + (y - midy) * unit) * SS) for x, y in s]
        L = [math.dist(a, b) for a, b in zip(P, P[1:])]; left = sum(L) * part
        for a, b, l in zip(P, P[1:], L):
            if left <= 0: break
            f = min(1, left / l) if l else 1; e = (a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f); left -= l
            d = math.dist(a, e) or 1; ux, uy = (e[0] - a[0]) / d * w / 2, (e[1] - a[1]) / d * w / 2       # square caps
            p, q = (a[0] - ux, a[1] - uy), (e[0] + ux, e[1] + uy); dr.polygon([(p[0] - uy, p[1] + ux), (p[0] + uy, p[1] - ux), (q[0] + uy, q[1] - ux), (q[0] - uy, q[1] + ux)], fill=col)
eo = lambda t: 1 - (1 - min(1, max(0, t))) ** 2
eio = lambda t: (lambda t: t * t * (3 - 2 * t))(min(1, max(0, t)))
WD, WW = word('ZTUDiOS'); PD, PW = word('presents')
END = 4.3
def frame(t):
    im = Image.new('RGB', (256 * SS, 192 * SS), (255, 255, 255)); dr = ImageDraw.Draw(im, 'RGBA'); K = .46
    ink = (0, 0, 0, 255); gone = min(1, max(0, (t - 1.95) / .2))
    if gone < 1:                                                 # the dot rises, grows, gets its rays one by one and glows; then it shrinks away
        r = eo(t / 1.1); size = (26 + 94 * r) * K * (1 - .7 * gone); cy = 192 - 7 - (192 * .56 - 7) * r; glow = eio((t - 1.2) / .6); al = int(255 * (1 - gone)); cx = 128
        c = lambda R, f: dr.ellipse([(cx - R) * SS, (cy - R) * SS, (cx + R) * SS, (cy + R) * SS], fill=f)
        if glow > 0:
            y, x = np.mgrid[0:192 * SS, 0:256 * SS]; d = np.hypot(x / SS - cx, y / SS - cy) / (size * 1.6); a = np.clip(1 - d, 0, 1) * .55 * glow * (1 - gone); base = np.asarray(im, float)
            im = Image.fromarray((base * (1 - a[..., None]) + np.array([255, 184, 51]) * a[..., None]).astype('u1')); dr = ImageDraw.Draw(im, 'RGBA')
        for i in range(8):
            g = min(1, max(0, (t - 1.1 - (i + 1) * .09) / .15))
            if g <= 0: continue
            s = (.2 + .8 * eo(g)) * (1 - .7 * gone); a = i * math.pi / 4; r0, r1 = (60 + 15) * K * s, (60 + 45) * K * s; hw = 4.5 * K * s; r0 += hw; r1 -= hw
            p, q = [(cx + math.sin(a) * v, cy - math.cos(a) * v) for v in (r0, r1)]; dr.line([p[0] * SS, p[1] * SS, q[0] * SS, q[1] * SS], fill=(0, 0, 0, al), width=round(2 * hw * SS))
            for z in (p, q): dr.ellipse([(z[0] - hw) * SS, (z[1] - hw) * SS, (z[0] + hw) * SS, (z[1] + hw) * SS], fill=(0, 0, 0, al))
        c(size / 2, tuple(int(v * glow) for v in (255, 184, 51)) + (al,))
    if t > 1.95:
        m = eio((t - 2.6) / .6); st = [[(a[0] + (b[0] - a[0]) * m, a[1] + (b[1] - a[1]) * m) for a, b in zip(p, q)] for p, q in zip(S1, S2)]; u = 68
        strokes(dr, st, 128, 84, u, 1.3, .55, u * (.11 - .03 * m), eo((t - 1.95) / .55), ink)
    if t > 3.3:
        u = 30; strokes(dr, WD, 128, 141, u, WW / 2, .55, u * .09, min(1, (t - 3.3) / .5), ink)
        u = 17; strokes(dr, PD, 128, 172, u, PW / 2, .7, max(1.5, u * .09), min(1, max(0, t - 3.7) / .4), ink)
    return im.resize((256, 192), Image.LANCZOS)
def pack(im):
    q = im.quantize(colors=16, dither=Image.NONE); pal = (q.getpalette() + [0] * 48)[:48]; px = np.asarray(q).ravel()
    o = bytearray(struct.pack('<16H', *[(pal[3*i] >> 3) | (pal[3*i+1] >> 3) << 5 | (pal[3*i+2] >> 3) << 10 | 0x8000 for i in range(16)]))
    e = np.flatnonzero(np.diff(px)) + 1; b = [0, *e.tolist(), len(px)]
    for s, t in zip(b, b[1:]):
        n = t - s; c = int(px[s]) << 4
        if n < 15: o.append(c | n)
        elif n < 270: o += bytes([c | 15, n - 15])
        else:
            while n: k = min(n, 65535); o += bytes([c]) + struct.pack('<H', k); n -= k
    if len(o) & 1: o.append(0)
    return bytes(o)
def write(path, ims):
    f = [pack(i) for i in ims]; off = 8 + 4 * (len(f) + 1); t = []
    for x in f + [b'']: t.append(off); off += len(x)
    open(path, 'wb').write(b'HIN1' + struct.pack('<HH', len(f), FPS) + struct.pack('<%dI' % len(t), *t) + b''.join(f)); print(path, len(f), 'frames', off, 'bytes')
if __name__ == '__main__':
    sys.path.insert(0, os.environ.get('SH2CONV') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sh2conv')); import pics
    G, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True); F = [frame(i / FPS) for i in range(int(END * FPS) + 1)]; write(out + '/intro.hin', F)
    k = pics.load_still(G + '/pic/etc/konami2048x2048.tex').convert('RGB'); print('logo', k.size); write(out + '/logo.hin', [k.resize((256, 192), Image.LANCZOS)])
    if len(sys.argv) > 3:
        sh = Image.new('RGB', (256 * 4, 192 * 3), (90, 90, 90))
        for i, t in enumerate((.3, .9, 1.4, 1.9, 2.05, 2.3, 2.6, 2.9, 3.5, 3.9, 4.3)): sh.paste(F[min(len(F) - 1, int(t * FPS))], (i % 4 * 256, i // 4 * 192))
        sh.paste(k.resize((256, 192), Image.LANCZOS), (768, 384)); sh.save(sys.argv[3])
