#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: staged cutscenes -> one streamed DS file per scene (.hds). GPL-3.0-or-later.

  hdkscene.py --data <install data dir> --dem <port demo dir> --actors <dir with cut_*.hka + models> --out DIR [--only a,b]

Rules (read from the open 3DS port's demo.c, behaviour of the PC's DdsPlay):
  * camera = object 1 of the .dds script (position, interest, roll, projection plane), key 0x10 = hard cut;
  * characters: position from the script, show / hide keys, rotation ALWAYS (0, pi, 0): the motion turns the root bone;
  * motion of adr_anim[n] starts at a 0x11 key (one frame earlier than the key), speed / 2048 frames per frame, optional loop.
Motion data is decoded with hdkpose.py (state rules), one pose every third frame. No game data is part of this tool; its output stays on the user's machine.

.hds (little endian): 'HDS2' u16 frames, u8 nchars, u8 0, s16 voice, s16 voice_start, s32 origin_cm[3] (install axes, y up),
  s16 first message, u16 n messages, n x { u16 first, u16 last frame }
  per char 28 bytes: char model[24], u8 nbones, u8 ntrans, u16 0;  then ntrans[] bone numbers per char (padded to 4 in total)
  then blocks of 3 frames: u16 block_bytes (after this word); 3 x { cam: s16 eye[3], at[3], roll, fovy|0x8000=cut;
    per char: s16 x, y, z, u16 flags (1 visible) }; per char pose for the block's first frame: u8 mode (0 same as before, 1 packed,
    |0x80 do not blend towards this pose), mode 1: mask[(nb+7)/8] then changed rotations s16[3] in bone order, then ntrans x s16[3]; pad to 2.
