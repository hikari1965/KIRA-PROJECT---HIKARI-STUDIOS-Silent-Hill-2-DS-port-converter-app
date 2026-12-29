#!/usr/bin/env python3
"""textcheck.py PATH PACK/events : does a sentence of the game's texts (decoded by sh2conv) stand in the files of PATH? Runs of 5 words. GPL-3.0-or-later"""
import glob, os, re, sys
W = 5; words = lambda b: re.findall(r"[a-z']+", b.decode('latin-1').lower()); T = {}
for f in glob.glob(sys.argv[2] + '/*.msg'):
    for s in re.split(rb'[\x00-\x1f\x80-\xff]{2,}', open(f, 'rb').read()):
        w = words(s)
        for i in range(len(w) - W + 1):
            if sum(map(len, w[i:i + W])) >= 17: T.setdefault(tuple(w[i:i + W]), os.path.basename(f))
print(len(T), 'runs of words in the game'); bad = 0
for p, _, fs in os.walk(sys.argv[1]):
    if any(x in p + '/' for x in ('/python/', '/.git/', '/licences/', '/build/', '/dist/')): continue
    for f in fs:
        w = words(open(p + '/' + f, 'rb').read()); hit = [i for i in range(len(w) - W + 1) if tuple(w[i:i + W]) in T]
        for i in hit: bad += 1; print('  %s: "%s" (%s)' % (os.path.relpath(p + '/' + f, sys.argv[1]), ' '.join(w[i:i + W]), T[tuple(w[i:i + W])]))
print(bad, 'found'); sys.exit(bool(bad))
