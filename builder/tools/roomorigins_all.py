#!/usr/bin/env python3
"""All rooms -> origins.json {room: [ox, oy, oz, xmin, xmax, zmin, zmax]} (converter frame, source metres). Mac Pro batch."""
import sys, os, json
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.join(H, '..', 'converter'), os.path.join(H, 'converter')]
from hdk.readers import READERS
R = READERS['sh2pc']; game = sys.argv[1]; out = {}
rooms = R.list_rooms(game)
for i, r in enumerate(rooms):
    try:
        P = R.load_room(game, r).flatten()[0].reshape(-1, 3)
        lo, hi = P.min(0), P.max(0); c = (lo + hi) / 2
        out[r] = [round(float(v), 3) for v in (c[0], c[1], c[2], lo[0], hi[0], lo[2], hi[2])]
    except Exception as e:
        out[r] = str(e)
    open(sys.argv[2] + '.progress', 'w').write('%d %d origins\n' % (i + 1, len(rooms)))
json.dump(out, open(sys.argv[2], 'w'), indent=0)
