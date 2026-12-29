#!/usr/bin/env python3
"""HIKARI DEMAKE KIT converter: your own game files -> DS room files (.hdr).

  hdkconv.py list    --reader sh2pc --game "<install dir>"
  hdkconv.py census  --reader sh2pc --game "<install dir>" [--out report.json]   (source stats only)
  hdkconv.py convert --reader sh2pc --game "<install dir>" --rooms ap01,ap06 --out out/local/rooms
         [--max-tris 3000] [--vram 384] [--max-tex 128] [--chunk 4] [--decals]
         [--fog r,g,b (0-31)] [--fog-start 3] [--fog-end 14] [--ambient 160]

Output stays where you put it (keep it in out/local/, which git ignores). Never share it.
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hdk import convert  # noqa: E402
from hdk.readers import READERS  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['list', 'census', 'convert', 'readers'])
    ap.add_argument('--reader', default='obj')
    ap.add_argument('--game', default='.')
    ap.add_argument('--rooms', default='')
    ap.add_argument('--out', default='out/local/rooms')
    ap.add_argument('--max-tris', type=int, default=3000)
    ap.add_argument('--vram', type=int, default=384, help='texture budget in KB')
    ap.add_argument('--max-tex', type=int, default=256)
    ap.add_argument('--chunk', type=float, default=2.5)
    ap.add_argument('--decals', action='store_true')
    ap.add_argument('--tag', default='', help='suffix for output names (e.g. _full)')
    ap.add_argument('--config', default='', help='JSON with per-room/per-area settings (see DESIGN.md)')
    ap.add_argument('--no-reduce', action='store_true')
    ap.add_argument('--no-cam-cull', action='store_true', help='keep triangles no room camera can see')
    ap.add_argument('--hwlight', action='store_true', help='lists for the DS hardware torch (emission + normals)')
    ap.add_argument('--no-vtx-compact', action='store_true', help='hardware-light lists: only 2-word VTX_16 vertices')
    ap.add_argument('--quad-deg', type=float, default=10.0, help='max bend between two triangles joined into a DS quad')
    ap.add_argument('--tex4x4', action='store_true', help='allow DS 4x4 compressed textures (engine maps bank E to palettes)')
    ap.add_argument('--no-quads', action='store_true', help='triangles only (no pairing into DS quads)')
    ap.add_argument('--preview', default='', help='offline renders: x,y,z,angle_deg[;...] walker positions (m, room-local)')
    ap.add_argument('--fog', default='14,14,15')
    ap.add_argument('--fog-start', type=float, default=3.0)
    ap.add_argument('--fog-end', type=float, default=14.0)
    ap.add_argument('--ambient', type=int, default=128)
    a = ap.parse_args()
    if a.cmd == 'readers':
        for k, m in READERS.items():
            print('%-8s %s' % (k, m.DESCRIPTION))
        return
    R = READERS[a.reader]
    rooms = R.list_rooms(a.game)
    if a.cmd == 'list':
        print('\n'.join(rooms))
        return
    if a.cmd == 'census':
        rep = []
        for r in rooms:
            try:
                sc = (R.census_room(a.game, r) if hasattr(R, 'census_room') else R.load_room(a.game, r, keep_decals=True))
            except Exception as e:  # noqa: BLE001
                print(r, 'error', e)
                continue
            rep.append({'room': r, 'tris': sc.tri_count(), 'verts': sc.vert_count(), 'textures': len(sc.textures),
                        'tex_px': int(sum(t[0] * t[1] for t in sc.textures.values() if isinstance(t, tuple)))})
            r = sc.name
        print('%-8s %6d tris %6d verts %3d textures' % (r, rep[-1]['tris'], rep[-1]['verts'], rep[-1]['textures']))
        if a.out.endswith('.json'):
            json.dump(rep, open(a.out, 'w'), indent=1)
        return
    os.makedirs(a.out, exist_ok=True)
    want = [r for r in a.rooms.split(',') if r] or rooms
    opts = {'max_tris': a.max_tris, 'vram': a.vram * 1024, 'max_tex': a.max_tex, 'chunk': a.chunk,
            'reduce': not a.no_reduce, 'fog': tuple(int(v) for v in a.fog.split(',')),
            'fog_start': a.fog_start, 'fog_end': a.fog_end, 'ambient': a.ambient,
             'cam_cull': not a.no_cam_cull, 'quads': not a.no_quads, 'hwlight': a.hwlight, 'tex4x4': a.tex4x4, 'quad_deg': a.quad_deg, 'vtx10': not a.no_vtx_compact,
             'preview': 'roads' if a.preview == 'roads' else [tuple(float(v) for v in q.split(',')[:3]) + (math.radians(float(q.split(',')[3])),)
                         for q in a.preview.split(';') if q], 'preview_dir': a.out, 'preview_dump': os.environ.get('HDK_DUMP') == '1'}
    cfg = json.load(open(a.config)) if a.config else {}
    reps = []
    for r in want:
        o = dict(opts)
        # settings: "*" (all), then the area prefix (letters of the room id), then the room itself
        area = ''.join(ch for ch in r if ch.isalpha())
        for key in ('*', area, r):
            for k, v in cfg.get(key, {}).items():
                o[k.replace('-', '_')] = tuple(v) if k == 'fog' else v
        if 'vram_kb' in o:
            o['vram'] = o.pop('vram_kb') * 1024
        parts = r.split('+')            # "ca11+ca10+ca14": neighbouring tiles drawn as one DS room (as the 3DS port streams them)
        sc = R.load_room(a.game, parts[0], keep_decals=o.get('decals', a.decals))
        if len(parts) > 1:
            import numpy as _np
            _f = sc.flatten(); P0 = _f[0][_f[4] != 2].reshape(-1, 3); o.setdefault('origin', tuple(((P0.min(0) + P0.max(0)) / 2).tolist()))
            for q in parts[1:]:
                s2 = R.load_room(a.game, q, keep_decals=o.get('decals', a.decals))
                base = len(sc.materials)
                for m in s2.meshes:
                    m.material += base; sc.meshes.append(m)
                sc.materials += s2.materials
                for k, v in s2.textures.items(): sc.textures.setdefault(k, v)
                sc.roads += s2.roads
        if o.get('margin') and hasattr(R, 'neighbours'):      # street maps: a strip of the neighbour maps around this one
            import numpy as _np
            _f = sc.flatten(); P0 = _f[0][_f[4] != 2].reshape(-1, 3); lo, hi = P0.min(0), P0.max(0); mg = float(o['margin']); o['core'] = (lo, hi)
            o.setdefault('origin', tuple(((lo + hi) / 2).tolist()))
            bs = [b for b in (R.room_box(q) for q in parts) if b] if hasattr(R, 'room_box') else []      # joined tiles: the area of all of them is walked in this room
            bx = [min(b[0] for b in bs), max(b[1] for b in bs), min(b[2] for b in bs), max(b[3] for b in bs)] if bs else None      # corrected box (a map with rough filler ground far around it)
            if bx: lo, hi = _np.array([bx[0], lo[1], bx[2]]), _np.array([bx[1], hi[1], bx[3]]); o['core'] = (lo, hi)
            for q in R.neighbours(a.game, parts[0]):
                if q in parts or q in o.get('extra', {}): continue
                s2 = R.load_room(a.game, q, keep_decals=o.get('decals', a.decals)); base = len(sc.materials); hit = 0
                for m in s2.meshes:
                    c = m.positions[m.tris]; mn, mx = c.min(1), c.max(1)
                    k = (mx[:, 0] > lo[0] - mg) & (mn[:, 0] < hi[0] + mg) & (mx[:, 2] > lo[2] - mg) & (mn[:, 2] < hi[2] + mg)
                    if k.any():
                        m.tris = m.tris[k]; m.material += base; sc.meshes.append(m); hit += int(k.sum())
                sc.materials += s2.materials
                for k, v in s2.textures.items(): sc.textures.setdefault(k, v)
                if hit: print('  %s: + %d triangles of %s' % (parts[0], hit, q))
        for q, (box, only) in o.pop('extra', {}).items():     # pieces of a neighbour map that close this room (a gate on the border): {"ca12": [[x0, x1, z0, z1], [materials] or null]}
            s2 = R.load_room(a.game, q, keep_decals=o.get('decals', a.decals)); base = len(sc.materials); hit = 0
            for m in s2.meshes:
                if only and m.material not in only: continue
                c = m.positions[m.tris]; mn, mx = c.min(1), c.max(1)
                k = (mx[:, 0] > box[0]) & (mn[:, 0] < box[1]) & (mx[:, 2] > box[2]) & (mn[:, 2] < box[3])
                if k.any():
                    m.tris = m.tris[k]; m.material += base; sc.meshes.append(m); hit += int(k.sum())
            sc.materials += s2.materials
            for k, v in s2.textures.items(): sc.textures.setdefault(k, v)
            print('  %s: + %d triangles of %s (extra)' % (parts[0], hit, q))
        o['game'] = a.game; o['room'] = parts[0]
        r = o.pop('name', None) or (parts[0] + ('x' if len(parts) > 1 else ''))
        sc.name = r + a.tag
        rep = convert.convert(sc, os.path.join(a.out, sc.name + '.hdr'), o)
        reps.append(rep)
        r = sc.name
        print('%-8s %6d -> %5d tris (x%.1f)  tex %d KB rgba8 -> %d KB DS  file %d KB  RAM %d KB' % (
            r, rep['orig_tris'], rep['ds_tris'], rep['reduction'], rep['orig_tex_bytes_rgba8'] // 1024,
            (rep['ds_tex_bytes'] + rep['ds_pal_bytes']) // 1024, rep['file_bytes'] // 1024,
            rep['ram_after_upload'] // 1024))
    with open(os.path.join(a.out, 'rooms.txt'), 'w') as f:
        f.write('\n'.join(x['room'] for x in reps) + '\n')


if __name__ == '__main__':
    main()
