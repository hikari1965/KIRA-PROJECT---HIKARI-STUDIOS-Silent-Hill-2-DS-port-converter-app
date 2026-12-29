#!/usr/bin/env python3
"""Project KIRA tables for the game layer (engine/kira): tiles.txt (every converted room: place, box, outdoor group) and
enemies.txt (placements in room cm) from the converter's room origins + the 3DS port's event pack. GPL-3.0-or-later.
usage: kira_tables.py <events dir of the pack> <origins.json> <rooms dir> <out dir>"""
import json, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'converter'))
from hdk.readers.sh2pc import in_grid
ev, orig, rooms, out = sys.argv[1:5]
O = {k: v for k, v in json.load(open(orig)).items() if isinstance(v, list)}
have = {f[:-4] for f in os.listdir(rooms) if f.endswith('.hdr')}
stage = dict(l.split() for l in open(os.path.join(ev, 'rooms.txt')) if len(l.split()) == 2)
MERGE = {'ca11': ('ca10', 'ca14')}; GROUP = {'ca': 0, 'cb': 1, 'cc': 2, 'cd': 3, 'lk': 4}
box = {}; T = []
for m in sorted(O):
    if m not in have: continue
    o = O[m]; b = list(o[3:7])
    for p in MERGE.get(m, ()):
        q = O[p]; b = [min(b[0], q[3]), max(b[1], q[4]), min(b[2], q[5]), max(b[3], q[6])]
    box[m] = b; T.append('%s %.3f %.3f %.3f %.2f %.2f %.2f %.2f %d' % (m, *o[:3], *b, GROUP[m[:2]] if in_grid(m) else -1))
open(os.path.join(out, 'tiles.txt'), 'w').write('\n'.join(T) + '\n')
area_of = {}
for m, s in stage.items(): area_of.setdefault(int(s), set()).add(m[:2])
E = []; miss = []
for l in open(os.path.join(ev, 'enemies.txt')):
    f = l.split()
    if len(f) != 9: continue
    st, kind, i = int(f[0]), "%x" % (int(f[1], 16) & 0xffff), int(f[2]); x, y, z = float(f[3]) / 500, -float(f[4]) / 500, -float(f[5]) / 500
    c = [((b[1] - b[0]) * (b[3] - b[2]), m) for m, b in box.items() if b[0] <= x <= b[1] and b[2] <= z <= b[3]]
    pre = area_of.get(st, set()); own = [k for k in c if k[1][:2] in pre]
    exact = [k for k in own if stage.get(k[1]) == str(st)]
    c = sorted(exact or own or c)
    if not c: miss.append((st, i)); continue
    # outdoors a row must be found from every tile that holds it; indoors the smallest room of the stage
    for m in ([k[1] for k in c] if c[0][1][:2] in GROUP else [c[0][1]]):
        o = O[m]; E.append('%s %d %d %d %s %d %s %d %d %s' % (m, (x - o[0]) * 100, (y - o[1]) * 100, (z - o[2]) * 100, kind, i, f[7], st, int(float(f[6]) / 4096 * 32768 / 6.2831853) & 32767, f[8]))
open(os.path.join(out, 'enemies.txt'), 'w').write('\n'.join(E) + '\n')
print('tiles %d, enemy rows %d, without a converted room %d; stages of the event table without their rooms: %s' % (len(T), len(E), len(miss), sorted(set(stage) - have)[:80]))
