#!/usr/bin/env python3
"""roomlight.py --rooms DIR --game GAME --lighting lighting.txt [--report] : the original's room light on converted rooms.
Materials of mode 1, 2 and 6 have no baked colour: the PC lights them per vertex, 2 x material x (ambient + three parallel lights). The converter
had no room lights and used the material colour as it is, so dark rooms made of them stayed bright. This writes the right EMISSION into the lists
(hardware-light rooms). The untouched base table keeps the material colour, so it can be run again. Rules: sh23ds envlight.c, world.v.pica."""
import argparse, glob, os, struct, sys, collections
import numpy as np
K = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, K + '/converter')
from hdk.readers import sh2pc
NP = {0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0, 0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1, 0x27: 1, 0x28: 1, 0x29: 1, 0x2a: 1, 0x2b: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1, 0x40: 1, 0x41: 0, 0: 0}
def table(p):
    t = {}
    for l in open(p):
        w = l.split()
        if l[0] == '#' or len(w) < 60 or (w[1] != '-' and w[0] in t): continue
        v = [float(x) for x in w[4:]]; t[w[0]] = (v[0] != 0, np.array(v[1:4]), [(np.array(v[25 + 6 * i:28 + 6 * i]), np.array(v[28 + 6 * i:31 + 6 * i])) for i in range(3)])
    return t
def main():
    a = argparse.ArgumentParser(); a.add_argument('--rooms', required=True); a.add_argument('--game', required=True); a.add_argument('--lighting', required=True)
    a.add_argument('--gain', type=float, default=1.0); a.add_argument('--floor', type=int, default=1); a.add_argument('--lit', action='store_true'); a.add_argument('--report', action='store_true'); a.add_argument('names', nargs='*'); a = a.parse_args()
    T = table(a.lighting); n = 0
    for f in sorted(glob.glob(a.rooms + '/*/*.hdr') + glob.glob(a.rooms + '/*.hdr')):
        r = os.path.basename(f)[:-4]
        if (a.names and r not in a.names) or r not in T: continue
        try: sc = sh2pc.load_room(a.game, r)
        except Exception as e: print(r, 'no map', e); continue
        col = lambda m: tuple(int(x) >> 3 for x in m['rgba'][:3])
        used = {m.material for m in sc.meshes if m.material < len(sc.materials)}
        want = {col(sc.materials[i]) for i in used if sc.materials[i]['mode'] not in (0, 3, 4)}
        if any(sc.materials[i]['mode'] == 0 for i in used): want.discard((31, 31, 31))
        if not want: continue
        d = bytearray(open(f, 'rb').read()); o = 4 + 2 + 2 + 4 + 24 + 12 + 4 + 4; amb8, fl = d[o], d[o + 1]
        if not fl & 2: continue
        to, tc, mo, mc, co, cc, bo, bc, lo, lw, base, vc = struct.unpack_from('<12I', d, o + 2 + 10)
        dark, amb, L = T[r]
        if not dark and not a.lit: continue        # bright rooms keep the converter's level: it suits the small screen better
        amb = amb * .5 * 1.0; B = np.frombuffer(bytes(d), '<u2', vc, base); done = tot = 0; out = []
        for b in range(bc):
            mat, tris, ls, ln, vf = struct.unpack_from('<HHIII', d, bo + b * BS)
            i = ls; e = ls + ln; v = vf; W = lambda k: struct.unpack_from('<I', d, lo + 4 * k)[0]; pos = []
            while i < e:
                h = W(i); i += 1
                for s in range(4):
                    c = h >> 8 * s & 255
                    if c == 0x31: pe = i
                    if c == 0x21: pos.append((pe, W(i)))
                    i += NP[c]
            tot += len(pos); c5 = B[vf:vf + len(pos)]
            if not len(pos): continue
            u = np.unique(c5)
            if len(u) > 1 or (int(u[0]) & 31, int(u[0]) >> 5 & 31, int(u[0]) >> 10 & 31) not in want: continue
            m = np.array([u[0] & 31, u[0] >> 5 & 31, u[0] >> 10 & 31], float) / 31
            nv = np.array([[(p[1] >> s & 1023) for s in (0, 10, 20)] for p in pos], float); nv[nv > 511] -= 1024; nv /= np.linalg.norm(nv, axis=1, keepdims=True) + 1e-6
            q = np.tile(amb, (len(pos), 1))
            for di, lc in L:
                if lc.any(): q = q + np.maximum(0, -(nv @ (di * np.array([1, -1, -1]))))[:, None] * lc
            c = np.clip(2 * m * q * a.gain * 31 + .5, a.floor, 31).astype(int); out.append(c)
            for (pe, _), k in zip(pos, c): struct.pack_into('<I', d, lo + 4 * pe, (int(k[0]) | int(k[1]) << 5 | int(k[2]) << 10) << 16)
            done += len(pos)
        if done:
            n += 1; z = np.concatenate(out); print(r, 'dark' if dark else 'lit', '%d of %d corners' % (done, tot), 'was', sorted(want)[:3], 'now', z.mean(0).round(1), 'max', z.max(), flush=True)
            if not a.report: open(f, 'wb').write(d)
    print(n, 'rooms')
BS = 16
main()
