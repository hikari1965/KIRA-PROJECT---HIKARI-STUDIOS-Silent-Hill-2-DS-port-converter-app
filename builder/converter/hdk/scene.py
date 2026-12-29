"""Generic scene handed from a reader to the converter. Units: metres, Y up."""
from dataclasses import dataclass, field

import numpy as np


@dataclass
class Mesh:
    group: str              # 'opaque', 'transparent', 'decal'
    material: int           # index into Scene.materials
    positions: np.ndarray   # (n, 3) float, metres
    uvs: np.ndarray         # (n, 2) float, texture space (1.0 = one repeat)
    colors: np.ndarray      # (n, 4) uint8 RGBA vertex colour (white if none)
    tris: np.ndarray        # (m, 3) int


@dataclass
class Scene:
    name: str
    source: str = ''
    meshes: list = field(default_factory=list)
    materials: list = field(default_factory=list)   # {'texture': key or None, 'rgba': (r,g,b,a), 'mode': int}
    textures: dict = field(default_factory=dict)    # key -> raw object (decoded by self.decode) or RGBA array
    decode: object = None
    dropped_tris: int = 0
    prelit: bool = False     # True: Mesh.colors already hold the unlit vertex light
    roads: list = field(default_factory=list)       # camera roads (generic, see camera.py), metres, Y up

    def texture_rgba(self, key):
        t = self.textures[key]
        if isinstance(t, np.ndarray):
            return t
        return self.decode(t)

    def tri_count(self):
        return sum(len(m.tris) for m in self.meshes)

    def vert_count(self):
        return sum(len(m.positions) for m in self.meshes)

    def flatten(self):
        """All meshes as one triangle soup: corner arrays (T,3,...) and per-triangle material/group."""
        P, UV, C, M, G = [], [], [], [], []
        for m in self.meshes:
            P.append(m.positions[m.tris])
            UV.append(m.uvs[m.tris])
            C.append(m.colors[m.tris])
            M.append(np.full(len(m.tris), m.material))
            G.append(np.full(len(m.tris), {'opaque': 0, 'transparent': 1, 'decal': 2}[m.group]))
        if not P:
            z = np.zeros((0, 3, 3))
            return z, np.zeros((0, 3, 2)), np.zeros((0, 3, 4), np.uint8), np.zeros(0, int), np.zeros(0, int)
        return (np.concatenate(P), np.concatenate(UV), np.concatenate(C).astype(np.uint8),
                np.concatenate(M), np.concatenate(G))
