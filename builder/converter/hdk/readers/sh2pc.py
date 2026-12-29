"""Reader for one PC game's room files (the 2001-era Konami PC "map" container, magic 0x20010510).

This is the only game-specific part of the toolkit: it READS the user's own installed files and
hands generic geometry + textures to the converter. It contains no game data and no game logic.

Layout used (own implementation, written from these public format notes; credit to their authors):
  - Polymega / SilentHillDatabase and alanm20/SH2_map (map container, meshes, DXT textures)
  - the sh23ds project's format notes (GPL-3.0, ankushKun) for the vertex-section strides and the
    unit scale (500 units = 1 m)
No code was copied; see DESIGN.md "Readers".

  file      u32 magic, u32 size, u32 subfile_count, u32 0
  subfile   u32 type, u32 length, u32, u32, body
    type 1  geometry: u32 magic, u32 geo_count, u32 geo_size, u32 material_count
            geo_count x { u32 id, u32 size, u32 opaque_ofs, u32 transparent_ofs, u32 decal_ofs }
            material_count x { u16 mode, u16 texture_id, u32 color, u32 overlay, f32 spec } (16 B)
    type 2  textures: 16 B header, then records { u32 id, u16 x4, u32 sprite_count, 20 B } and
            sprite_count x { 32 B header (w @+8, h @+10, fmt @+12, length @+16), data } until id 0
  mesh group  u32 count, count x u32 offset; each mesh: f32 bbox[8], u32 vtx_ofs, u32 idx_ofs,
            u32 idx_len, u32, u32 part_group_count, groups { u32 material, u32 section, u32 parts,
            parts x { u16 len, u8, u8 prim (1 strip, 2 fan, 3 list), u16, u16 } }
  vertex sections  u32, u32 count, count x { u32 ofs, u32 stride, u32 length }, data
            stride 0x14 pos+uv, 0x18 pos+bgra+uv, 0x20 pos+normal+uv, 0x24 pos+normal+bgra+uv
"""
import glob
import os
import struct

import numpy as np

from ..scene import Scene, Mesh

MAGIC = 0x20010510
UNITS_PER_M = 500.0
FMT_KIND = {0x100: 1, 0x101: 3, 0x102: 3, 0x103: 5, 0x104: 5}


# ------------------------------------------------------------------ DXT (BC1/BC2/BC3) decode
def _rgb565(c):
    r = (c >> 11) & 31
    g = (c >> 5) & 63
    b = c & 31
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1).astype(np.int32)


