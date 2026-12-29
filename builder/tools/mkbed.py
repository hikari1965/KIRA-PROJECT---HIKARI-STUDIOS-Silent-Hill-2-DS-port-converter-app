#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: one figure the stage itself places with a motion of its own: Maria lying in hospital room S3 (stage 20).
Which model, file and frames: behaviour facts of the open 3DS port (tools/sh2conv/motion.py). GPL-3.0-or-later.
usage: mkbed.py <install data dir> <dir of reduced models> <out dir>"""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
import hdkpose, numpy as np
data, mdir, out = sys.argv[1:4]; m = open(os.path.join(mdir, 'mar_hhh_mar.hka'), 'rb').read(); dec = hdkpose.Decoder(*hdkpose.model_of(m))
fr = hdkpose.read_all(open(os.path.join(data, 'demo/mar_hagureru/hhh_mar.anm'), 'rb').read(), dec, 0, 72); nb, np_ = m[4], m[5]; ho = 8 + nb * 8
first = struct.unpack_from('<I', m, ho + 4)[0]; coff = struct.unpack_from('<I', m, ho + np_ * 8 + 16)[0]; shift = 20 - (first - (ho + np_ * 8)); head = bytearray(m[:ho]); head[6] = 1; parts = b''
for i in range(np_): b, z, w, o = struct.unpack_from('<BBHI', m, ho + i * 8); parts += struct.pack('<BBHI', b, z, w, o + shift)
body = m[first:coff]; blob = np.array(fr[::4]).astype('<i2').tobytes(); tab = struct.pack('<12sBBHI', b'lie', 8, 1, len(fr[::4]), ho + np_ * 8 + 20 + len(body))
open(os.path.join(out, 'mar_bed.hka'), 'wb').write(bytes(head) + parts + tab + body + blob); print('mar_bed', len(fr), 'frames', len(blob) // 1024, 'KB; root of frame 0', fr[0][0].tolist())
