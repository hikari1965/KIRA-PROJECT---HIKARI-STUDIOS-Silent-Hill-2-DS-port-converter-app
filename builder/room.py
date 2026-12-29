#!/usr/bin/env python3
"""room.py ROOM GAME WORK : one room of the game from the install to its packed DS file. The order of the steps matters. GPL-3.0-or-later
A repair that fails or makes the room much larger is taken back; the room itself must succeed."""
import json, os, shutil, struct, subprocess, sys, time
B = os.path.dirname(os.path.abspath(__file__)); T, C, CF = B + '/tools/', B + '/converter/', B + '/config/'; r, G, W = sys.argv[1:4]; D = G + '/data'
S = '%s/raw/%s' % (W, r); d = S + '/' + r; f = d + '/%s.hdr' % r; O = W + '/origins.json'; join = r == 'ca11'          # ca11, the cemetery: three maps of the game are one DS room
def call(must, *c, **e):
    t = time.time(); q = subprocess.run([sys.executable, *map(str, c)], env=dict(os.environ, **e)).returncode; print('-- %s %d (%.0f s)' % (os.path.basename(str(c[0])), q, time.time() - t), flush=True)
    if q and (must or os.environ.get('KIRA_STRICT')): sys.exit('room %s: %s failed' % (r, c[0]))
    return q
def mend(tool, *c, grow=1.0, **e):
    """a repair of the finished room; taken back when it fails or adds more than its share"""
    shutil.copy(f, f + '.was'); z = os.path.getsize(f); q = call(False, T + tool, *c, **e)
    if q or os.path.getsize(f) > z * grow + 4096: shutil.copy(f + '.was', f); print('   taken back')
    os.remove(f + '.was')
shutil.rmtree(S, ignore_errors=True); os.makedirs(d)
call(True, C + 'hdkconv.py', 'convert', '--reader', 'sh2pc', '--game', G, '--config', CF + 'rooms.json', '--rooms', 'ca11+ca10+ca14' if join else r, '--out', d, '--hwlight', '--tex4x4', '--no-cam-cull', '--decals')
call(True, T + 'hdrvalues.py', 'apply', CF + 'hdr_values.json', S, r)
if r == 'ps55': call(True, T + 'twoside.py', f, f)
call(True, T + 'groundflag.py', f); call(True, T + 'texedge.py', f)
if not join: call(True, T + 'roomlight.py', '--rooms', S, '--game', G, '--lighting', W + '/pack/lighting.txt', r)
call(True, T + 'groundsmall.py', f); call(True, T + 'texfit.py', f)
call(True, T + 'texfit.py', 290 if join else 304, f, PALKB='57')          # room for two people with their own pictures, everywhere
if not join:
    mend('oneside.py', D, O, S, '--write', r)
    for i in range(2): mend('uvflat.py', D, O, S, '--write', r, grow=1.1)
    mend('lightmend.py', D, O, S, '--write', r, grow=1.25)
if r[0] == 'c' and r != 'ca04': mend('groundmend.py', G, O, S, '--write', r, grow=1.6 if join else 1.08)
call(True, T + 'palfit.py', f)
o = '%s/packed/%s.hdr' % (W, r); q = subprocess.run([B + '/bin/hdkz', f, o + '.t']).returncode
if q: sys.exit('packing failed')
os.replace(o + '.t', o); shutil.copy(f, '%s/raw/%s.hdr' % (W, r)); shutil.rmtree(S)
