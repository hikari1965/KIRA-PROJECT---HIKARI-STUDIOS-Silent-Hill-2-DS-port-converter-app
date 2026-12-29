#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: scene number and figure kinds of every staged scene (.dem of the open 3DS port's pack) -> one text line each.
usage: mkkinds.py <demo dir> <out.txt>. GPL-3.0-or-later."""
import glob, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
import hdkscene as S
o = open(sys.argv[2], 'w')
for f in sorted(glob.glob(os.path.join(sys.argv[1], '*.dem'))):
    d = S.parse_dem(f); o.write('%s %d %s\n' % (os.path.splitext(os.path.basename(f))[0], d['no'], ' '.join('%x' % c['kind'] for c in d['chars'] if c['model'])))
