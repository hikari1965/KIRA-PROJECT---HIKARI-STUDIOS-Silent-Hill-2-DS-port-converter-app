#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: the lights the game puts on its figures -> small DS tables. GPL-3.0-or-later.
  mkfiglight.py --pack <3DS pack dir with lighting.txt, chrlight.txt> --dem <its demo dir> --hds <converted scenes> --out <dir>
Writes figlight.bin (per room) and NAME.lgt (per staged scene that has lights). Read by engine/kira/figlight.c. Made from the user's own data; never ships.
figlight.bin: 'HFL1', then records { char name[6]; u8 variant (0 -, 1 night, 2 flag251, 3 bfaw); u8 n; s16 dark, amb[3], lit[3] (x1024); s16 torch start, end } + n x
  { u8 kind (0 parallel, 1 point, 2 spot, 3 fake point, 4 fake spot), pad; u16 col[3] (x1024); s32 pos[3]; s16 dir[3] (x4096), start, end, c (x4096) }
NAME.lgt: 'HLG1', u8 points, spots, parallels, 0, u32 keys, keys x { u16 frame; u8 light, on; s16 pos[3] (cm from the scene's origin), dir[3] (x4096);
  u16 col[3] (x1024), start, end (stage units), s16 cos of the cone (x4096) }   a light keeps its key until its next one."""
import argparse, glob, math, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
from hdkdds import half
import hdkscene
VAR = {'-': 0, 'night': 1, 'flag251': 2, 'bfaw': 3}
c16 = lambda v, k=1024: max(-32768, min(32767, int(round(v * k))))

def rooms(pack, out):
    L = {}
    for l in open(os.path.join(pack, 'lighting.txt')):
        w = l.split()
        if l[0] == '#' or len(w) < 65 or w[1] not in VAR: continue
        v = [0, 0, 0, 0] + [float(x) for x in w[4:]]
        lit = [v[32 + k] + v[38 + k] + v[44 + k] for k in range(3)]
        L[w[0], w[1]] = (int(v[4]), v[5:8], lit, v[50], v[51])
    b = bytearray(b'HFL1'); n = 0
    for l in open(os.path.join(pack, 'chrlight.txt')):
        w = l.split()
        if l[0] == '#' or (w[0], w[1]) not in L or len(w[0]) > 6: continue
        v = [float(x) for x in w[3:]]; dark, amb, lit, st, en = L[w[0], w[1]]; R = []
        for i in range(3):
            d, c = v[i * 6:i * 6 + 3], v[i * 6 + 3:i * 6 + 6]
            if any(c): R.append((0, c, (0, 0, 0), d, 0, 0, 0))
        ns, np_, nfp, nfs = (int(x) for x in v[18:22]); q = 22
        for i in range(ns): s = v[q:q + 14]; q += 14; R.append((2, s[6:9], s[0:3], s[3:6], s[12], s[13], s[10] * .8))
        for i in range(np_ + nfp): s = v[q:q + 9]; q += 9; R.append((1 if i < np_ else 3, s[3:6], s[0:3], (0, 0, 0), s[7], s[8], 0))
        for i in range(nfs): s = v[q:q + 12]; q += 12; R.append((4, s[6:9], s[0:3], s[3:6], s[10], s[11], s[9]))
        R = [r for r in R if any(r[1])]
        b += struct.pack('<6sBBh3h3hhh', w[0].encode(), VAR[w[1]], len(R), dark, *(c16(x) for x in amb), *(c16(x) for x in lit), c16(st, 1), c16(en, 1)); n += 1
        for k, c, p, d, s, e, co in R: b += struct.pack('<BB3H3i3hhhh', k, 0, *(max(0, c16(x)) for x in c), *(int(x) for x in p), *(c16(x, 4096) for x in d), c16(s, 1), c16(e, 1), c16(co, 4096))
    open(os.path.join(out, 'figlight.bin'), 'wb').write(b); print('rooms', n, len(b), 'bytes')

def scene(dem):
    """per frame the state of every light (the scripts write only what changes; between two records the game slides from one to the next)"""
    d = dem['dds']; np_, ns, npar = d[0x14], d[0x15], d[0x16]; n = np_ + ns + npar; nch = len(dem['chars']); p = 0x19 + 16 * nch
    S = [dict(pos=[0.] * 3, at=[0.] * 3, col=[0.] * 3, dec=[0., 0.], cone=[0., 0.], on=False) for _ in range(n)]; B = [[[0.] * 3, [0.] * 3] for _ in range(n)]; T = {}
    def r3(b, raw):
        nonlocal p
        if raw: v = list(struct.unpack_from('<3f', d, p)); p += 12; b[:] = v
        else: v = [x + half(h) for x, h in zip(b, struct.unpack_from('<3H', d, p))]; p += 6
        return v
    def hs(k):
        nonlocal p
        v = [half(h) for h in struct.unpack_from('<%dH' % k, d, p)]; p += 2 * k; return v
    fr = struct.unpack_from('<H', d, p)[0]
    while fr != 0xffff:
        obj = d[p + 2]; p += 3; raw = False
        while obj != 0xff:
            if obj == 0:
                while True:
                    c = d[p]; p += 1
                    if c == 0x0b: break
                    if c == 0x10: raw = True
            elif obj == 1:
                size = {3: 12 if raw else 6, 4: 12 if raw else 6, 5: 6, 6: 2, 7: 4}
                while True:
                    c = d[p]; p += 1
                    if c not in size: break
                    p += size[c]
            elif obj - 2 < n:
                l = S[obj - 2]; b = B[obj - 2]
                while True:
                    c = d[p]; p += 1
                    if c == 1: l['on'] = True
                    elif c == 2: l['on'] = False
                    elif c == 3: l['pos'] = r3(b[0], raw)
                    elif c == 4: l['at'] = r3(b[1], raw)
                    elif c == 5:
                        r = hs(3); cx = math.cos(r[0]); l['at'] = [l['pos'][0] + math.sin(r[1]) * cx * 1000, l['pos'][1] - math.sin(r[0]) * 1000, l['pos'][2] + math.cos(r[1]) * cx * 1000]
                    elif c == 8: l['col'] = hs(3)
                    elif c == 9: l['dec'] = hs(2)
                    elif c == 10: l['cone'] = hs(2)
                    else: break
            else:
                while True:
                    c = d[p]; p += 1
                    if c == 3: p += 12 if raw else 6
                    elif c not in (1, 2): break
            obj = d[p]; p += 1
        T[fr] = ([dict(l) for l in S], raw); fr = struct.unpack_from('<H', d, p)[0]
    return (np_, ns, npar), T

def scenes(dem_dir, hds, out):
    tot = 0; m = 0
    for f in sorted(glob.glob(os.path.join(dem_dir, '*.dem'))):
        name = os.path.basename(f)[:-4]; h = os.path.join(hds, name + '.hds')
        if not os.path.exists(h): continue
        dem = hdkscene.parse_dem(f); (a, s, r), T = scene(dem); n = a + s + r
        if not n: continue
        org = struct.unpack_from('<3i', open(h, 'rb').read(24), 12); ax, _, az = dem['add']; fr = sorted(T); K = []; last = [None] * n; cur = T[fr[0]][0]; j = 0
        for t in range(0, dem['total'], 3):
            while j < len(fr) and fr[j] <= t: cur = T[fr[j]][0]; j += 1
            for i, l in enumerate(cur[:16]):
                x, y, z = l['pos']; u = [q - w for q, w in zip(l['at'], l['pos'])] if i < a + s else [-x, -y, -z]
                nn = math.sqrt(sum(q * q for q in u)) or 1; u = [q / nn for q in u]
                pos = (x + ax) / 5 - org[0], -y / 5 - org[1], -(z + az) / 5 - org[2]
                pos = pos if i < a + s else (0, 0, 0); co = l['cone'][0] if l['cone'][0] > .05 else .5
                k = (int(l['on']), *(max(-32768, min(32767, int(round(q)))) for q in pos), c16(u[0], 4096), c16(-u[1], 4096), c16(-u[2], 4096),
                     *(max(0, c16(q)) for q in l['col']), min(65535, int(max(0, l['dec'][0]))), min(65535, int(max(l['dec'][0] + 1, l['dec'][1]))), c16(math.cos(co), 4096))
                o = last[i]
                if o == k or (o and not o[0] and not k[0]): continue
                if o and o[0] == k[0] and all(abs(q - w) <= t_ for q, w, t_ in zip(o[1:], k[1:], (4, 4, 4, 60, 60, 60, 16, 16, 16, 20, 20, 60))): continue      # too small to see
                last[i] = k; K.append(struct.pack('<HBB3h3h3HHHh', t, i, *k))
        b = b'HLG1' + struct.pack('<4BI', a, s, r, 0, len(K)) + b''.join(K); open(os.path.join(out, name + '.lgt'), 'wb').write(b); tot += len(b); m += 1
        print('%-18s points %d spots %d parallel %d, %d keys' % (name, a, s, r, len(K)))
    print('scenes', m, tot, 'bytes')

if __name__ == '__main__':
    ap = argparse.ArgumentParser(); [ap.add_argument('--' + x, required=True) for x in ('pack', 'dem', 'hds', 'out')]; a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    rooms(a.pack, a.out); scenes(a.dem, a.hds, a.out)
