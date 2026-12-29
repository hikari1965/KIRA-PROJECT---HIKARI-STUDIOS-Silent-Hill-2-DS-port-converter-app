"""hdrvalues.py apply VALUES.json ROOMS_DIR : puts our own tuned numbers (fog colour and range, room brightness, start spot: bytes 49..66 without the flags byte) into the converted rooms."""
import json, sys, os
V = json.load(open(sys.argv[2])); n = 0
for r, (a, b) in ((q, V[q]) for q in (sys.argv[4:] or V)):
    p = '%s/%s/%s.hdr' % (sys.argv[3], r, r)
    if not os.path.exists(p): print('missing', r); sys.exit(1)
    with open(p, 'r+b') as f: f.seek(49); f.write(bytes.fromhex(a)); f.seek(58); f.write(bytes.fromhex(b)); n += 1
print(n, 'rooms')