def decode_dxt(data, w, h, kind):
    """Returns (h, w, 4) uint8 RGBA. kind 1 = DXT1, 3 = DXT3, 5 = DXT5."""
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    bs = 8 if kind == 1 else 16
    blk = np.frombuffer(data, np.uint8, bw * bh * bs).reshape(-1, bs)
    cb = blk[:, -8:]
    c0 = cb[:, 0].astype(np.uint32) | (cb[:, 1].astype(np.uint32) << 8)
    c1 = cb[:, 2].astype(np.uint32) | (cb[:, 3].astype(np.uint32) << 8)
    bits = cb[:, 4:8].copy().view('<u4')[:, 0]
    p0, p1 = _rgb565(c0), _rgb565(c1)
    four = (c0 > c1) | (kind != 1)
    pal = np.zeros((len(blk), 4, 4), np.int32)
    pal[:, 0, :3], pal[:, 1, :3] = p0, p1
    pal[:, 2, :3] = np.where(four[:, None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
    pal[:, 3, :3] = np.where(four[:, None], (p0 + 2 * p1) // 3, 0)
    pal[:, :, 3] = 255
    pal[:, 3, 3] = np.where(four, 255, 0)
    sel = (bits[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    px = np.take_along_axis(pal, sel[:, :, None].astype(np.int64).repeat(4, 2), 1)
    if kind == 3:
        a = blk[:, :8]
        px[:, :, 3] = np.stack([a & 15, a >> 4], -1).reshape(-1, 16).astype(np.int32) * 17
    elif kind == 5:
        a0, a1 = blk[:, 0].astype(np.int32), blk[:, 1].astype(np.int32)
        ab = np.zeros(len(blk), np.uint64)
        for i in range(6):
            ab |= blk[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
        asel = ((ab[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int64)
        ap = np.zeros((len(blk), 8), np.int32)
        ap[:, 0], ap[:, 1] = a0, a1
        eight = a0 > a1
        for i in range(1, 7):
            v8 = ((7 - i) * a0 + i * a1) // 7
            v6 = ((5 - i) * a0 + i * a1) // 5 if i < 5 else (0 if i == 5 else 255)
            ap[:, i + 1] = np.where(eight, v8, v6)
        px[:, :, 3] = np.take_along_axis(ap, asel, 1)
    img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return np.ascontiguousarray(img[:h, :w]).astype(np.uint8)


# ------------------------------------------------------------------ geometry
def _to_list(idx, prim):
    if prim == 3:
        return idx[:len(idx) // 3 * 3].reshape(-1, 3)
    if len(idx) < 3:
        return np.zeros((0, 3), np.int64)
    n = len(idx) - 2
    if prim == 2:
        t = np.stack([np.full(n, idx[0]), idx[1:-1], idx[2:]], 1)
    else:
        a, b, c = idx[:-2], idx[1:-1], idx[2:]
        odd = (np.arange(n) & 1) == 1
        t = np.stack([np.where(odd, b, a), np.where(odd, a, b), c], 1)
    keep = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])
    return t[keep]


def _sections(d, base):
    _, count = struct.unpack_from('<II', d, base)
    info = [struct.unpack_from('<III', d, base + 8 + 12 * j) for j in range(count)]
    start = base + 8 + 12 * count
    out = []
    for ofs, stride, length in info:
        raw = np.frombuffer(d, np.uint8, length, start + ofs).reshape(-1, stride)
        f = raw.view('<f4')
        n = len(raw)
        pos = f[:, 0:3].astype(np.float64)
        col = np.full((n, 4), 255, np.uint8)
        nrm = np.zeros((n, 3))
        if stride == 0x14:
            uv = f[:, 3:5]
        elif stride == 0x18:
            uv = f[:, 4:6]
            col = raw[:, 12:16][:, [2, 1, 0, 3]]
        elif stride == 0x20:
            nrm, uv = f[:, 3:6], f[:, 6:8]
        elif stride >= 0x24:
            nrm, uv = f[:, 3:6], f[:, 7:9]
            col = raw[:, 24:28][:, [2, 1, 0, 3]]
        else:
            uv = np.zeros((n, 2))
        out.append((pos, uv.astype(np.float64), col.copy(), np.asarray(nrm, np.float64)))
    return out


def _mesh_group(d, base, group, meshes):
    count = struct.unpack_from('<I', d, base)[0]
    for ofs in struct.unpack_from('<%dI' % count, d, base + 4):
        m = base + ofs
        vtx_ofs, idx_ofs, idx_len, _, pg = struct.unpack_from('<5I', d, m + 32)
        idx = np.frombuffer(d, '<u2', idx_len // 2, m + idx_ofs).astype(np.int64)
        secs = _sections(d, m + vtx_ofs)
        p, cur, acc = m + 52, 0, {}
        for _ in range(pg):
            mat, sec, parts = struct.unpack_from('<3I', d, p)
            p += 12
            for _ in range(parts):
                ln, _, prim, _, _ = struct.unpack_from('<HBBHH', d, p)
                p += 8
                n = ln * 3 if prim == 3 else ln
                acc.setdefault((mat, sec), []).append(_to_list(idx[cur:cur + n], prim))
                cur += n
        for (mat, sec), parts in acc.items():
            tris = np.concatenate(parts)
            if len(tris):
                _add(meshes, group, secs[sec], mat, tris)


def _decals(d, base, meshes):
    count = struct.unpack_from('<I', d, base)[0]
    for ofs in struct.unpack_from('<%dI' % count, d, base + 4):
        g = base + ofs
        vtx_ofs, idx_ofs, idx_len, nd = struct.unpack_from('<4I', d, g + 32)
        idx = np.frombuffer(d, '<u2', idx_len // 2, g + idx_ofs).astype(np.int64)
        secs = _sections(d, g + vtx_ofs)
        p, cur = g + 48, 0
        for _ in range(nd):
            mat, sec, ln, sc = struct.unpack_from('<4I', d, p)
            p += 16
            parts = []
            for _ in range(sc):
                parts.append(_to_list(idx[cur:cur + ln], 1))
                cur += ln
            tris = np.concatenate(parts) if parts else np.zeros((0, 3), np.int64)
            if len(tris):
                _add(meshes, 'decal', secs[sec], mat, tris)


def _add(meshes, group, sec, mat, tris):
    pos, uv, col, nrm = sec
    used, remap = np.unique(tris, return_inverse=True)
    # game units, y down -> metres, y up (180 deg turn about X keeps the winding)
    p = pos[used] / UNITS_PER_M * np.array([1.0, -1.0, -1.0])
    meshes.append(Mesh(group=group, material=mat, positions=p, uvs=uv[used], colors=col[used],
                       tris=remap.reshape(-1, 3)))


def _textures(d, p, out):
    p += 16
    while True:
        tid = struct.unpack_from('<I', d, p)[0]
        if tid == 0:
            return
        sprites = struct.unpack_from('<I', d, p + 12)[0]
        p += 32
        for _ in range(sprites):
            w, h = struct.unpack_from('<HH', d, p + 8)
            fmt, length = struct.unpack_from('<II', d, p + 12)
            p += 32
            if length:
                if tid not in out:
                    out[tid] = (w, h, FMT_KIND.get(fmt, 3), bytes(d[p:p + length]))
                p += length


def read_map(path):
    """-> (meshes, materials [(mode, texture_id, rgba)], raw textures {id: (w, h, kind, bytes)})"""
    d = open(path, 'rb').read()
    magic, _, subs, _ = struct.unpack_from('<4I', d, 0)
    if magic != MAGIC:
        raise ValueError('%s: not a supported map file' % path)
    meshes, mats, texs, parts = [], [], {}, []
    p = 16
    for _ in range(subs):
        st, sl, _, _ = struct.unpack_from('<4I', d, p)
        body = p + 16
        if st == 1:
            _, gc, gsize, mc = struct.unpack_from('<4I', d, body)
            g = body + 16
            for _ in range(gc):
                gid, size, oo, to, do = struct.unpack_from('<5I', d, g)
                first = len(meshes)
                if oo:
                    _mesh_group(d, g + oo, 'opaque', meshes)
                if to:
                    _mesh_group(d, g + to, 'transparent', meshes)
                if do:
                    _decals(d, g + do, meshes)
                if gid & 255:                 # a variant the stage code switches (part group in the high byte)
                    parts.extend((k, gid) for k in range(first, len(meshes)))
                g += size
            mp = body + gsize
            for i in range(mc):
                mode, tex, color, _, _ = struct.unpack_from('<HHIIf', d, mp + 16 * i)
                mats.append((mode, tex, color))
        elif st == 2:
            _textures(d, body, texs)
        p = body + sl
    # switched parts get their own copies of their materials: {'part': (map number + group) << 8 | variant}, see engine g_partMask
    no = int(''.join(c for c in os.path.basename(path)[2:-4] if c.isdigit()) or 0)
    copies = {}
    for k, gid in parts:
        m = meshes[k]
        key = (m.material, gid)
        if key not in copies and m.material < len(mats):
            mats.append(tuple(mats[m.material][:3]) + (((no + (gid >> 8)) & 255) << 8 | (gid & 255),))
            copies[key] = len(mats) - 1
        m.material = copies.get(key, m.material)
    return meshes, mats, texs


# ------------------------------------------------------------------ camera roads (.cam)
# A .cam file is an array of 128-byte records ended by a record with flag bit 0 set:
#   +0x00 switch area, +0x20 road (camera) area: each f32 x0,z0, x1,z1 (pivot corner), x2,z2,
#         y_low, y_high (Y down: y_low is the numerically larger value)
#   +0x40 i32 kind, flags, area size (0 tiny .. 3 outdoor), road type, y mode; f32 watch height
#         offset, trace height; i32 road direction; f32 projection (screen distance in 448-line
#         pixels), projection volume, blend seconds; i32 move type; +0x70 4 x f32 type parameters
# Layout from the sh23ds notes (GPL-3.0; read only). Placeholder values (10000, 10001, ...) are
# replaced by the defaults the notes list. The road is handed on as generic camera data.
_CAM_REC = 128


def _cam_val(v, table):
    return table.get(v, v)


def read_cam(path):
    d = open(path, 'rb').read()
    out = []
    for o in range(0, len(d) - _CAM_REC + 1, _CAM_REC):
        sw = struct.unpack_from('<8f', d, o)
        rd = struct.unpack_from('<8f', d, o + 0x20)
        kind, flags, size_t, rtype, ymode = struct.unpack_from('<5i', d, o + 0x40)
        if flags & 1:
            break
        watch_hy, trace_hy = struct.unpack_from('<2f', d, o + 0x54)
        rdir, = struct.unpack_from('<i', d, o + 0x5C)
        proj, _, proj_sec = struct.unpack_from('<3f', d, o + 0x60)
        mv, = struct.unpack_from('<i', d, o + 0x6C)
        prm = list(struct.unpack_from('<4f', d, o + 0x70))
        watch_hy = _cam_val(watch_hy, {10000.0: -300.0, 10001.0: -375.0, 10002.0: -600.0})
        proj = _cam_val(proj, {0.0: 448.0, 10001.0: 384.0})
        if mv == 0:
            prm[0] = _cam_val(prm[0], {10000.0: -500.0, 10001.0: -125.0})
        elif mv == 2:
            prm[0] = _cam_val(prm[0], {10000.0: -0.52359879})

        def area(a):   # -> metres, Y up: corners (x, z) and (y_lo, y_hi)
            return {'p0': (a[0] / UNITS_PER_M, -a[1] / UNITS_PER_M), 'p1': (a[2] / UNITS_PER_M, -a[3] / UNITS_PER_M),
                    'p2': (a[4] / UNITS_PER_M, -a[5] / UNITS_PER_M),
                    'y': (-a[6] / UNITS_PER_M, -a[7] / UNITS_PER_M)}
        r = {'switch': area(sw), 'road': area(rd), 'size': max(0, min(3, size_t)), 'type': rtype,
             'move': mv, 'flags': flags, 'watch_up': -watch_hy / UNITS_PER_M, 'proj': proj, 'blend': proj_sec}
        if mv == 0:      # chase: height offset
            r['up'] = -prm[0] / UNITS_PER_M
        elif mv == 1:    # settle: base angle range
            r['angles'] = (prm[0], prm[1])
        elif mv == 2:    # fixed angle: pitch, yaw, height offset, distance to the watch point
            r['pitch'], r['yaw'], r['up'], r['dist'] = prm[0], prm[1], -prm[2] / UNITS_PER_M, prm[3] / UNITS_PER_M
        elif mv == 4:    # circle: origin (0,0 = a switch-area corner), angle, radius
            r['origin'] = (prm[0] / UNITS_PER_M, -prm[1] / UNITS_PER_M) if prm[0] and prm[1] else None
            r['yaw'], r['radius'] = prm[2], prm[3] / UNITS_PER_M
        out.append(r)
    return out


def load_roads(game_dir, room, bbox=None):
    """Camera roads of a room: <room>.cam, plus roads of the area-wide <area>GB.cam whose switch
    area overlaps the room's bounding box (bbox = (lo, hi) in metres, Y up) for the open areas."""
    bg = _bg(game_dir)
    path = _room_path(bg, room)
    area = os.path.basename(os.path.dirname(path))
    roads = []
    cam = os.path.splitext(path)[0] + '.cam'
    if os.path.exists(cam):
        roads += read_cam(cam)
    gb = os.path.join(bg, area, area + 'GB.cam')
    if os.path.exists(gb) and bbox is not None:
        lo, hi = bbox
        for r in read_cam(gb):
            xs = [r['switch'][k][0] for k in ('p0', 'p1', 'p2')]
            zs = [r['switch'][k][1] for k in ('p0', 'p1', 'p2')]
            x3, z3 = xs[0] + xs[2] - xs[1], zs[0] + zs[2] - zs[1]
            xs.append(x3)
            zs.append(z3)
            if min(xs) <= hi[0] and max(xs) >= lo[0] and min(zs) <= hi[2] and max(zs) >= lo[2]:
                roads.append(r)
    return roads


# ------------------------------------------------------------------ toolkit interface
NAME = 'sh2pc'
DESCRIPTION = 'Konami 2001 PC map container (.map in data/bg/<area>/), read-only'


def _bg(game_dir):
    for cand in ('data/bg', 'bg'):
        p = os.path.join(game_dir, cand)
        if os.path.isdir(p):
            return p
    raise FileNotFoundError('no data/bg folder under ' + game_dir)


def _room_path(bg, room):
    hits = glob.glob(os.path.join(bg, '*', room + '.map')) or glob.glob(os.path.join(bg + '2', '*', room + '.map'))   # bg2: the second scenario
    if not hits:
        raise FileNotFoundError(room + '.map not found under ' + bg)
    return hits[0]


def list_rooms(game_dir):
    bg = _bg(game_dir)
    out = []
    for f in sorted(glob.glob(os.path.join(bg, '*', '*.map'))) + sorted(glob.glob(os.path.join(bg + '2', '*', '*.map'))):
        out.append(os.path.splitext(os.path.basename(f))[0])
    return out


def load_room(game_dir, room, keep_decals=False):
    """A room id such as 'ap01' -> Scene. Textures come from the room file and the area's shared file."""
    bg = _bg(game_dir)
    path = _room_path(bg, room)
    area = os.path.basename(os.path.dirname(path))
    meshes, mats, texs = read_map(path)
    # textures missing from the room live in other files of the same area (shared pool)
    part = [m[3] if len(m) > 3 else 0 for m in mats]
    mats = [m[:3] for m in mats]
    needed = {t for _, t, _ in mats if t}
    if needed - set(texs):
        for f in sorted(glob.glob(os.path.join(os.path.dirname(path), '*.map'))):
            if f == path:
                continue
            try:
                _, _, t2 = read_map(f)
            except Exception:
                continue
            for k, v in t2.items():
                if k in needed and k not in texs:
                    texs[k] = v
            if not (needed - set(texs)):
                break
    sc = Scene(name=room, source=os.path.relpath(path, game_dir))
    for m in meshes:
        if m.group == 'decal' and not keep_decals:
            sc.dropped_tris += len(m.tris)
            continue
        sc.meshes.append(m)
    for (mode, tex, color), pt in zip(mats, part):
        b, g, r, a = color & 255, (color >> 8) & 255, (color >> 16) & 255, color >> 24
        sc.materials.append({'texture': tex if tex in texs else None, 'rgba': (r, g, b, a), 'mode': mode, **({'part': pt} if pt else {})})
    # Pre-lit colour (what a vertex shows without the torch). Behaviour as documented in the
    # sh23ds notes (tools/sh2conv/LIGHTING.md, read only): mode 0 full bright; mode 3 vertex colour;
    # modes 1/2/6 lit by room lights times the material colour (we have no room lights: use the
    # material colour as a neutral level); mode 4 = 2 x vertex colour ADDED to dim room light.
    for m in sc.meshes:
        md = sc.materials[m.material] if m.material < len(sc.materials) else {'mode': 0, 'rgba': (255,) * 4}
        mode = md['mode']
        vc = m.colors[:, :3].astype(np.int32)
        if mode == 0:
            out = np.full_like(vc, 255)
        elif mode == 3:
            out = vc
        elif mode == 4:
            out = 2 * vc + 10
        else:
            out = np.tile(np.array(md['rgba'][:3], np.int32), (len(vc), 1))
        m.colors = np.hstack([out.clip(0, 255), m.colors[:, 3:4].astype(np.int32)]).astype(np.uint8)
    sc.prelit = True
    for tid, (w, h, kind, data) in texs.items():
        if tid in needed:
            sc.textures[tid] = (w, h, kind, data)   # decoded lazily by the converter
    sc.decode = lambda raw: decode_dxt(raw[3], raw[0], raw[1], raw[2])
    if sc.meshes:
        allp = np.concatenate([m.positions for m in sc.meshes])
        sc.roads = load_roads(game_dir, room, (allp.min(0), allp.max(0)))
    return sc


def census_room(game_dir, room):
    """Fast source stats (no shared-texture lookup)."""
    meshes, mats, texs = read_map(_room_path(_bg(game_dir), room))
    sc = Scene(name=room)
    sc.meshes = meshes
    sc.textures = texs
    return sc


# street maps the game shows side by side (the grid of the open 3DS port, main.c k_grid); overlays and empty maps are left out
_GRID = {'ca': [(3, 4), (8, 28)], 'cb': [(2, 5), (7, 7), (10, 14), (18, 22), (25, 31), (33, 39), (41, 42), (44, 47), (49, 55), (57, 69)],
         'cc': [(1, 57), (60, 60), (62, 77), (99, 99)], 'cd': [(1, 2), (4, 6), (11, 11)]}


def in_grid(room):
    g = _GRID.get(room[:2])
    return bool(g) and any(a <= int(room[2:]) <= b for a, b in g)


def _boxes():
    import json
    here = os.path.dirname(os.path.abspath(__file__))
    return json.load(open(next(p for p in (os.path.join(os.environ.get('KIRA_WORK', here), 'origins.json'), os.path.join(here, '..', '..', '..', 'out', 'local', 'origins.json'),
                                         os.path.join(here, '..', '..', '..', 'origins.json')) if os.path.exists(p))))


def room_box(room):
    """x0, x1, z0, z1 of a street map from origins.json (may be corrected by hand there)."""
    c = _boxes().get(room) if in_grid(room) else None
    return c[3:7] if isinstance(c, list) else None


def neighbours(game_dir, room):
    """Rooms of the same street grid whose boxes touch this room's box (boxes cached in room_boxes.json next to the converter)."""
    if not in_grid(room):
        return []
    bx = _boxes()
    b = bx.get(room)
    out = []
    for r, c in bx.items():
        if r == room or r[:2] != room[:2] or not isinstance(c, list) or not in_grid(r):
            continue
        if c[3] < b[4] + 1 and c[4] > b[3] - 1 and c[5] < b[6] + 1 and c[6] > b[5] - 1:
            ox, oz = min(b[4], c[4]) - max(b[3], c[3]), min(b[6], c[6]) - max(b[5], c[5])
            if ox > 0 and oz > 0 and ox * oz > 0.55 * min((b[4] - b[3]) * (b[6] - b[5]), (c[4] - c[3]) * (c[6] - c[5])):
                continue                                   # another version of the same place
            out.append(r)
    return out
