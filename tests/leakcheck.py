#!/usr/bin/env python3
"""leakcheck.py PATH "<Silent Hill 2 folder>" : does any piece of the game (32 bytes in a row) sit in the files of PATH? Compares with every byte of the install, at every offset.
Needs numpy; reads the whole install (a few minutes). Python, ffmpeg and plain fillings are left out. GPL-3.0-or-later"""
import os, sys, numpy as np
R, G = sys.argv[1:3]; W = 32; SKIP = ('Resources/python/', 'dist/', 'engine/build/', '.git/', 'bin/ffmpeg', 'bin/ffprobe', '__pycache__'); K = {}; n = 0
for p, _, fs in os.walk(R):
    for f in fs:
        q = os.path.join(p, f); r = os.path.relpath(q, R)
        if any(s in r for s in SKIP): continue
        d = open(q, 'rb').read(); n += 1
        for i in range(0, len(d) - W + 1, W // 2):
            w = d[i:i + W]
            if len(set(w)) >= 10 and len(set(w[:8])) >= 5: K.setdefault(w[:8], []).append((w, r, i))
key = np.unique(np.frombuffer(b''.join(K), '<u8')); LOW = np.zeros(1 << 24, bool); LOW[key & 0xFFFFFF] = True      # quick first look: three bytes
def look(q):
    out = []; a = np.memmap(q, np.uint8, 'r') if os.path.getsize(q) else np.zeros(0, np.uint8)
    for s in range(0, len(a), 1 << 24):
        b = bytes(a[s:s + (1 << 24) + W])
        for o in range(8):
            v = np.frombuffer(b, '<u8', (len(b) - o) // 8, o) if len(b) >= o + 8 else np.zeros(0, '<u8'); c = np.flatnonzero(LOW[v & 0xFFFFFF]); v = v[c]; j = np.minimum(np.searchsorted(key, v), len(key) - 1)
            for k in c[key[j] == v]:
                x = o + 8 * int(k)
                for w, r, i in K[b[x:x + 8]]:
                    if b[x:x + W] == w: out.append((r, i, os.path.relpath(q, G), s + x, w))
    return out
if __name__ == '__main__':
    import multiprocessing as mp
    L = [os.path.join(p, f) for p, _, fs in os.walk(G, followlinks=True) for f in fs]; L.sort(key=os.path.getsize, reverse=True); print(n, 'files,', len(key), 'pieces;', len(L), 'files of the game,', sum(map(os.path.getsize, L)) >> 20, 'MB', flush=True); hit = {}
    with mp.get_context('fork').Pool() as P:
        for o in P.imap_unordered(look, L):
            for r, i, g, x, w in o: hit.setdefault((r, i), (g, x, w))
    print(len(hit), 'pieces of the game found')
    for (r, i), (g, x, w) in sorted(hit.items())[:400]: print('  %s at %d = %s at %d: %r' % (r, i, g, x, w))
    sys.exit(bool(hit))