"""
import argparse, glob, math, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from hdkdds import half
import hdkpose

SCREEN_SY, SCR_Z = 448.0, 1.14702


# figures the script switches off although their motion and place go on (the game draws them another way): keep them
# (tools/check/hidden_figs.py lists the candidates: hidden, but moving on inside the picture)
SHOWN = {'fire_agl': ('agl',),          # Angela on the burning stairs, frames 4660..5938
         'geki': ('hhh_mar',),          # Born From a Wish: Maria before the mirror and at the window, from 651 on (AKIRA, 2026-12-28)
         'gero_edi': ('hhh_jms', 'hhh_edi'), 'lau_damasu': ('hhh_jms',),
         'henjee': ('hhh_mar', 'b_d8x')}   # ... and at Ernest's door, from 947 on
if os.environ.get('SHOW'): SHOWN.update({k.split(':')[0]: tuple(k.split(':')[1].split('+')) for k in os.environ['SHOW'].split(',')})      # tests


def parse_dem(path):
    d = open(path, 'rb').read()
    ver, no, total, nch, nanim, nmsg, ms, voice = struct.unpack_from('<IiIIIIii', d, 4)
    vstart, addx, addz, fi, fp = struct.unpack_from('<5f', d, 36)
    o_dds, s_dds, o_anim, o_msgs, o_ch = struct.unpack_from('<5I', d, 56)
    chars = []
    for c in range(nch):
        b = o_ch + c * 64
        nm = [d[b + 16 * i:b + 16 * i + 16].split(b'\0')[0].decode() for i in range(3)]
        kind, cid, lo, hi, n, om = struct.unpack_from('<HHhhII', d, b + 48)
        mot = {}
        for m in range(n):
            mid, fr, sp, loop, _, od, oc = struct.unpack_from('<hHhBBII', d, om + m * 16)
            base = od + 4 * (fr + 1)
            mot[mid] = dict(ofs=struct.unpack_from('<%dI' % fr, d, od), id=mid, frames=fr, speed=sp, loop=loop, data=d[base:base + struct.unpack_from('<I', d, od + 4 * fr)[0]])
        chars.append(dict(name=nm[0], dir=nm[1], model=nm[2], kind=kind, lo=lo, hi=hi, mot=mot))
    return dict(no=no, total=total, voice=voice, vstart=vstart, add=(addx, 0, addz), fp=fp or 1.0, chars=chars,
                anim=struct.unpack_from('<%dh' % nanim, d, o_anim), dds=d[o_dds:o_dds + s_dds], msg_start=ms,
                msgs=[struct.unpack_from('<HH', d, o_msgs + 4 * i) for i in range(nmsg)])


def play(dem):
    """-> per frame: cam (pos, at, roll, plane, cut), chars [(x,y,z,visible)], motion starts {char: [(frame, motion)]}"""
    d = dem['dds']; lights = d[0x14] + d[0x15] + d[0x16]; nch = len(dem['chars']); p = 0x19 + 16 * nch
    cam = dict(pos=[0, 0, 0], at=[0, 0, 0], roll=0.0, plane=0.0); cb = [[0, 0, 0], [0, 0, 0]]
    cp = [[0.0, 0.0, 0.0] for _ in range(nch)]; base = [[0, 0, 0] for _ in range(nch)]; vis = [False] * nch
    starts = [[] for _ in range(nch)]; ai = 0; cuts = set(); recs = {}; fr = struct.unpack_from('<H', d, p)[0]
    def r3(b, raw):
        nonlocal p
        if raw: v = list(struct.unpack_from('<3f', d, p)); p += 12; b[:] = v
        else: v = [x + half(h) for x, h in zip(b, struct.unpack_from('<3H', d, p))]; p += 6
        return v
    while fr != 0xffff:
        obj = d[p + 2]; p += 3; raw = False; go = False
        while obj != 0xff:
            if obj == 0:
                while True:
                    c = d[p]; p += 1
                    if c == 0x0b: break
                    if c == 0x10: raw = True
                    if c == 0x11: go = True
            elif obj == 1:
                while True:
                    c = d[p]; p += 1
                    if c == 3: cam['pos'] = r3(cb[0], raw)
                    elif c == 4: cam['at'] = r3(cb[1], raw)
                    elif c == 5: p += 6
                    elif c == 6: cam['roll'] = half(struct.unpack_from('<H', d, p)[0]); p += 2
                    elif c == 7: cam['plane'] = struct.unpack_from('<f', d, p)[0]; p += 4
                    else: break
            elif obj - 2 < lights:
                size = {1: 0, 2: 0, 3: 12 if raw else 6, 4: 12 if raw else 6, 5: 6, 8: 6, 9: 4, 10: 4}
                while True:
                    c = d[p]; p += 1
                    if c not in size: break
                    p += size[c]
            elif obj - 2 - lights < nch:
                i = obj - 2 - lights
                while True:
                    c = d[p]; p += 1
                    if c == 1: vis[i] = True
                    elif c == 2: vis[i] = False
                    elif c == 3: cp[i] = r3(base[i], raw)
                    else: break
            else: raise ValueError('object %d' % obj)
            obj = d[p]; p += 1
        if raw: cuts.add(fr)
        if go:
            for _ in range(nch):
                if ai >= len(dem['anim']): break
                a = dem['anim'][ai]; ai += 1
                for i, ch in enumerate(dem['chars']):
                    if ch['lo'] <= a <= ch['hi']:
                        if a in ch['mot']: starts[i].append((max(0, fr - 1), ch['mot'][a]))
                        break
        recs[fr] = (tuple(cam['pos']), tuple(cam['at']), cam['roll'], cam['plane'], [tuple(c) for c in cp], list(vis))
        fr = struct.unpack_from('<H', d, p)[0]
    if not any(v for r in recs.values() for v in r[5]):     # only position carriers (bos_pos): they drive the enemy that stands in the room -> draw it
        recs = {k: (*r[:5], [True] * nch) for k, r in recs.items()}
    out = []; cur = recs.get(0) or recs[min(recs)]
    for f in range(dem['total']):
        cur = recs.get(f, cur); out.append(cur + (f in cuts,))
    return out, starts


def convert(name, folder, dem, a, models):
    frames, starts = play(dem); total = dem['total']; warn = []
    for mod in SHOWN.get(name, ()):
        k = [c['model'] for c in dem['chars']].index(mod); frames = [(*r[:5], [v or j == k for j, v in enumerate(r[5])], r[6]) for r in frames]
    ox, oy, oz = [int(round(v)) for v in (frames[0][1][0] / 5, -frames[0][1][1] / 5, -frames[0][1][2] / 5)]
    chars = []
    for i, ch in enumerate(dem['chars']):
        mn = models.get(ch['model'])
        if not mn: warn.append('no model %s for %s' % (ch['model'], ch['name'])); continue
        par, rest, bind = hdkpose.model_of(open(os.path.join(a.actors, mn + '.hka'), 'rb').read()); nb = len(par)
        dec = hdkpose.Decoder(par, rest, bind); bindp = [v for r in bind for v in (*r, 0, 0, 0)]
        poses = []; st = starts[i]; shift = {}
        for _, m in st:                 # a motion whose data starts two bytes early (the last one of fire_agl) reads as noise: all frames, no bytes left = right start
            if 'ok' in m: continue
            m['ok'] = True
            if not hdkpose.fits(m['data'], dec, 0, m['frames']) and hdkpose.fits(m['data'], dec, 2, m['frames']):
                m['data'] = m['data'][2:]; m['ofs'] = None; warn.append('%s motion %d starts 2 bytes later' % (ch['model'], m['id']))
        for _, m in st:                 # does a motion carry the figure further than a bone offset can hold (8 m)?
            hdkpose.read_all(m['data'], dec, 0, m['frames'], m['ofs'])
        dec.free = getattr(dec, 'far', 0) > 32767; dec.far = 0
        for f in range(0, total, 3):
            on = [s for s in st if s[0] <= f]
            if not on: on = st[:1]
            if not on or not on[-1][1]['frames']: poses.append((bindp, 0)); continue
            s, m = on[-1]; n = m['frames']; t = max(0, f - s) * m['speed'] / 2048
            if t < 0: t = t + n - 1; t = (t % n if m['loop'] else 0) if t < 0 else t
            if m['loop'] and t >= n: t %= n
            if 'pose' not in m: m['pose'] = [q.reshape(-1).tolist() for q in hdkpose.read_all(m['data'], dec, 0, n, m['ofs'])]; m['roots'] = dec.roots
            if len(m['pose']) < n: warn.append('%s motion %d: %d of %d frames' % (ch['model'], m['id'], len(m['pose']), n)); m['frames'] = n = len(m['pose'])
            if not n: poses.append((bindp, 0)); continue
            poses.append((m['pose'][min(int(t), n - 1)], 1 if any(f - 3 < s2[0] <= f for s2 in st) else 0))
        if dec.free:                    # -> the figure's place per frame (stage units; the engine turns every figure by half a turn)
            for f in range(total):
                on = [s for s in st if s[0] <= f] or st[:1]
                if not on or not on[-1][1].get('roots'): continue
                s, m = on[-1]; n = len(m['roots']); t = max(0, f - s) * m['speed'] / 2048
                if m['loop'] and t >= n: t %= n
                x, y, z = m['roots'][min(max(int(t), 0), n - 1)] * 500 / 4096; shift[f] = (-x, -y, z)
            warn.append('%s carried by its motion' % ch['model'])
        if getattr(dec, 'far', 0) > 32767: warn.append('%s bone offset %.1f m clipped' % (ch['model'], dec.far / 4096))
        tr = [b for b in range(nb) if any(p[0][b * 6 + j] for p in poses for j in (3, 4, 5))]
        chars.append(dict(i=i, model=mn, nb=nb, tr=tr, poses=poses, shift=shift))
    out = bytearray(b'HDS2' + struct.pack('<HBBhh3ihH', total, len(chars), 0, dem['voice'], int(round(dem['vstart'])), ox, oy, oz, dem['msg_start'], len(dem['msgs'])))
    for x, y in dem['msgs']: out += struct.pack('<HH', x, y)
    for c in chars: out += struct.pack('<24sBBH', c['model'].encode(), c['nb'], len(c['tr']), 0)
    tl = b''.join(bytes(c['tr']) for c in chars); out += tl + b'\0' * (-len(tl) % 4)
    S = lambda v: max(-32768, min(32767, int(round(v))))
    ax, _, az = dem['add']; last = [None] * len(chars)
    def cm(v, add=True):
        X, Y, Z = v; X += ax; Z += az
        return S(X / 5 - ox), S(-Y / 5 - oy), S(-Z / 5 - oz)
    for bi, f0 in enumerate(range(0, total, 3)):
        b = bytearray()
        for f in range(f0, f0 + 3):
            pos, at, roll, plane, cp, vis, cutf = frames[min(f, total - 1)]
            z = plane * SCR_Z * dem['fp']; z = z if z >= 50 else SCREEN_SY
            fov = int(2 * math.atan(SCREEN_SY / 2 / z) * 32768 / (2 * math.pi)) & 0x7fff
            b += struct.pack('<8h', *cm(pos), *cm(at), S(roll * 32768 / (2 * math.pi)), fov - 32768 if cutf else fov)
            for c in chars: b += struct.pack("<3hH", *cm([u + v for u, v in zip(cp[c["i"]], c["shift"].get(min(f, total - 1), (0, 0, 0)))]), 1 if vis[c["i"]] else 0)
        for k, c in enumerate(chars):
            pose, noblend = c['poses'][bi]; nb = c['nb']; old = last[k]
            if old is None: ch = list(range(nb)); new = list(pose)
            else:
                new = list(old); ch = []
                for bn in range(nb):
                    if any(abs(((pose[bn * 6 + j] - old[bn * 6 + j] + 16384) & 32767) - 16384) > 40 for j in range(3)): ch.append(bn)
                for bn in ch: new[bn * 6:bn * 6 + 3] = pose[bn * 6:bn * 6 + 3]
                trd = any(abs(pose[bn * 6 + j] - old[bn * 6 + j]) > 12 for bn in c['tr'] for j in (3, 4, 5))
                if not ch and not trd: b.append(0x80 if noblend else 0); continue
            for bn in c['tr']: new[bn * 6 + 3:bn * 6 + 6] = pose[bn * 6 + 3:bn * 6 + 6]
            last[k] = new; mask = bytearray((nb + 7) // 8)
            for bn in ch: mask[bn >> 3] |= 1 << (bn & 7)
            b.append(1 | (0x80 if noblend else 0)); b += mask
            for bn in ch: b += struct.pack('<3h', *new[bn * 6:bn * 6 + 3])
            for bn in c['tr']: b += struct.pack('<3h', *new[bn * 6 + 3:bn * 6 + 6])
        if len(b) & 1: b.append(0)
        out += struct.pack('<H', len(b)) + b
    return bytes(out), [c['model'] for c in chars], warn


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--data', required=True); ap.add_argument('--dem', required=True)
    ap.add_argument('--actors', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default='')
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    models = {}
    for p in glob.glob(os.path.join(a.actors, '*.hka')):
        n = os.path.basename(p)[:-4]
        if not n.startswith('cut_') and '_' in n: models.setdefault(n.split('_', 1)[1], n)
    fold = {}
    for l in open(os.path.join(a.dem, 'demos.txt')):
        w = l.split()
        m = re.search(r'demo2?/(\S+)/[^/]+\.dds', l)
        if w and m: fold[w[0]] = m.group(1)
    only = set(a.only.split(',')) if a.only else None; used = set(); size = 0; n = 0; bad = 0
    for p in sorted(glob.glob(os.path.join(a.dem, '*.dem'))):
        name = os.path.basename(p)[:-4]
        if only and name not in only: continue
        try:
            dem = parse_dem(p); b, md, warn = convert(name, fold.get(name, name), dem, a, models)
        except Exception as e:
            print('FAILED', name, repr(e)); bad += 1; continue
        open(os.path.join(a.out, name + '.hds'), 'wb').write(b); used |= set(md); size += len(b); n += 1
        print('%-20s %5d frames %6.0f KB  %s%s' % (name, dem['total'], len(b) / 1024, ' '.join(md), ('  ! ' + '; '.join(warn)) if warn else ''), flush=True)
    open(os.path.join(a.out, 'models.txt'), 'w').write('\n'.join(sorted(used)) + '\n')
    print('scenes %d, failed %d, %.1f MB, models %d' % (n, bad, size / 1048576, len(used)))


if __name__ == '__main__':
    main()
