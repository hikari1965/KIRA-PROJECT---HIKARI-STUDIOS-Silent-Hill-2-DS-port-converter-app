#!/usr/bin/env python3
"""HIKARI DEMAKE KIT - event script compiler (game-neutral).

  hdkscript.py SCRIPT.hks OUT.hdc

Script language (one command per line, '#' starts a comment, "..." strings, numbers in cm/degrees):

  start ROOM [x y z angle]          where a new game begins (room name from rooms.txt)
  zone NAME ROOM x0 z0 x1 z1 (enter|use|touch) [once] -> LABEL
  area NAME ROOM x0 z0 x1 z1 x2 z2 x3 z3 -> LABEL      four corners in order (a triangle: the last one twice); starts when James is inside
                                    a floor rectangle (cm) that runs LABEL when the walker walks in
                                    (enter), presses A inside it (use), or is inside it / bumps into
                                    a wall in it (touch: fires again after the walker backs off);
                                    once = only the first time
  wall NAME ROOM x0 z0 x1 z1 [off]  invisible barrier: the walker cannot step into the rectangle
                                    (off = starts switched off)
  wallon NAME / walloff NAME        switch a wall on / off
  :LABEL                            a place to jump to; ':newgame' runs at a new game,
                                    ':loaded' after a saved game is loaded (both optional)
  text "line"                       dialogue box, A advances ('|' = line break)
  say "NAME" "line"                 dialogue box with a speaker name
  msg N                             dialogue box with message N of nitro:/script/messages.txt
  voice NAME / sound NAME           play nitro:/audio/NAME.hda (voice waits until it ends or A)
  movie NAME                        play a converted movie (reserved: player not built yet)
  set FLAG / clear FLAG             flags (up to 2048 names, all start cleared)
  if FLAG LABEL / ifnot FLAG LABEL  branch on a flag
  goto LABEL / end                  jump / stop this event
  room ROOM [x y z angle]           go to a room (spawn point of the room if no position)
  wait FRAMES                       pause (60 per second)
  lock / unlock                     take away / give back walker control
  camera ROAD / camera auto         hold one camera road / back to automatic
  save                              save point: "Save? A yes / B no", writes the card save

Binary (.hdc, little endian): 'HKSC', u16 version 1, u16 flag count, then u32 counts and offsets:
strings, rooms, zones, code words, entry pcs (newgame, loaded); strings are NUL-terminated.
"""
import shlex
import struct
import sys

OPS = {'end': 0, 'text': 1, 'say': 2, 'msg': 3, 'voice': 4, 'sound': 5, 'movie': 6, 'set': 7,
       'clear': 8, 'if': 9, 'ifnot': 10, 'goto': 11, 'room': 12, 'wait': 13, 'lock': 14,
       'unlock': 15, 'camera': 16, 'save': 17, 'wallon': 18, 'walloff': 19, 'vsub': 20, 'camset': 21, 'pic': 22, 'picoff': 23, 'walk': 24, 'walkbg': 25, 'walkspeed': 26, 'npc': 27, 'npcoff': 28, 'rand': 29, 'demo': 30, 'demooff': 31}
NONE = 0xFFFFFFFF


class ScriptError(Exception):
    pass


