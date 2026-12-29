"""Room camera from generic camera-road data (own implementation; the engine's cam.c does the same).

A road (metres, Y up, room-local after the converter centres the room):
  switch  rectangle p0, p1 (pivot), p2 + (y_lo, y_hi): where the walker must stand for the road to apply
  road    rectangle + (y_lo, y_hi): where the camera may be
  move    0 chase (behind the walker, kept inside the road area), 1 settle (same, fixed height),
          2 fixed angle (pitch, yaw, distance to the watch point), 4 circle (treated like chase)
  type    4 high priority, 0 normal, 3 low priority; 1, 2, 5 are event-driven roads and are skipped
  proj    screen distance in 448-line pixels -> vertical field of view 2 * atan(224 / proj)
The behaviour is a simple model of what the data describes, not any game's camera code.
"""
import math

import numpy as np

PRIO = {4: 3, 0: 2, 3: 1}          # road type -> priority (missing = not used)
CHASE_DIST = (1.2, 1.6, 2.0, 2.5)  # metres behind the walker by area size (tiny, small, wide, outdoor)
EYE = 1.7                          # chase camera height above the feet (plus the road's offset)
LIFT_REACH, LIFT = 2.2, 0.9          # chase camera closer than this (m) horizontally: rise 0.9 m per m
WATCH = 0.4                        # watch point = feet + WATCH + road watch offset


def usable(r):
    return r['type'] in PRIO


def _rect(a):
    p1 = np.array(a['p1'], float)
    u = np.array(a['p0'], float) - p1
    v = np.array(a['p2'], float) - p1
    return p1, u, v


def inside(a, x, z, y=None, margin=0.0):
    p1, u, v = _rect(a)
    d = np.array([x, z]) - p1
    uu, vv = float(u @ u), float(v @ v)
    s = float(d @ u) / uu if uu > 1e-9 else 0.0
    t = float(d @ v) / vv if vv > 1e-9 else 0.0
    mu = margin / math.sqrt(uu) if uu > 1e-9 else 0
    mv = margin / math.sqrt(vv) if vv > 1e-9 else 0
    ok = -mu <= s <= 1 + mu and -mv <= t <= 1 + mv
    if ok and y is not None:
        lo, hi = min(a['y']), max(a['y'])
        ok = lo - 0.5 <= y <= hi + 0.5
    return ok


def clamp_rect(a, x, z):
    p1, u, v = _rect(a)
    d = np.array([x, z]) - p1
    uu, vv = float(u @ u), float(v @ v)
    s = min(1.0, max(0.0, float(d @ u) / uu)) if uu > 1e-9 else 0.0
    t = min(1.0, max(0.0, float(d @ v) / vv)) if vv > 1e-9 else 0.0
    q = p1 + u * s + v * t
    return float(q[0]), float(q[1])


def rect_dist(a, x, z):
    cx, cz = clamp_rect(a, x, z)
    return math.hypot(cx - x, cz - z)


def pick(roads, x, y, z, cur=-1):
    """Index of the road for a walker at (x, y, z): keep `cur` while inside its switch area, else the
    highest-priority road whose switch area holds the walker, else the nearest switch area."""
    if 0 <= cur < len(roads) and usable(roads[cur]) and inside(roads[cur]['switch'], x, z, y):
        return cur
    best, bp = -1, -1
    for i, r in enumerate(roads):
        if usable(r) and inside(r['switch'], x, z, y) and PRIO[r['type']] > bp:
            best, bp = i, PRIO[r['type']]
    if best >= 0:
        return best
    d = [(rect_dist(r['switch'], x, z), i) for i, r in enumerate(roads) if usable(r)]
    return min(d)[1] if d else -1


def fovy(r):
    return 2 * math.atan(224.0 / max(100.0, r['proj']))


def view(r, x, y, z, angle):
    """-> (eye xyz, watch xyz) for a walker with feet at (x, y, z) facing `angle` (radians, 0 = -Z,
    pi/2 = +X)."""
    wy = y + WATCH + min(3.0, max(0.0, r['watch_up']))
    ylo, yhi = min(r['road']['y']), max(r['road']['y'])
    if r['move'] == 2:
        p, yw = r['pitch'], r['yaw']
        look = (math.sin(yw) * math.cos(p), math.sin(p), -math.cos(yw) * math.cos(p))
        ex, ey, ez = x - look[0] * r['dist'], wy - look[1] * r['dist'] + r.get('up', 0.0), z - look[2] * r['dist']
    else:
        d = CHASE_DIST[r['size']]
        ex, ez = x - math.sin(angle) * d, z + math.cos(angle) * d
        ey = y + EYE + (r.get('up', 0.0) if r['move'] == 0 else 0.0)
    ex, ez = clamp_rect(r['road'], ex, ez)
    if r['move'] != 2:
        # pinned close by the road rectangle (narrow rooms): rise and look down over the shoulder
        # instead of filling the screen with the walker's back
        h = math.hypot(ex - x, ez - z)
        ey += max(0.0, LIFT_REACH - h) * LIFT
    ey = min(yhi, max(ylo, ey))
    return (ex, ey, ez), (x, wy, z)
