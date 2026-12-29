#!/usr/bin/env python3
"""Voices, music and sound effects from the user's OWN files -> DS (local only). GPL-3.0-or-later.
 mksound.py voice <dir of N.adx> <out dir> [rate]     -> vNNN.hda  (HDKA format 1, IMA ADPCM)
 mksound.py music <pack sound dir> <out dir> [rate]   -> <name>.hda, tracks of an .aix mixed as bgm.bin's first area plays them
 mksound.py se <se.bnk> <out file>                     -> se.hsb (engine/kira/sfx.c)"""
import ctypes, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); so = os.path.join(HERE, '_ima.so')
if not os.path.exists(so): subprocess.check_call(['cc', '-O2', '-shared', '-fPIC', '-o', so, os.path.join(HERE, 'ima.c')])
L = ctypes.CDLL(so)
FF = os.environ.get('FFMPEG', 'ffmpeg')
def enc(pcm, ds=False):
    pcm = np.ascontiguousarray(pcm.astype('<i2')); out = np.zeros(len(pcm) // 2 + 16, np.uint8)
    n = (L.ima_ds if ds else L.ima_raw)(pcm.ctypes.data_as(ctypes.c_void_p), len(pcm), out.ctypes.data_as(ctypes.c_void_p)); return out[:n].tobytes()
def hda(path, pcm, rate): open(path, 'wb').write(b'HDKA' + struct.pack('<HHII', 1, 1, rate, len(pcm)) + enc(pcm))
def pcm_of(path, rate, extra=()):
    r = subprocess.run([FF, '-v', 'error', '-i', path, *extra, '-ac', '1', '-ar', str(rate), '-f', 's16le', '-'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if not r.stdout: print('FAIL', path, r.stderr[-200:])
    return np.frombuffer(r.stdout, '<i2')
mode = sys.argv[1]
if mode == 'voice':
    src, out = sys.argv[2:4]; rate = int(sys.argv[4]) if len(sys.argv) > 4 else 11025; os.makedirs(out, exist_ok=True)
    def one(f):
        p = pcm_of(os.path.join(src, f), rate)
        if len(p):
            a = p.astype(float); g = min(3.0, 26000 / max(1.0, np.percentile(np.abs(a), 99.8))); p = np.clip(a * g, -32768, 32767)
            hda('%s/v%03d.hda' % (out, int(f[:-4])), p, rate)
        return len(p) / rate
    with ThreadPoolExecutor(8) as ex: t = sum(ex.map(one, sorted(f for f in os.listdir(src) if f.endswith('.adx'))))
    print('voices %.0f s' % t)
elif mode == 'se':
    d = open(sys.argv[2], 'rb').read(); h = struct.unpack_from('<4s7I', d); _, _, ns, ni, nd, oi, od, base = h
    S = [struct.unpack_from('<4I', d, 32 + 16 * i) for i in range(ns)]; ids = [struct.unpack_from('<2I', d, oi + 8 * i) for i in range(ni)]
    doors = d[od:od + 12 * nd]; rec = []; blob = bytearray(); hl = 16 + 12 * ns + 4 * ni + len(doors); hl2 = (hl + 31) & ~31
    for off, fr, rate, fl in S:
        p = np.frombuffer(d, '<i2', fr, base + off if base + off + fr * 2 <= len(d) else off)
        if rate > 16000:
            n = int(fr * 16000 / rate); p = np.interp(np.arange(n) * rate / 16000, np.arange(fr), p) if fr else p; rate = 16000
        e = enc(p, True); rec.append(struct.pack('<IIHH', hl2 + len(blob), len(e), rate, fl & 1)); blob += e; blob += b'\0' * (-len(blob) & 31)
    ids = [struct.pack('<HH', i & 65535, s) for i, s in sorted(ids) if i < 65536]
    o = b'HSB1' + struct.pack('<3I', ns, len(ids), nd) + b''.join(rec) + b''.join(ids) + doors
    base2 = hl2; o += b'\0' * (base2 - len(o)); open(sys.argv[3], 'wb').write(o + blob)
    print('sounds %d, ids %d, doors %d, %.1f MB' % (ns, len(ids), nd, (len(o) + len(blob)) / 1e6))
elif mode == 'music':
    src, out = sys.argv[2:4]; rate = int(sys.argv[4]) if len(sys.argv) > 4 else 16000; os.makedirs(out, exist_ok=True)
    d = open(os.path.join(src, 'bgm.bin'), 'rb').read(); nf, np_, ns, ng = struct.unpack_from('<4I', d, 8); p = 24
    F = {}
    for i in range(nf): a = struct.unpack_from('<2i32s', d, p + 40 * i); F.setdefault(a[0], a[2].split(b'\0')[0].decode())
    p += 40 * nf; PG = [struct.unpack_from('<2i', d, p + 8 * i)[0] for i in range(np_)]; p += 8 * np_; ST = [struct.unpack_from('<2I', d, p + 8 * i) for i in range(ns)]
    USE = {3: (3, 4, 5), 4: (6,), 5: (7, 8), 6: (9,), 7: (6,), 8: (10,), 9: (6, 7, 8, 9), 10: (10, 11), 11: (14, 16), 12: (12,), 13: (14,), 14: (15,), 15: (17,), 16: (18, 19, 21), 17: (20,), 18: (22,), 19: (22,), 20: (22, 24, 26),
           21: (25,), 22: (27,), 23: (23,), 24: (29, 30), 25: (31, 32), 26: (33,), 27: (34, 35, 36), 28: (35,), 30: (36,), 31: (37,), 32: (38,), 34: (40,), 35: (39, 40), 36: (41, 42), 37: (42,), 38: (43, 44), 39: (44,), 40: (45, 46), 41: (47,), 42: (48, 49, 50, 51), 44: (43, 44), 45: (55, 56, 57), 47: (4,)}
    files = {}
    for root, _, fs in os.walk(os.path.join(src, 'adx')):
        for f in fs: files[os.path.relpath(os.path.join(root, f), os.path.join(src, 'adx')).lower()] = os.path.join(root, f)
    def one(pg):
        rel = F.get(PG[pg], '').lower(); path = files.get(rel) or files.get(rel.replace('.adx', '.aix'))
        if not path: print('page', pg, 'no file', rel); return 0
        info = subprocess.run([FF, '-hide_banner', '-i', path], stderr=subprocess.PIPE).stderr.decode(errors='ignore'); nt = max(1, info.count('Audio:')); w = [1.0] * nt
        if nt > 1:
            c = np.zeros(7); tot = 0
            for s in USE.get(pg, ()):
                off, n = ST[s] if s < ns else (0, 0)
                for i in range(n):
                    a = struct.unpack_from('<8fi7I', d, off + 64 * i); tot += 1
                    for t in range(7): c[t] += a[9 + t] & 1
            w = [c[t] / tot if tot and t < 7 else 0 for t in range(nt)]; m = max(w); w = [x / m if m and x / m >= .5 else 0 for x in w] if m else [1.0] + [0] * (nt - 1)
        mix = None
        for t in range(nt):
            if not w[t]: continue
            x = pcm_of(path, rate, ('-map', '0:a:%d' % t)).astype(float) * w[t]; mix = x if mix is None else mix[:min(len(mix), len(x))] + x[:min(len(mix), len(x))]
        if mix is None or not len(mix): return 0
        mix = np.clip(mix * min(4, 20000 / max(1.0, np.percentile(np.abs(mix), 99.8))), -32768, 32767)[:rate * 150]
        hda('%s/m%02d.hda' % (out, pg), mix, rate); print('page %2d %-26s tracks %s  %.0f s' % (pg, rel, ''.join('1' if x else '0' for x in w), len(mix) / rate)); return len(mix) / rate
    with ThreadPoolExecutor(6) as ex: print('music %.0f s' % sum(ex.map(one, range(1, np_))))