def compile_script(src):
    strings, sidx = [], {}
    rooms, ridx = [], {}
    flags, fidx = ['has_map'], {'has_map': 0}       # flag 0 is reserved: the engine shows the town map on the touch screen when set
    labels, fixups, wall_refs = {}, [], []
    code, zones, walls, widx, polys = [], [], [], {}, []
    start = None

    def s(t):
        if t not in sidx:
            sidx[t] = len(strings)
            strings.append(t)
        return sidx[t]

    def r(t):
        if t not in ridx:
            ridx[t] = len(rooms)
            rooms.append(t)
        return ridx[t]

    def f(t):
        if t not in fidx:
            if len(flags) >= 2048:
                raise ScriptError('more than 2048 flags')
            fidx[t] = len(flags)
            flags.append(t)
        return fidx[t]

    def lab(t, line):
        fixups.append((len(code), t, line))
        code.append(0)

    def pos(args, line):
        if not args:
            return [0, 0, 0, 0, 0]
        if len(args) != 4:
            raise ScriptError('line %d: position needs x y z angle' % line)
        return [1] + [int(float(v)) for v in args]

    for n, raw in enumerate(src.splitlines(), 1):
        line = raw.split('#', 1)[0].strip() if '"' not in raw else raw.strip()
        if not line or line.startswith('#'):
            continue
        if line.startswith(':'):
            name = line[1:].strip()
            if name in labels:
                raise ScriptError('line %d: label %s defined twice' % (n, name))
            labels[name] = len(code)
            continue
        try:
            w = shlex.split(line, comments=True)
        except ValueError as e:
            raise ScriptError('line %d: %s' % (n, e))
        if not w:
            continue
        cmd, a = w[0].lower(), w[1:]
        if cmd == 'start':
            start = (r(a[0]), pos(a[1:], n))
        elif cmd == 'zone':
            if len(a) < 8 or '->' not in a:
                raise ScriptError('line %d: zone NAME ROOM x0 z0 x1 z1 enter|use [once] -> LABEL' % n)
            kind = a[6].lower()
            if kind not in ('enter', 'use', 'touch'):
                raise ScriptError('line %d: zone kind must be enter, use or touch' % n)
            once = 'once' in [x.lower() for x in a[7:a.index('->')]]
            x0, z0, x1, z1 = (int(float(v)) for v in a[2:6])
            zones.append([s(a[0]), r(a[1]), min(x0, x1), min(z0, z1), max(x0, x1), max(z0, z1),
                          {'enter': 0, 'use': 1, 'touch': 4}[kind] | (2 if once else 0), a[a.index('->') + 1], n])
        elif cmd == 'area':
            if len(a) != 12 or a[10] != '->':
                raise ScriptError('line %d: area NAME ROOM x0 z0 x1 z1 x2 z2 x3 z3 -> LABEL' % n)
            v = [int(float(q)) for q in a[2:10]]; polys.append(struct.pack('<8h', *v))
            zones.append([s(a[0]), r(a[1]), min(v[::2]), min(v[1::2]), max(v[::2]), max(v[1::2]), 8, a[11], n, len(polys) - 1])
        elif cmd == 'wall':
            if len(a) < 6:
                raise ScriptError('line %d: wall NAME ROOM x0 z0 x1 z1 [off]' % n)
            if a[0] in widx:
                raise ScriptError('line %d: wall %s defined twice' % (n, a[0]))
            x0, z0, x1, z1 = (int(float(v)) for v in a[2:6])
            widx[a[0]] = len(walls)
            walls.append(struct.pack('<HHhhhh', r(a[1]), 0 if (len(a) > 6 and a[6].lower() == 'off') else 1,
                                     min(x0, x1), min(z0, z1), max(x0, x1), max(z0, z1)))
        elif cmd in OPS:
            op = OPS[cmd]
            code.append(op)
            if cmd in ('text', 'voice', 'sound', 'movie', 'vsub', 'pic', 'demo'):
                code.append(s(a[0]))
            elif cmd == 'say':
                code += [s(a[0]), s(a[1])]
            elif cmd == 'msg':          # msg FILE INDEX  (text/FILE.txt line INDEX, from the user's install)
                code += [s(a[0]), int(a[1])]
            elif cmd in ('set', 'clear'):
                code.append(f(a[0]))
            elif cmd in ('if', 'ifnot'):
                code.append(f(a[0]))
                lab(a[1], n)
            elif cmd in ('goto', 'rand'):
                lab(a[0], n)
            elif cmd == 'room':
                code.append(r(a[0]))
                code += pos(a[1:], n)
            elif cmd == 'wait':
                code.append(int(a[0]))
            elif cmd in ('wallon', 'walloff'):
                wall_refs.append((len(code), a[0], n))
                code.append(0)
            elif cmd == 'save':
                code.append(s(a[0] if a else 'Save'))
            elif cmd in ('walk', 'walkbg'):
                code += [0x7FFFFFFF if a[0] == 'here' else int(float(a[0])) & 0xFFFFFFFF, 0x7FFFFFFF if a[1] == 'here' else int(float(a[1])) & 0xFFFFFFFF]
            elif cmd == 'npc':      # npc NAME x y z angle  (cm; y = ground height)
                code.append(s(a[0])); code += [int(float(v)) & 0xFFFFFFFF for v in a[1:5]]
            elif cmd == 'walkspeed':
                code.append(int(a[0]))
            elif cmd == 'camset':
                code += [int(float(v)) & 0xFFFFFFFF for v in a[:6]]
            elif cmd == 'camera':
                code.append(0xFFFF if a[0].lower() == 'auto' else int(a[0]))
        else:
            raise ScriptError('line %d: unknown command %r' % (n, cmd))
    for at, name, n in fixups:
        if name not in labels:
            raise ScriptError('line %d: no label %s' % (n, name))
        code[at] = labels[name]
    for at, name, n in wall_refs:
        if name not in widx:
            raise ScriptError('line %d: no wall %s' % (n, name))
        code[at] = widx[name]
    zrec = []
    for z in zones:
        if z[7] not in labels:
            raise ScriptError('line %d: no label %s' % (z[8], z[7]))
        zrec.append(struct.pack('<HHhhhhHHI', z[0], z[1], z[2], z[3], z[4], z[5], z[6], z[9] if len(z) > 9 else 0, labels[z[7]]))
    if start is None:
        raise ScriptError('no start command')
    sblob = b''.join(t.encode('utf-8') + b'\0' for t in strings)
    soff = [0]
    for t in strings[:-1]:
        soff.append(soff[-1] + len(t.encode('utf-8')) + 1)
    rblob = b''.join(struct.pack('<24s', t.encode()[:23]) for t in rooms)
    body = bytearray()
    hdr_size = 4 + 4 + 4 * 16
    def put(b):
        o = hdr_size + len(body)
        body.extend(b)
        while len(body) % 4:
            body.append(0)
        return o
    o_soff = put(struct.pack('<%dI' % len(soff), *soff))
    o_str = put(sblob)
    o_room = put(rblob)
    o_zone = put(b''.join(zrec))
    o_wall = put(b''.join(walls))
    o_poly = put(b''.join(polys))
    o_code = put(struct.pack('<%dI' % len(code), *[v & 0xFFFFFFFF for v in code]))   # negatives: two's complement
    o_start = put(struct.pack('<6i', start[0], *start[1]))
    hdr = struct.pack('<4sHH16I', b'HKSC', 1, len(flags), len(strings), o_soff, o_str, len(rooms), o_room,
                      len(zones), o_zone, len(code), o_code, o_start,
                      labels.get('newgame', NONE), labels.get('loaded', NONE), len(walls), o_wall, o_poly, 0)
    return hdr + bytes(body), {'strings': len(strings), 'rooms': rooms, 'zones': len(zones),
                               'flags': len(flags), 'code_words': len(code), 'labels': len(labels)}


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    try:
        data, info = compile_script(open(sys.argv[1], encoding='utf-8').read())
    except ScriptError as e:
        print('script error:', e)
        sys.exit(2)
    open(sys.argv[2], 'wb').write(data)
    print('compiled %s: %d bytes, %d zones, %d flags, %d strings, rooms %s' % (
        sys.argv[2], len(data), info['zones'], info['flags'], info['strings'], ', '.join(info['rooms'])))


if __name__ == '__main__':
    main()
