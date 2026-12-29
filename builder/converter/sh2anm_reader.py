#!/usr/bin/env python3
"""(GPL-3.0-or-later, from the Silent Hill Museum MIT spec) Read a Silent Hill 2 PC .anm (user's own file) given its model's skeleton parents.
Layout from the MIT Silent Hill Museum spec (ksy/anm.ksy). Returns frames: list of per-bone (rot_xyz radians-ish, trans_xyz).
usage: sh2anm.py MODEL.mdl ANIM.anm"""
import struct, sys, os

def f16(h):
    return struct.unpack('<e', struct.pack('<H', h))[0]

def read_anm(data, parent):
    bc = len(parent); per = (bc + 7) & ~7
    pos = 0; block = 0; frames = []; cur = []
    n = len(data)
    while pos + 4 <= n:
      try:
        hd = struct.unpack_from('<I', data, pos)[0]; pos += 4
        for i in range(8):
            t = (hd >> (4*i)) & 7
            bone = ((block*8) % per + i) % bc
            root = parent[bone] == 255
            rec = None
            def rot(o): return tuple(v/4096.0 for v in struct.unpack_from('<3h', data, o))
            def tr16(o): return tuple(f16(v) for v in struct.unpack_from('<3H', data, o))
            def tr32(o): return struct.unpack_from('<3f', data, o)
            def tr16p(o): return (f16(struct.unpack_from('<H', data, o)[0]), f16(struct.unpack_from('<H', data, o+4)[0]), f16(struct.unpack_from('<H', data, o+8)[0]))   # padded to 32 bits
            if t == 0: rec = None
            elif t == 7: rec = ('id',); 
            elif t == 1: rec = ('r', rot(pos), None); pos += 6
            elif t == 2:
                if root: rec = ('ir', rot(pos+12), tr32(pos)); pos += 18
                else: rec = ('ir', rot(pos+6), tr16(pos)); pos += 12
            elif t == 3: rec = ('r', rot(pos), None); pos += 16
            elif t == 4:
                if root: rec = ('ir', rot(pos+12), tr32(pos)); pos += 28
                else: rec = ('ir', rot(pos+6), tr16(pos)); pos += 22
            elif t == 5:
                if root: rec = ('ir', rot(pos+12), tr16p(pos)); pos += 28    # padded 16-bit
                else: rec = ('ir', rot(pos+6), tr16(pos)); pos += 22
            elif t == 6:
                if root: rec = ('ir', rot(pos+24), tr32(pos)); pos += 40
                else: rec = ('ir', rot(pos+18), tr16(pos)); pos += 34
            if rec and len(rec) == 3: rec = rec + (t, root)
            cur.append(rec if i + (block*8) % per < per else None)
        block += 1
        if (block*8) % per == 0:
            frames.append(cur[:bc]); cur = []
      except struct.error:
        break
    return frames, pos, n

