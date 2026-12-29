#!/usr/bin/env python3
"""audit.py PATH : no file of a game, no converted file and no DS game may be in PATH (the source folder or the finished app). Exit 1 if something is found.
Allowed are only the kinds of files listed here; anything else, and any file whose beginning looks like game data, is reported. GPL-3.0-or-later"""
import os, sys
R = os.path.abspath(sys.argv[1]); bad = []; n = 0
OK = {'.py', '.c', '.h', '.sh', '.swift', '.md', '.txt', '.json', '.tsv', '.hks', '.yml', '.plist', '.icns', '.elf', '.so', '.dylib', '.png'}
NAMES = {'LICENSE', 'VERSION', 'Makefile', 'hdkz', 'ndstool', 'ffmpeg', 'ffprobe', 'KIRA PROJECTS', 'python3.12', '.gitignore', 'PkgInfo', 'CodeResources'}
PNG = {'docs/app.png', 'docs/app-ready.png'}                       # pictures of the app's own window
MAGIC = {b'HKDR': 'room', b'HDKR': 'room', b'HPIC': 'picture', b'HDKA': 'sound', b'HSB1': 'sounds', b'HDS2': 'scene', b'HKA': 'figure', b'HKP1': 'objects', b'HKP2': 'map', b'KMP2': 'map', b'HSS1': 'sheet', b'HKM': 'film', b'KCL1': 'walls', b'BIKi': 'film', b'BIKf': 'film', b'AFS\0': 'voices', b'RIFF': 'sound', b'HKSC': 'script', b'MZ': 'Windows program'}
SKIP = ('Contents/Resources/python/', 'dist/', 'engine/build/', '.git/')
for p, ds, fs in os.walk(R):
    for f in fs:
        q = os.path.join(p, f); r = os.path.relpath(q, R)
        if any(r.startswith(s) or '/' + s in '/' + r for s in SKIP) or f in ('.DS_Store', 'build.log') or f.endswith('.pyc'): continue
        n += 1; e = os.path.splitext(f)[1].lower(); d = open(q, 'rb').read(64); z = os.path.getsize(q)
        if f not in NAMES and e not in OK: bad.append((r, 'unknown kind of file'))
        elif e == '.png' and r not in PNG: bad.append((r, 'a picture'))
        for m, w in MAGIC.items():
            if d.startswith(m): bad.append((r, 'looks like a converted or original game file: ' + w))
        if d[:1] == b'\x80' and z > 1000 and e not in ('.icns',): bad.append((r, 'looks like ADX sound'))
        if len(d) >= 16 and z > 1 << 20 and e == '.nds': bad.append((r, 'a DS game'))
        if e in ('.md', '.txt', '.json', '.hks', '.py', '.sh', '.swift') and z > 400_000: bad.append((r, 'text file larger than expected'))
print('audit: %d files looked at, %d problems' % (n, len(bad))); [print('  ', *b) for b in bad]; sys.exit(bool(bad))
