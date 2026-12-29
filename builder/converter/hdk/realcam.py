"""The game's own camera, offline (sh2view.c = sh2cam.c of the sh23ds port, GPL-3.0): the views the player can really get in a room."""
import ctypes, glob, math, os, struct, subprocess
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
GLB = {'ca': 1, 'cb': 2, 'cc': 3, 'cd': 4}
_lib = None


def _load():
    global _lib
    if _lib is None:
        so, src = os.path.join(HERE, '_sh2view.so'), os.path.join(HERE, 'sh2view.c')
        if not os.path.exists(so):
            tmp = so + str(os.getpid()); subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-w', '-o', tmp, src, '-lm'], check=True); os.replace(tmp, so)
        _lib = ctypes.CDLL(so)
    return _lib


def blob(game_dir, area):
    """all roads of the area, the area-wide file first (as tools/mkcamfog.py)"""
    o, end = b'', None
    fs = [f for b in ('bg', 'bg2') for d in ('data/', '') for f in glob.glob(os.path.join(game_dir, d + b, area, '*.cam'))]
    for f in sorted(set(fs), key=lambda f: (not f.endswith('GB.cam'), f)):
        b = open(f, 'rb').read()
        for i in range(0, len(b) - 127, 128):
            r = b[i:i + 128]
            if struct.unpack_from('<i', r, 0x44)[0] & 1:
                end = r
                break
            o += r
    return o + end if o and end else None


def views(game_dir, room, origin, walk, far, max_pos=500, yaws=8, aspect=4 / 3, near=0.1, margin_deg=0.0, reach=11.0, stage=4):
    """walk: room-local feet points -> views V x 10 (eye, target, fovy, aspect, near, far) in room-local metres, one per spot and facing"""
    b = blob(game_dir, room[:2])
    if not b or not len(walk):
        return np.zeros((0, 10), np.float32)
    w = np.asarray(walk, float)
    if len(w) > max_pos:
        w = w[np.linspace(0, len(w) - 1, max_pos).astype(int)]
    g = (w + np.asarray(origin)) * [500, -500, -500]
    a = np.arange(yaws) * 2 * math.pi / yaws
    a = np.where(a > math.pi, a - 2 * math.pi, a)
    sp = np.concatenate([np.repeat(g, yaws, 0), np.tile(a, len(g))[:, None]], 1).astype(np.float32)
    out = np.zeros((len(sp), 8), np.float32)
    buf = ctypes.create_string_buffer(b, len(b))
    _load().sh2view(buf, GLB.get(room[:2], 5), stage, len(sp), sp.ctypes.data_as(ctypes.c_void_p), out.ctypes.data_as(ctypes.c_void_p))
    e = out[:, :3] / [500, -500, -500] - origin
    l = out[:, 3:6] * [1, -1, -1]
    ok = np.isfinite(out).all(1) & (np.linalg.norm(e - np.repeat(w, yaws, 0), axis=1) < reach)      # the engine's own camera takes over farther out
    fov = 2 * np.arctan(224 / np.maximum(out[:, 6], 100)) + math.radians(margin_deg)
    v = np.concatenate([e, e + l, fov[:, None], np.full((len(e), 1), aspect), np.full((len(e), 1), near), np.full((len(e), 1), far)], 1)[ok]
    k = np.unique(np.round(v[:, :7], 1), axis=0, return_index=True)[1]      # fixed angles: many facings give one view
    return v[np.sort(k)].astype(np.float32)


def fog(room, path=None):
    """(A, B, end in metres) of the room's day fog from env.txt (tools/mkcamfog.py): visibility = A + B / distance"""
    here = os.path.join(HERE, '..', '..')
    for f in [path] if path else [os.path.join(os.environ.get('KIRA_WORK', here), 'nitrofs', 'events', 'env.txt'), os.path.join(here, 'env.txt'), os.path.join(here, 'out', 'local', 'nitrofs_v1', 'events', 'env.txt')]:
        if f and os.path.exists(f):
            for l in open(f):
                c = l.split()
                if c[:2] == [room, '-']:
                    s, e, n, x = float(c[5]) / 500, float(c[6]) / 500, int(c[7]) / 255, int(c[8]) / 255
                    if e > s > 0:
                        a, b = (x * e - n * s) / (e - s), (n - x) * e * s / (e - s)
                        if a < -0.02:
                            return a, b, min(32.0, b / -a)
    return -0.933, 11.13, 11.93


def scenes(origin, lo, hi, far, most=160, aspect=4 / 3, near=0.1):
    """views of the staged scenes whose camera stands in this room (world box lo..hi, metres); scenecams.json from tools/scenecams.py's reader"""
    import json
    here = os.path.join(HERE, '..', '..')
    f = next((f for f in (os.path.join(os.environ.get('KIRA_WORK', here), 'scenecams.json'), os.path.join(here, 'scenecams.json'), os.path.join(here, 'out', 'local', 'scenecams.json')) if os.path.exists(f)), None)
    if not f:
        return np.zeros((0, 10), np.float32)
    v = np.array([c for s in json.load(open(f)).values() for c in s], float)
    v = v[((v[:, :3] >= np.asarray(lo) - .3) & (v[:, :3] <= np.asarray(hi) + .3)).all(1)]
    if len(v) > most:
        v = v[np.linspace(0, len(v) - 1, most).astype(int)]
    v[:, :3] -= origin
    v[:, 3:6] -= origin
    v[:, 6] += math.radians(3)
    return np.concatenate([v, np.tile([aspect, near, far], (len(v), 1))], 1).astype(np.float32)
