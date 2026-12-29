#!/usr/bin/env python3
"""HIKARI DEMAKE KIT - analyse and patch converted HDKR rooms (version 3) without the source data.

  hdrpatch.py check  ROOM.hdr [...]          report per room (one line each, --json for details)
  hdrpatch.py masks  ROOM.hdr [...] [--write] recompute the camera road chunk masks with the
                                              current camera model (camera.py); masks only grow
                                              (old | new), so no chunk that was drawn disappears

check reports:
  stretch  triangles whose texture density (texels per m^2) is > 6x or < 1/6 of the median of the
           triangles using the same texture, and big enough to see (> 0.05 m^2): the symptom of the
           reducer copying UVs across separate atlas strips (fixed in simplify.py 2026-12-20).
           These need a reconversion: the right UVs are not in the file.
  span     triangles whose UVs span more than the texture (the DS repeats: shows other atlas parts)
  polys    the most front-facing, on-screen triangles any camera view draws (DS limit 2048)
"""
import json
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
from hdk import camera, visibility  # noqa: E402

INV_PRIO = {v: k for k, v in camera.PRIO.items()}


def u(fmt, b, off):
    return struct.unpack_from('<' + fmt, b, off)


# parameter words per GX command (GBATEK)
_NP = {0x00: 0, 0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0, 0x16: 16, 0x17: 12, 0x18: 16, 0x19: 12,
       0x1A: 9, 0x1B: 3, 0x1C: 3, 0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1, 0x27: 1,
       0x28: 1, 0x29: 1, 0x2A: 1, 0x2B: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1, 0x34: 32, 0x40: 1, 0x41: 0}


def gx_triangles(words, scale, org=None):
    x = y = z = 0
    """Run a packed GX display list (the kit's commands: BEGIN, TEXCOORD, VTX_16, COLOR, NORMAL,
    DIF_AMB, SPE_EMI) and return triangles (T,3,3) metres + UVs (T,3,2) texels; quads and strips are
    split into triangles."""
    tris, uvs = [], []
    i, n = 0, len(words)
    prim, verts = 0, []
    st = (0.0, 0.0)

    def emit():
        v = verts
        if prim == 0 and len(v) % 3 == 0 and len(v) >= 3:
            tris.append([v[-3], v[-2], v[-1]])
        elif prim == 1 and len(v) % 4 == 0:
            tris.append([v[-4], v[-3], v[-2]])
            tris.append([v[-4], v[-2], v[-1]])
        elif prim == 2 and len(v) >= 3:
            a, b_, c = v[-3], v[-2], v[-1]
            tris.append([a, b_, c] if len(v) % 2 else [b_, a, c])
        elif prim == 3 and len(v) >= 4 and len(v) % 2 == 0:
            a, b_, c, d = v[-4], v[-3], v[-1], v[-2]          # quad strip: 0,1,3,2
            tris.append([a, b_, c])
            tris.append([a, c, d])
    while i < n:
        w = int(words[i])
        i += 1
        for sh in (0, 8, 16, 24):
            cmd = (w >> sh) & 0xFF
            if cmd not in _NP:
                return _pack(tris, uvs)
            par = [int(x) for x in words[i:i + _NP[cmd]]]
            i += _NP[cmd]
            if cmd == 0x40:
                prim, verts = par[0] & 3, []
            elif cmd == 0x22:
                st = (((par[0] & 0xFFFF) ^ 0x8000) - 0x8000) / 16.0, (((par[0] >> 16) ^ 0x8000) - 0x8000) / 16.0
            elif cmd == 0x23:
                x = ((par[0] & 0xFFFF) ^ 0x8000) - 0x8000
                y = ((par[0] >> 16) ^ 0x8000) - 0x8000
                z = ((par[1] & 0xFFFF) ^ 0x8000) - 0x8000
                verts.append(((x * scale, y * scale, z * scale), st))
                emit()
            elif cmd in (0x25, 0x26, 0x27, 0x28):   # compact vertices: relative to the last one
                lo = ((par[0] & 0xFFFF) ^ 0x8000) - 0x8000
                hi = ((par[0] >> 16) ^ 0x8000) - 0x8000
                if cmd == 0x25:
                    x, y = lo, hi
                elif cmd == 0x26:
                    x, z = lo, hi
                elif cmd == 0x27:
                    y, z = lo, hi
                else:
                    d = [(((par[0] >> sh) & 0x3FF) ^ 0x200) - 0x200 for sh in (0, 10, 20)]
                    x, y, z = x + d[0], y + d[1], z + d[2]
                verts.append(((x * scale, y * scale, z * scale), st))
                emit()
    return _pack(tris, uvs)


