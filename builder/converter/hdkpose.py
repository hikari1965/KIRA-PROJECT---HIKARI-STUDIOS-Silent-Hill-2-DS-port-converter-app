"""HIKARI DEMAKE KIT: decode Silent Hill 2 PC .anm motion data (user's own files) with the game's state rules. GPL-3.0-or-later.
Rules as read in the open 3DS port (demo.c decode_frame): a bone without data KEEPS its last rotation / translation; layouts 3 and 4
take the second translation slot of an earlier frame. Output: per frame s16 [nb][6] = DS rotation (32768 = 360 deg, X then Y then Z,
engine axes) + offset from the rest position (4.12 m)."""
import struct
import numpy as np

def _half(o, d):
    h = np.frombuffer(d, '<u2', 3, o).astype(np.uint32)
    v = ((h & 0x8000) << 16) | ((h & 0x3ff) << 13) | (((h & 0x7c00) + 0x1c000) << 13)
    f = v.astype('<u4').view('<f4').astype(float); f[(h & 0x7fff) == 0] = 0; return f

def _half4(o, d):
    return np.array([_half(o + 4 * i, d + b'\0' * 8 if o + 4 * i + 6 > len(d) else d)[0] for i in range(3)])

class Decoder:
    def __init__(self, parents, rest, bind):
        """parents: 255 = root; rest: (nb,3) s16 engine units; bind: (nb,3) s16 DS angles of the bind pose"""
        self.par, self.rest, self.bind = parents, np.array(rest, float), np.array(bind, float); self.nb = len(parents); self.free = False; self.reset()
    def reset(self):
        n = self.nb; self.rot = np.zeros((n, 3)); self.hr = np.zeros(n, bool); self.t = np.zeros((n, 3)); self.ht = np.zeros(n, bool); self.t2 = np.zeros((n, 3))
    def frame(self, d, p):
        for b in range(self.nb):
            if not b & 7: hdr = struct.unpack_from('<I', d, p)[0]; p += 4
            t = (hdr >> (4 * (b & 7))) & 7
            if t in (0, 7): continue
            root = self.par[b] == 255
            def tr(o): return (np.frombuffer(d, '<f4', 3, o).astype(float), 12) if root else (_half(o, d), 6)
            def tr2(o): return (_half4(o, d), 12) if root else (_half(o, d), 6)
            if t == 2: self.t[b], k = tr(p); p += k; self.ht[b] = True
            elif t == 3: self.t[b] = self.t2[b]; self.ht[b] = True
            elif t == 4: self.t[b] = self.t2[b]; self.ht[b] = True; self.t2[b], k = tr2(p); p += k
            elif t == 5: self.t[b], k = tr(p); p += k; self.t2[b] = self.t[b]; self.ht[b] = True
            elif t == 6: self.t[b], k = tr(p); p += k; self.t2[b], k = tr2(p); p += k; self.ht[b] = True
            self.rot[b] = np.frombuffer(d, '<i2', 3, p); self.hr[b] = True; p += 6 if t in (1, 2) else 16
        return p
    def pose(self):
        k = 32768 / (2 * np.pi) / 4096
        r = np.where(self.hr[:, None], self.rot * k * np.array([1, -1, -1]), self.bind)
        off = np.where(self.ht[:, None], self.t * np.array([1, -1, -1]) / 500 * 4096 - self.rest, 0)
        off = np.nan_to_num(off, nan=0.0, posinf=0.0, neginf=0.0)
        roots = [b for b in range(self.nb) if self.par[b] == 255]; self.root = np.zeros(3)
        if self.free and roots:         # a figure whose motion carries it through the world: the way of its root is given back apart
            self.root = off[roots[0]].copy(); off[roots] -= self.root
        self.far = max(getattr(self, 'far', 0), float(np.abs(off).max()))
        out = np.zeros((self.nb, 6), np.int32); out[:, :3] = np.round(r).astype(int) & 32767; out[:, 3:] = np.clip(np.round(off), -32768, 32767)
        return out

def model_of(hka):
    """(parents, rest, bind) of a converted model .hka whose first clip is the bind pose"""
    nb, np_ = hka[4], hka[5]
    par = [struct.unpack_from('<b', hka, 8 + i * 8)[0] & 255 for i in range(nb)]
    rest = [struct.unpack_from('<3h', hka, 10 + i * 8) for i in range(nb)]
    off = struct.unpack_from('<I', hka, 8 + nb * 8 + np_ * 8 + 16)[0]
    return par, rest, [struct.unpack_from('<3h', hka, off + 12 * i) for i in range(nb)]

def read_all(d, dec, start=0, n=None, ofs=None):       # ofs: where each frame starts (a few frames of the game carry extra bytes)
    dec.reset(); p = start; out = []; dec.roots = []
    while p + 4 <= len(d) and (n is None or len(out) < n):
        if ofs: p = ofs[len(out)]
        try: p = dec.frame(d, p)
        except (struct.error, ValueError): break
        t = dec.t[dec.ht]
        if t.size and not (np.isfinite(t).all() and np.abs(t).max() < 5e5): break     # damaged end of a motion (over 1 km): keep what came before
        out.append(dec.pose()); dec.roots.append(dec.root)
    return out

def fits(d, dec, start, n):
    """n whole frames from start use up the data (4 bytes of slack), without impossible offsets"""
    dec.reset(); p = start
    try:
        for _ in range(n): p = dec.frame(d, p)
    except (struct.error, ValueError): return False
    t = dec.t[dec.ht]
    return 0 <= len(d) - p < 4 and (not t.size or bool(np.isfinite(t).all() and np.abs(t).max() < 5e5))
