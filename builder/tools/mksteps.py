#!/usr/bin/env python3
"""The footsteps of the loading screen, from the game's own boot print (data/etc/effect/footmark.tbn2, 64 x 64 DXT).
   mksteps.py INSTALL/data out/steps.bin [preview.png]
How they lie was measured on frames of the PS2 game: someone walks off over a black screen, a print every step, left and right
in turn, each foot turned out by ten degrees (that lean is in the picture itself; the left foot is its mirror image). Two walks were seen.
File (little endian): "HKS1", u16 tiles, u16 prints; tiles (4 bit, levels 1..14); a print: u8 walk, u8 cells, then cells x { u16 map place, u16 tile }."""
import struct, sys, math
from PIL import Image
WALKS = [  # direction (degrees right of straight up), size of the picture on a 256 x 192 screen, the first two prints (left, right), the way of two steps in tiles
    (22, 27.5, [('L', 13.4, 124.2), ('R', 57.4, 95.2)], (32, -72), 5),
    (45, 34.5, [('R', 77.0, 169.3), ('L', 86.8, 119.6)], (64, -64), 6)]

def c5(c): return ((c >> 11) * 255 // 31 + (c >> 5 & 63) * 255 // 63 + (c & 31) * 255 // 31) // 3
def footmark(path):
    b = open(path, 'rb').read()[96:]; im = Image.new('L', (64, 64))
    for n in range(256):
        k = b[n * 16:n * 16 + 16]; c0, c1 = struct.unpack('<HH', k[8:12]); ix = int.from_bytes(k[12:], 'little')
        a, c = c5(c0), c5(c1); p = [a, c, (2 * a + c) // 3, (a + 2 * c) // 3]
        for i in range(16): im.putpixel((n % 16 * 4 + i % 4, n // 16 * 4 + i // 4), p[ix >> 2 * i & 3])
    return im
def centre(im):
    s = sx = sy = 0
    for y in range(im.height):
        for x in range(im.width):
            v = im.getpixel((x, y))
            if v > 14: s += v; sx += v * x; sy += v * y
    return sx / s, sy / s

def main():
    src = footmark(sys.argv[1] + '/etc/effect/footmark.tbn2'); tiles, index, prints = [], {}, []; Z = 4
    show = Image.new('L', (512, 192))
    for w, (way, size, first, step, n) in enumerate(WALKS):
        for i in range(n):
            foot, x, y = first[i & 1]; x += step[0] * (i >> 1); y += step[1] * (i >> 1)
            im = src if foot == 'R' else src.transpose(Image.FLIP_LEFT_RIGHT)
            big = im.resize((int(size * Z * .87), int(size * Z)), Image.LANCZOS).rotate(-way, Image.BICUBIC, expand=True)
            cx, cy = centre(big); sheet = Image.new('L', (256 * Z, 320 * Z)); sheet.paste(big, (round(x * Z - cx), round((y + 64) * Z - cy)))
            pic = sheet.resize((256, 320), Image.BOX).crop((0, 64, 256, 256)); cells = []
            show.paste(Image.composite(pic, show.crop((w * 256, 0, w * 256 + 256, 192)), pic.point(lambda v: 255 if v > 9 else 0)), (w * 256, 0))
            for ty in range(24):
                for tx in range(32):
                    px = [min(14, (v * 14 + 90) // 200) for v in pic.crop((tx * 8, ty * 8, tx * 8 + 8, ty * 8 + 8)).tobytes()]
                    if not any(px): continue
                    t = bytes(px[k] | px[k + 1] << 4 for k in range(0, 64, 2))
                    if t not in index: index[t] = len(tiles); tiles.append(t)
                    cells.append((ty * 32 + tx, index[t]))
            if cells: prints.append((w, cells))
    assert len(tiles) <= 128, len(tiles)
    o = b'HKS1' + struct.pack('<HH', len(tiles), len(prints)) + b''.join(tiles)
    for w, cells in prints: o += struct.pack('<BB', w, len(cells)) + b''.join(struct.pack('<HH', *c) for c in cells)
    open(sys.argv[2], 'wb').write(o); print('steps.bin: %d tiles, %d prints, %d bytes' % (len(tiles), len(prints), len(o)))
    if len(sys.argv) > 3: show.save(sys.argv[3])
main()
