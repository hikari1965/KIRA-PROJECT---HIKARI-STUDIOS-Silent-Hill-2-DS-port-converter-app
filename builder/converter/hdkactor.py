#!/usr/bin/env python3
"""HDK actor converter: neutral character JSON -> DS actor file (.hka) for the engine's actor player.
GPL-3.0-or-later. A tool you run on your own data; the kit ships no character data.

Input JSON (metres, bone-local):
  {"name": "x", "bones": [{"parent": -1, "pos": [x,y,z]}, ...],           # rest offset from the parent bone
   "parts": [{"bone": 0, "tris": [[[x,y,z],[x,y,z],[x,y,z],[r,g,b]], ...]}],   # vertices in BONE-local space, colour 0-255
   "clips": {"walk": {"fps": 30, "loop": true,
                      "frames": [ [[rx,ry,rz, tx,ty,tz] per bone], ... ]}}}     # rotation degrees (X then Y then Z), t = offset added to pos
Usage: hdkactor.py IN.json OUT.hka [--max-tris N]
Output layout (little endian): 'HKA1' u8 nbones u8 nparts u8 nclips u8 pad
  bones[nbones]: s8 parent, u8 pad, s16 pos[3] (4.12 m)
  parts[nparts]: u8 bone, u8 kind (0 plain, 1 textured, 2 plain twin of a textured one), u16 nwords, u32 offset (from file start) -> display list (word 0 = count)
  clips[nclips]: char name[12], u8 fps, u8 loop, u16 nframes, u32 offset -> frames: per frame per bone s16 rot[3] (DS angle, 32768=360 deg), s16 t[3] (4.12 m)
"""
import json, struct, sys

def v16(m): return max(-32768, min(32767, int(round(m * 4096))))
def ang(d): return int(round(d * 32768 / 360)) & 0x7FFF

def pack_list(cmds):
    """cmds: [(opcode, [params])] -> words with the count first (libnds glCallList format)."""
    words = []
    for i in range(0, len(cmds), 4):
        grp = cmds[i:i+4]
        w = 0
        for k, (op, _) in enumerate(grp): w |= op << (8 * k)
        words.append(w)
        for _, ps in grp: words.extend(ps)
    return [len(words)] + words

def part_list(tris, uvs=None):
    cmds = [(0x40, [0])]                              # BEGIN_VTXS, triangles
    for ti, t in enumerate(tris):
        cols = t[3] if isinstance(t[3][0], (list, tuple)) else [t[3]] * 3        # flat colour or one colour per corner
        for vi, (v, (r, g, b)) in enumerate(zip(t[:3], cols)):
            if uvs: cmds.append((0x22, [(int(round(uvs[ti][vi][0] * 16)) & 0xFFFF) | ((int(round(uvs[ti][vi][1] * 16)) & 0xFFFF) << 16)]))     # TEXCOORD, texels
            cmds.append((0x20, [(int(r) >> 3) | ((int(g) >> 3) << 5) | ((int(b) >> 3) << 10)]))     # COLOR
            x, y, z = (v16(c) & 0xFFFF for c in v)
            cmds.append((0x23, [x | (y << 16), z]))   # VTX_16
    cmds.append((0x41, []))                           # END_VTXS
    return pack_list(cmds)

SLOTS = 20                                             # bone matrices one skin list may use (matrix stack levels 30, 29, ... 11)
def skin_parts(d):
    """d['skin'] = [([(bone, xyz)] * 3, colours)]: one joined skin. Every corner follows its own bone (MTX_RESTORE between the vertices of
    a strip), so joints stay closed. Skins that need more than SLOTS bones are cut into several lists. -> [(words, slot map)]"""
    from hkastrip import relist
    nb = len(d['bones']); order = []; kids = [[c for c in range(nb) if d['bones'][c]['parent'] == b] for b in range(nb)]
    def walk(b): order.append(b); [walk(c) for c in kids[b]]
    for b in range(nb):
        if d['bones'][b]['parent'] < 0: walk(b)
    dfs = {b: i for i, b in enumerate(order)}; groups = []; cur = []; used = set()
    for vs, cs in sorted(d['skin'], key=lambda t: (max(dfs[b] for b, _ in t[0]), min(dfs[b] for b, _ in t[0]))):
        bs = {b for b, _ in vs}
        if len(used | bs) > SLOTS: groups.append((cur, used)); cur = []; used = set()
        cur.append((vs, cs)); used |= bs
    if cur: groups.append((cur, used))
    out = []
    for tris, used in groups:
        slot = {b: 30 - i for i, b in enumerate(sorted(used, key=dfs.get))}; T = []
        for vs, cs in tris:
            t = []
            for (b, v), (r, g, bl) in zip(vs, cs):
                x, y, z = (v16(c) & 0xFFFF for c in v); t.append((None, (int(r) >> 3) | (int(g) >> 3) << 5 | (int(bl) >> 3) << 10, x | y << 16, z, slot[b]))
            T.append(tuple(t))
        m = bytes(slot.get(b, 255) for b in range(nb)); out.append((relist(T)[0], m + bytes(-nb % 4)))
    return out

def convert(d, max_tris=None):
    skins = skin_parts(d) if d.get('skin') else []
    nb, npart, ncl = len(d['bones']), len(skins) + len(d['parts']), len(d['clips'])
    assert nb < 128 and npart < 128 and ncl < 32, 'too many bones/parts/clips'
    if max_tris:
        total = sum(len(p['tris']) for p in d['parts'])
        if total > max_tris: raise SystemExit(f'{total} triangles > --max-tris {max_tris}: reduce the mesh first')
    head = struct.pack('<4sBBBB', b'HKA1', nb, npart, ncl, 1 if 0 < len(d.get('skin') or []) < 300 else 0)
    bones = b''.join(struct.pack('<bBhhh', b['parent'], 0, *(v16(c) for c in b['pos'])) for b in d['bones'])
    off = len(head) + len(bones) + npart * 8 + ncl * 20
    parts_t = b''; blobs = []
    for g, (lst, m) in enumerate(skins):                # kind 3: joined skin list, its bone -> matrix slot map follows
        blob = struct.pack('<%dI' % len(lst), *lst) + m; parts_t += struct.pack('<BBHI', g, 3, len(lst), off); blobs.append(blob); off += len(blob)
    for p in d['parts']:
        # kind 1: textured (its 128x64 16-colour picture + palette follow the list), 2: the same part without texture (when VRAM is full)
        lst = part_list(p['tris'], p.get('uvs')); blob = struct.pack('<%dI' % len(lst), *lst) + p.get('tex', b'')
        parts_t += struct.pack('<BBHI', p['bone'], p.get('kind', 0), len(lst), off); blobs.append(blob); off += len(blob)
    clips_t = b''
    for name, c in d['clips'].items():
        fr = c['frames']; assert all(len(f) == nb for f in fr)
        blob = b''.join(struct.pack('<6h', ang(r[0]), ang(r[1]), ang(r[2]), v16(r[3]), v16(r[4]), v16(r[5])) for f in fr for r in f)
        clips_t += struct.pack('<12sBBHI', name.encode()[:11], c.get('fps', 30), 1 if c.get('loop', True) else 0, len(fr), off)
        blobs.append(blob); off += len(blob)
    return head + bones + parts_t + clips_t + b''.join(blobs)

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    mt = int(sys.argv[sys.argv.index('--max-tris') + 1]) if '--max-tris' in sys.argv else None
    if mt is not None: a = [x for x in a if x != str(mt)]
    data = convert(json.load(open(a[0])), mt); open(a[1], 'wb').write(data)
    print(f'{a[1]}: {len(data)} bytes')
