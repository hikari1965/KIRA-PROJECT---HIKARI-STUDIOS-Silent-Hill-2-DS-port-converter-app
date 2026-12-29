#!/usr/bin/env python3
"""small helpers of make_rom.py. GPL-3.0-or-later"""
import glob, json, os, shutil, subprocess, sys, tempfile
H = os.path.dirname(os.path.abspath(__file__)); c, *a = sys.argv[1:]
if c == 'overlay':                                 # mended scenes over the first version
    n = [shutil.copy(f, a[1]) for f in glob.glob(a[0] + '/*.dem')]; print(len(n), 'scenes mended')
elif c == 'origins':                               # boxes of street maps cut to the part that is really there
    o = json.load(open(a[0])); f = json.load(open(a[1])); [o[r].__setitem__(slice(3, 7), b) for r, b in f.items() if isinstance(o.get(r), list)]; json.dump(o, open(a[0], 'w'))
elif c == 'scenecams':                             # where the cameras of the staged scenes stand: rooms keep what those see
    sys.path.insert(0, H + '/tools'); import scenecams; out = {}
    for f in sorted(glob.glob(a[0] + '/*.hds')):
        fr, o, cam, ch = scenecams.load(f); v = []; last = None
        for i, (e, t, fov, cut) in enumerate(cam):
            if (cut or i % 20 == 0 or i == len(cam) - 1) and fov > .05 and last != (e, t): v.append([round(x, 3) for x in e + t + [min(fov, 1.75)]]); last = (e, t)
        out[os.path.basename(f)[:-4]] = v
    json.dump(out, open(a[1], 'w')); print(len(out), 'scenes')
elif c == 'words':                                 # the 19 words of the trunk's lock, from the program of the game (0x88f670)
    import struct
    d = open(a[0], 'rb').read(); pe = struct.unpack_from('<I', d, 60)[0]; o = pe + 24 + struct.unpack_from('<H', d, pe + 20)[0]; at = 0x88f670 - struct.unpack_from('<I', d, pe + 52)[0]; w = b''
    for k in range(struct.unpack_from('<H', d, pe + 6)[0]):
        z, va, rs, ro = struct.unpack_from('<4I', d, o + 40 * k + 8)
        if va <= at < va + rs: w = d[ro + at - va:][:76]
    if len(w) != 76 or not all(97 <= x < 123 for x in w): sys.exit('the words of the trunk are not where they should be in sh2pc.exe')
    open(a[1], 'wb').write(w)
elif c == 'icon':                                  # James at the mirror, second 11.5 of the game's first film: the picture of the game in the DS menu
    d = tempfile.mkdtemp(); f = d + '/f.png'; r = subprocess.run([os.environ['FFMPEG'], '-v', 'error', '-y', '-ss', '11.5', '-i', a[0], '-frames:v', '1', f])
    if r.returncode or not os.path.exists(f): sys.exit('the first film cannot be read')
    r = subprocess.run([sys.executable, H + '/tools/mkicon.py', f, '343', '0', '250', a[1]]); shutil.rmtree(d); sys.exit(r.returncode)
elif c == 'opening':                               # GAME PACK OUT : the script of the opening with the player's own texts, its captions and its three pictures
    import re, struct
    sys.path.insert(0, H + '/converter'); from PIL import Image; from hdk.readers.sh2pc import decode_dxt
    G, P, O = a[:3]; os.makedirs(O, exist_ok=True); M = {}
    def msg(st, n):
        if st not in M: M[st] = open('%s/events/s%s.msg' % (P, st), 'rb').read()
        d = M[st]; return d[struct.unpack_from('<I', d, 8 + 4 * n)[0]:].split(b'\0')[0].decode('latin-1').replace('"', "''").strip()
    t = open(H + '/config/opening.hks').read(); t = re.sub(r'\{(\d\d):(\d+)\}', lambda m: '"%s"' % ' '.join(msg(m[1], int(m[2])).split()), t); open(O + '/main.hks', 'w', encoding='latin-1').write(t)
    def sub(name, L): open('%s/%s.sub' % (O, name), 'w', encoding='latin-1').write(''.join('%d|%d||%s\n' % (x, y, m.replace("''", '"').replace('\n', '|')) for x, y, m in L)); print(name, len(L), 'captions')
    for k, st in (('tenbou', '03'), ('haka_agl', '04'), ('haka_agl_h', '04'), ('haka_agl_i', '04')):           # the scene file says when each line starts and ends (30 pictures a second), counted from the start of the voice
        d = open('%s/demo/%s.dem' % (P, k), 'rb').read(); n, first, voice = struct.unpack_from('<Iii', d, 24); v0 = max(0, struct.unpack_from('<f', d, 36)[0]); at = struct.unpack_from('<I', d, 68)[0]
        sub('v%03d' % voice, [(max(0, round((q[0] - v0) * 100 / 3)), round((q[1] - v0) * 100 / 3), msg(st, first + i)) for i, q in enumerate(struct.unpack_from('<2H', d, at + 4 * i) for i in range(n))])
    sub('hakaba', [(x, y, msg('04', n)) for x, y, n in ((18800, 20300, 5), (20800, 24700, 6), (25100, 26500, 7), (27700, 28800, 8), (32700, 33600, 9))])      # a film: times taken by ear
    def tex(n): d = open('%s/data/pic/out/%s.tex' % (G, n), 'rb').read(); z = 256 if len(d) < 100000 else 512; return Image.fromarray(decode_dxt(d[0x50:], z, z, 3)).convert('RGBA')
    def save(i, n):
        q = i.convert('RGB').resize((256, 192), Image.LANCZOS).quantize(colors=255, dither=Image.FLOYDSTEINBERG); c5 = (q.getpalette() + [0] * 765)[:765]
        open('%s/%s.pic' % (O, n), 'wb').write(b'HPIC' + struct.pack('<HH', 256, 192) + struct.pack('<256H', 0, *(c5[3 * k] >> 3 | c5[3 * k + 1] >> 3 << 5 | c5[3 * k + 2] >> 3 << 10 for k in range(255))) + bytes(v + 1 for v in q.tobytes()))
    car = tex('p_incar').crop((0, 64, 512, 448)); save(car, 'incar'); car.alpha_composite(tex('p_incar_map').resize((300, 300), Image.LANCZOS), (106, 40)); save(car, 'incar_map'); save(tex('p_redpaper').crop((0, 64, 512, 448)), 'redpaper')
    # the part of the town map around the road and the forest, for the lower screen (engine/source/ui.c shows it at double size)
    d = open(G + '/data/pic/map/outmap.tex', 'rb').read(); m = Image.fromarray(decode_dxt(d[-1024 * 1024:], 1024, 1024, 3)).convert('RGB').crop((440, 500, 960, 900)).resize((128, 96), Image.LANCZOS).point(lambda v: int(v * .8))
    q = m.quantize(colors=192, method=Image.MEDIANCUT, dither=Image.FLOYDSTEINBERG); c5 = (q.getpalette() + [0] * 576)[:576]
    open(O + '/map.hkp', 'wb').write(struct.pack('<4sHHHH', b'HKP1', 128, 96, 192, 16) + struct.pack('<192H', *(c5[3 * k] >> 3 | c5[3 * k + 1] >> 3 << 5 | c5[3 * k + 2] >> 3 << 10 for k in range(192))) + bytes(v + 16 for v in q.tobytes()))