def _pack(tris, uvs):
    if not tris:
        return np.zeros((0, 3, 3)), np.zeros((0, 3, 2))
    return (np.array([[v[0] for v in t] for t in tris], float), np.array([[v[1] for v in t] for t in tris], float))


def load(path):
    b = bytearray(open(path, 'rb').read())
    if b[:4] != b'HDKR':
        raise ValueError(path + ': not an HDKR room')
    ver, hsz = u('HH', b, 4)
    if ver != 3:
        raise ValueError(path + ': version %d (need 3)' % ver)
    R = {'b': b, 'path': path, 'name': b[12:36].split(b'\0')[0].decode()}
    R['shift'] = b[48]
    R['fog_end'] = u('H', b, 54)[0] / 100.0
    (tex_off, tex_count, mat_off, mat_count, chunk_off, chunk_count, batch_off, batch_count, list_off,
     list_words, base_off, vtx_count, col_off, cam_off, cam_count, stats_off, pixel_off) = u('17I', b, 68)
    road_off, road_count, mask_off = u('3I', b, 136)
    R.update(chunk_count=chunk_count, road_off=road_off, road_count=road_count, mask_off=mask_off)
    texs = [u('HHBBHII', b, tex_off + 16 * i) for i in range(tex_count)]
    mats = [u('hBBHH', b, mat_off + 8 * i) for i in range(mat_count)]
    words = np.frombuffer(bytes(b[list_off:list_off + 4 * list_words]), '<u4')
    P, UV, TT, CH, TR, ON = [], [], [], [], [], []
    scale = 1.0 / (1 << R['shift'])
    for c in range(chunk_count):
        cx, cy, cz, rad, bf, bc, ntri, _ = u('3hHHHHH', b, chunk_off + 16 * c)
        for k in range(bf, bf + bc):
            m, nt, lw, lws, vf = u('HHIII', b, batch_off + 16 * k)
            tp, tuv = gx_triangles(words[lw:lw + lws], scale)
            nt = len(tp)
            if not nt:
                continue
            P.append(tp)
            UV.append(tuv)
            ti = mats[m][0] if m < len(mats) else -1
            TT.append(np.full(nt, ti))
            CH.append(np.full(nt, c))
            TR.append(np.full(nt, bool(mats[m][2] & 1) if m < len(mats) else False))
            ON.append(np.full(nt, bool(vf >> 31)))
    R['P'] = np.concatenate(P) if P else np.zeros((0, 3, 3))
    R['UV'] = np.concatenate(UV) if UV else np.zeros((0, 3, 2))
    R['tex'] = np.concatenate(TT) if TT else np.zeros(0, int)
    R['chunk'] = np.concatenate(CH) if CH else np.zeros(0, int)
    R['transparent'] = np.concatenate(TR) if TR else np.zeros(0, bool)
    R['oneside'] = np.concatenate(ON) if ON else np.zeros(0, bool)       # see-through, but shown from its front only (tools/oneside.py)
    R['texsize'] = [(t[0], t[1]) for t in texs]
    # collision -> walkable points (feet), like convert.py's walk_pts
    x0, z0, cell, nx, nz, _ = u('hhHHHH', b, col_off)
    cells = np.frombuffer(bytes(b[col_off + 12: col_off + 12 + 4 * nx * nz]), '<u4')
    pool_off = col_off + 12 + 4 * nx * nz
    walk = []
    for i, cv in enumerate(cells):
        nf = (cv >> 24) & 15
        if not nf:
            continue
        first = cv & 0xFFFFFF
        for f in range(nf):
            fy = u('h', b, pool_off + 2 * (first + f))[0] / 100.0
            walk.append((x0 / 100.0 + (i % nx + 0.5) * cell / 100.0, fy, z0 / 100.0 + (i // nx + 0.5) * cell / 100.0))
    R['walk'] = walk
    # camera roads -> camera.py dicts
    roads = []
    for i in range(road_count):
        o = road_off + 52 * i
        rects = []
        for k in range(2):
            v = u('8h', b, o + 16 * k)
            rects.append({'p0': (v[0] / 100, v[1] / 100), 'p1': (v[2] / 100, v[3] / 100),
                          'p2': (v[4] / 100, v[5] / 100), 'y': (v[6] / 100, v[7] / 100)})
        move, prio, size, near = u('4B', b, o + 32)
        wu, up, pitch, yaw, dist, fov = u('hhHHhH', b, o + 36)
        mword = u('I', b, o + 48)[0]
        fovr = fov / 32768 * 2 * math.pi
        r = {'switch': rects[0], 'road': rects[1], 'move': move, 'type': INV_PRIO.get(prio, 1),
             'size': size, 'watch_up': wu / 100, 'up': up / 100, 'pitch': (pitch - 65536 if pitch > 32767 else pitch) / 32768 * 2 * math.pi,
             'yaw': yaw / 32768 * 2 * math.pi, 'dist': dist / 100, 'proj': 224.0 / math.tan(fovr / 2) if fovr > 0 else 448.0,
             'mask_word': mword}
        if near:
            r['near'] = near / 10.0
        roads.append(r)
    R['roads'] = roads
    return R


def tri_area(P):
    return 0.5 * np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1)


def check(R):
    P, UV, tex = R['P'], R['UV'], R['tex']
    wa = tri_area(P)
    a = UV[:, 1] - UV[:, 0]
    c = UV[:, 2] - UV[:, 0]
    ua = 0.5 * np.abs(a[:, 0] * c[:, 1] - a[:, 1] * c[:, 0])
    dens = ua / np.maximum(wa, 1e-9)
    stretch = np.zeros(len(P), bool)
    span = np.zeros(len(P), bool)
    for ti in np.unique(tex):
        if ti < 0:
            continue
        s = (tex == ti) & (wa > 1e-4) & (ua > 0.5)
        if s.sum() < 8:
            continue
        med = np.median(dens[s])
        bad = s & (wa > 0.05) & ((dens > med * 6) | (dens < med / 6))
        stretch |= bad
        w, h = R['texsize'][ti]
        ext = UV[tex == ti].max(1) - UV[tex == ti].min(1)
        sp = np.zeros(len(P), bool)
        sp[tex == ti] = (ext[:, 0] > w + 1) | (ext[:, 1] > h + 1)
        span |= sp
    pc = visibility.poly_counts(P, R['roads'], R['walk'], R['fog_end'] + 0.5) if R['roads'] and R['walk'] else []
    return {'room': R['name'], 'tris': int(len(P)), 'stretch': int(stretch.sum()), 'span': int(span.sum()),
            'stretch_area_m2': round(float(wa[stretch].sum()), 2),
            'polys': int(max(pc)) if len(pc) else 0, 'roads': len(R['roads']), 'chunks': R['chunk_count']}


def masks(R, write=False):
    words = (R['chunk_count'] + 31) // 32
    roads = R['roads']
    if not roads or not R['walk']:
        return {'room': R['name'], 'roads': 0, 'added_chunks': 0}
    sv, _ = visibility.seen(R['P'], R['transparent'], roads, R['walk'], R['fog_end'] + 0.5)
    b = R['b']
    added = 0
    for ri, r in enumerate(roads):
        if not camera.usable(r):
            continue
        o = R['mask_off'] + 4 * r['mask_word']
        old = np.frombuffer(bytes(b[o:o + 4 * words]), '<u4').copy()
        new = old.copy()
        for c in np.unique(R['chunk'][sv[ri]]):
            new[c >> 5] |= np.uint32(1 << (c & 31))
        added += int(sum(bin(int(x)).count('1') for x in (new & ~old)))
        b[o:o + 4 * words] = new.astype('<u4').tobytes()
    if write and added:
        open(R['path'], 'wb').write(bytes(b))
    return {'room': R['name'], 'roads': len(roads), 'added_chunks': added}


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('check', 'masks'):
        print(__doc__)
        sys.exit(1)
    cmd = sys.argv[1]
    files = [a for a in sys.argv[2:] if not a.startswith('--')]
    out = []
    for f in files:
        try:
            R = load(f)
            r = check(R) if cmd == 'check' else masks(R, '--write' in sys.argv)
        except Exception as e:      # noqa: BLE001 - report and go on with the other rooms
            r = {'room': os.path.basename(f), 'error': str(e)}
        out.append(r)
        if '--json' not in sys.argv:
            print(' '.join('%s=%s' % kv for kv in r.items()), flush=True)
    if '--json' in sys.argv:
        print(json.dumps(out, indent=1))


if __name__ == '__main__':
    main()
