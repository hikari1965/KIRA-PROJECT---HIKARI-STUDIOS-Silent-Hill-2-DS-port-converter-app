#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: staged scenes (.dem of the open 3DS port's pack) whose figures play the wrong piece of an animation file. GPL-3.0-or-later.

usage: fixdem.py <install dir (with sh2pc.exe and data/)> <port pack demo dir> <sh2conv dir> <out dir>

The port's converter tries two places for a motion: the offset in the game's own table and "right behind the last one" (0 for the first), and of
two that end cleanly it takes the smoother one. For scenes that share an .anm (tobira_a / tobira_b: James at the fire escape) that is the wrong one: he
stands still and slides. Here the game's own offset wins whenever a motion of the right length starts there and ends where another one starts or at
the end of the file. Writes only the scenes it mends."""
import glob, os, re, struct, sys
I, F, T, O = sys.argv[1:5]; sys.path.insert(0, T); os.chdir(T)
import demos, pcexe, sh2mdl
exe = pcexe.Exe(os.path.join(I, 'sh2pc.exe')); os.makedirs(O, exist_ok=True); D = os.path.join(I, 'data')
fold = {}
for l in open(F + '/demos.txt'):
    m = re.match(r'(\S+)\s+0x\w+ 0x\w+\s+\S+\s+(demo\S+)/', l)
    if m: fold[m.group(1)] = m.group(2)
def rootsof(c):            # bones and roots as the converter sees them
    kind = c[3]; name = c[0].split(b'\0')[0].decode(); return kind, name
for p in sorted(glob.glob(F + '/*.dem')):
    key = os.path.basename(p)[:-4]; d = bytearray(open(p, 'rb').read()); h = struct.unpack('<4sIiIIIIiifffffIIIII', d[:76]); done = []
    if key not in fold: continue
    for i in range(h[4]):
        c = struct.unpack('<16s16s16sHHhhII', d[h[-1] + 64 * i:h[-1] + 64 * i + 64]); kind, name = rootsof(c)
        for k in range(c[7]):
            at = c[8] + 16 * k; m = struct.unpack('<hHhBxII', d[at:at + 16]); r, off = demos.motion_of(exe, kind, m[0])
            if r is None or off is None: continue
            t = struct.unpack_from('<%dI' % (m[1] + 1), d, m[4]); o = m[4] + 4 * (m[1] + 1); blob = bytes(d[o:o + t[-1]])
            for f in demos.anm_candidates(D, os.path.join(D, fold[key]), name):
                b = demos.anm_bytes(f); used = b.find(blob)
                if used < 0: continue
                if abs(used - off) < 4 or b[off:off + len(blob)] == blob: break
                mdl = demos.model_for(D, name, 'demo2' in fold[key])[2]; ske = sh2mdl.load_mdl(mdl); best = (ske.bone_count, list(ske.parents == 255))
                q = demos.anm_frames(b, used, m[1], *best)
                if not q or [x - used for x in q] != list(t): print(key, name, m[0], 'layout not understood'); break
                bounds = demos.motion_bounds(exe, kind); src = None
                for f2 in [f] + [x for x in demos.anm_candidates(D, os.path.join(D, fold[key]), name) if x != f]:
                    b2 = demos.anm_bytes(f2); q = demos.anm_frames(b2, off, r[1], *best) if off < len(b2) else None
                    if q and (len(b2) - q[-1] < 4 or any(0 <= x - q[-1] < 64 for x in bounds if x > off)): src = (f2, b2, q); break
                if not src: print('%s %s motion %d: used %d, table says %d, but nothing fits there: left alone' % (key, name, m[0], used, off)); break
                f2, b2, q = src
                if b2[q[0]:q[0] + min(len(blob), q[-1] - q[0])] == blob[:q[-1] - q[0]]: print(key, name, m[0], 'same piece, other place: fine'); break
                q = q[:max(0, min(r[4], r[1] - 1)) + 2]; new = struct.pack('<%dI' % len(q), *[x - q[0] for x in q]) + b2[q[0]:q[-1]]
                while len(d) & 3: d.append(0)
                struct.pack_into('<I', d, at + 8, len(d)); struct.pack_into('<H', d, at + 2, len(q) - 1); d += new; done.append((name, m[0]))
                print('%s %s motion %d: %d -> %d of %s' % (key, name, m[0], used, off, os.path.relpath(f2, D))); break
    if done: open(os.path.join(O, key + '.dem'), 'wb').write(d)
