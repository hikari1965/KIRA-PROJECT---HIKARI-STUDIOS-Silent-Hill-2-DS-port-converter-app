#!/usr/bin/env python3
"""Sound of the films as 4-bit ADPCM at the engine's own 16 kHz (it was 8-bit at 11 kHz: hiss, dull, and larger). The four endings share end.bik, tracks 0..3.
usage: mkfilmsound.py MOVIE_DIR OUT_DIR NAME...   (names as in nitro:/movie)"""
import os, struct, subprocess, sys, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import mksound
FF = os.environ.get('FFMPEG', 'ffmpeg'); src, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True)
for n in sys.argv[3:]:
    for t, o in (list(enumerate(('end_mria', 'end_rbrt', 'end_scde', 'ending'))) if n == 'end' else [(0, n)]):
        d = subprocess.run([FF, '-v', 'error', '-i', '%s/%s.bik' % (src, n), '-map', '0:a:%d' % t, '-ac', '1', '-ar', '16000', '-f', 's16le', '-'], check=True, capture_output=True).stdout
        p = np.frombuffer(d, '<i2'); mksound.hda('%s/%s.hda' % (out, o), p, 16000); print(o, round(len(p) / 16000, 1), 's, peak', int(np.abs(p.astype(int)).max()))
