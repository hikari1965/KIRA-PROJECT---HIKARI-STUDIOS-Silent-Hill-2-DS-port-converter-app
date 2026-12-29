"""Wavefront OBJ + MTL reader (any tool can export these; also used for the original demo room).

'game dir' = a folder of .obj files; each .obj is one room. Textures: map_Kd PNG/JPG/TGA files.
"""
import glob
import os

import numpy as np
from PIL import Image

from ..scene import Scene, Mesh

NAME = 'obj'
DESCRIPTION = 'Wavefront .obj/.mtl folder (one .obj per room)'


def list_rooms(game_dir):
    return [os.path.splitext(os.path.basename(f))[0] for f in sorted(glob.glob(os.path.join(game_dir, '*.obj')))]


def _mtl(path):
    mats, cur = {}, None
    if not os.path.exists(path):
        return mats
    for line in open(path, encoding='utf-8', errors='replace'):
        p = line.split()
        if not p:
            continue
        if p[0] == 'newmtl':
            cur = mats.setdefault(p[1], {'kd': (1, 1, 1), 'map': None, 'd': 1.0})
        elif cur is not None and p[0] == 'Kd':
            cur['kd'] = tuple(float(v) for v in p[1:4])
        elif cur is not None and p[0] == 'map_Kd':
            cur['map'] = os.path.join(os.path.dirname(path), ' '.join(p[1:]))
        elif cur is not None and p[0] == 'd':
            cur['d'] = float(p[1])
    return mats


def load_room(game_dir, room, keep_decals=False):
    path = os.path.join(game_dir, room + '.obj')
    v, vt, vc = [], [], []
    faces = {}
    mtl = {}
    cur = 'default'
    for line in open(path, encoding='utf-8', errors='replace'):
        p = line.split()
        if not p:
            continue
        if p[0] == 'v':
            v.append([float(x) for x in p[1:4]])
            vc.append([float(x) for x in p[4:7]] if len(p) >= 7 else [1.0, 1.0, 1.0])
        elif p[0] == 'vt':
            vt.append([float(p[1]), 1.0 - float(p[2])])
        elif p[0] == 'mtllib':
            mtl.update(_mtl(os.path.join(game_dir, ' '.join(p[1:]))))
        elif p[0] == 'usemtl':
            cur = p[1]
        elif p[0] == 'f':
            idx = []
            for c in p[1:]:
                a = c.split('/')
                vi = int(a[0]) - 1 if int(a[0]) > 0 else len(v) + int(a[0])
                ti = (int(a[1]) - 1 if int(a[1]) > 0 else len(vt) + int(a[1])) if len(a) > 1 and a[1] else -1
                idx.append((vi, ti))
            for k in range(1, len(idx) - 1):
                faces.setdefault(cur, []).append((idx[0], idx[k], idx[k + 1]))
    V, VT, VC = np.array(v, float), np.array(vt if vt else [[0, 0]], float), np.array(vc, float)
    sc = Scene(name=room, source=os.path.basename(path))
    for name, fl in faces.items():
        md = mtl.get(name, {'kd': (1, 1, 1), 'map': None, 'd': 1.0})
        key = None
        if md['map'] and os.path.exists(md['map']):
            key = md['map']
            if key not in sc.textures:
                sc.textures[key] = np.asarray(Image.open(key).convert('RGBA'))
        sc.materials.append({'texture': key, 'mode': 0,
                             'rgba': tuple(int(round(c * 255)) for c in md['kd']) + (int(md['d'] * 255),)})
        corners = np.array([[c[0] for c in f] for f in fl])
        tcs = np.array([[max(c[1], 0) for c in f] for f in fl])
        n = len(fl)
        sc.meshes.append(Mesh(group='opaque' if md['d'] >= 1 else 'transparent', material=len(sc.materials) - 1,
                              positions=V[corners].reshape(-1, 3), uvs=VT[tcs].reshape(-1, 2),
                              colors=np.hstack([(VC[corners].reshape(-1, 3) * 255).clip(0, 255),
                                                np.full((3 * n, 1), 255)]).astype(np.uint8),
                              tris=np.arange(3 * n).reshape(-1, 3)))
    # OBJ: vertex colour x Kd is the pre-lit colour
    for m in sc.meshes:
        kd = np.array(sc.materials[m.material]['rgba'][:3], np.int32)
        m.colors[:, :3] = (m.colors[:, :3].astype(np.int32) * kd // 255).astype(np.uint8)
    sc.prelit = True
    return sc
