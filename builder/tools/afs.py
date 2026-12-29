"""afs.py VOICE.afs OUT LIST : takes the numbered voice files (N.adx) of the list out of the install's own archive (the rest is never played by the game's scenes). Local only."""
import struct, sys
f = open(sys.argv[1], 'rb'); m, n = struct.unpack('<4sI', f.read(8)); assert m[:3] == b'AFS'; T = struct.unpack('<%dI' % (2 * n), f.read(8 * n))
want = {int(x) for x in open(sys.argv[3]).read().split()}
for i in sorted(want):
    f.seek(T[2 * i]); d = f.read(T[2 * i + 1])
    if d: open('%s/%d.adx' % (sys.argv[2], i), 'wb').write(d)
print(len(want), 'of', n, 'voices')
