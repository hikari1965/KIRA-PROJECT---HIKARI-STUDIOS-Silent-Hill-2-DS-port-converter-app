// HIKARI DEMAKE KIT - room camera driven by the room's camera-road data (format: DESIGN.md).
// Same model as converter/hdk/camera.py (the converter's visibility pass must see what this shows):
//   pick: keep the current road while the walker is in its switch area, else the highest-priority
//         road whose switch area holds the walker, else the nearest switch area.
//   view: move 2 (fixed angle): camera = watch point - look(pitch, yaw) * dist;
//         others: camera CHASE_DIST behind the walker at EYE (+ the road's offset);
//         then clamped into the road rectangle and its height range. Watch = feet + WATCH + offset.
// Float math (a few dozen operations per frame).
#include <math.h>
#include "hdk.h"

static const float CHASE_DIST[4] = { 1.2f, 1.6f, 2.0f, 2.5f };
#define EYE   1.7f
#define LIFT_REACH 2.2f     // same as camera.py
#define LIFT       0.9f
#define WATCH 0.4f

static float a2r(int a) { return (float)a * (6.2831853f / 32768.0f); }

// rectangle-local coordinates (s along p0-p1, t along p2-p1, 0..1 inside)
static void rect_st(const HdkRect *r, float x, float z, float *s, float *t, float *uu, float *vv) {
    float p1x = r->p[2] * 0.01f, p1z = r->p[3] * 0.01f;
    float ux = r->p[0] * 0.01f - p1x, uz = r->p[1] * 0.01f - p1z;
    float vx = r->p[4] * 0.01f - p1x, vz = r->p[5] * 0.01f - p1z;
    float dx = x - p1x, dz = z - p1z;
    *uu = ux * ux + uz * uz; *vv = vx * vx + vz * vz;
    *s = *uu > 1e-6f ? (dx * ux + dz * uz) / *uu : 0;
    *t = *vv > 1e-6f ? (dx * vx + dz * vz) / *vv : 0;
}

static bool rect_inside(const HdkRect *r, float x, float y, float z) {
    float s, t, uu, vv;
    rect_st(r, x, z, &s, &t, &uu, &vv);
    if (s < 0 || s > 1 || t < 0 || t > 1) return false;
    return y >= r->ylo * 0.01f - 0.5f && y <= r->yhi * 0.01f + 0.5f;
}

static void rect_clamp(const HdkRect *r, float *x, float *z) {
    float s, t, uu, vv;
    rect_st(r, *x, *z, &s, &t, &uu, &vv);
    s = s < 0 ? 0 : s > 1 ? 1 : s;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float p1x = r->p[2] * 0.01f, p1z = r->p[3] * 0.01f;
    *x = p1x + (r->p[0] * 0.01f - p1x) * s + (r->p[4] * 0.01f - p1x) * t;
    *z = p1z + (r->p[1] * 0.01f - p1z) * s + (r->p[5] * 0.01f - p1z) * t;
}

static int road_pick(float x, float y, float z, int cur) {
    const HdkRoad *rd = g_room.road;
    int n = g_room.h->road_count;
    if (cur >= 0 && cur < n && rd[cur].prio && rect_inside(&rd[cur].sw, x, y, z)) return cur;
    int best = -1, bp = 0;
    for (int i = 0; i < n; i++)
        if (rd[i].prio > bp && rect_inside(&rd[i].sw, x, y, z)) { best = i; bp = rd[i].prio; }
    if (best >= 0) return best;
    float bd = 1e30f;
    for (int i = 0; i < n; i++) {
        if (!rd[i].prio) continue;
        float cx = x, cz = z;
        rect_clamp(&rd[i].sw, &cx, &cz);
        float d = (cx - x) * (cx - x) + (cz - z) * (cz - z);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// Free camera for tight places: it stands on open floor with a clear line to the walker, keeps its place while that holds, eases
// round behind him, and picks the most open side (behind first) when the line is lost.
static bool s_free; static float s_fx, s_fz; static bool s_fok;
void roadcam_reset(void) { g_e.road = -1; s_free = s_fok = false; }
static float clear_dist(float x, float z, float y, float a, float max) {       // open floor from (x, z) in direction a
    fx fy; float d = 0.3f;
#ifdef HDK_GAME
    if (col_on()) {                                    // walls of the game's collision at head height, and of the visible room
        float m = max + 0.25f, t = col_ray_fx((fx)(x * 4096), (fx)(y * 4096), (fx)(z * 4096), (fx)((x + sinf(a) * m) * 4096), (fx)((z - cosf(a) * m) * 4096), 600, 900) * m - 0.25f;
        for (; d < t; d += 0.2f) if (walk_solid((fx)((x + sinf(a) * d) * 4096), (fx)((z - cosf(a) * d) * 4096), (fx)(y * 4096), 130, 185)) break;
        d -= 0.2f; return d > t ? (t < 0.1f ? 0.1f : t) : d;
    }
#endif
    for (; d < max; d += 0.2f) if (!walk_floor((fx)((x + sinf(a) * d) * 4096), (fx)((z - cosf(a) * d) * 4096), (fx)((y + 0.3f) * 4096), &fy)) break;
    return d - 0.2f > max ? max : d - 0.2f;
}
// outdoors: never inside the hill behind the walker
static void lift_eye(float y, fx ex, fx *ey, fx ez) {
    fx f; if (g_room.name[0] == 'c' && walk_floor(ex, ez, (fx)((y + 2.4f) * 4096), &f) && *ey < f + FX(0.7)) *ey = f + FX(0.7);
}
static bool free_cam(float x, float y, float z, float D, fx *ex, fx *ey, fx *ez, fx *tx, fx *ty, fx *tz) {
    bool cut = false; float dx = s_fx - x, dz = s_fz - z, d = sqrtf(dx * dx + dz * dz), a = atan2f(dx, -dz), back = a2r(g_e.pl.angle) + 3.14159265f;
    if (s_fok && (d > D + 3 || clear_dist(x, z, y, a, d) < d - 0.45f || d < 0.7f)) s_fok = false;
    if (!s_fok) {
        float bs = -9;
        for (int i = 0; i < 16; i++) {
            float w = back + (i & 1 ? 1 : -1) * ((i + 1) / 2) * 0.3927f, c = clear_dist(x, z, y, w, D), off = ((i + 1) / 2) / 8.0f, sc = c - off * 0.9f;
            if (sc > bs) { bs = sc; a = w; d = c; }
        }
        s_fok = cut = true;
    }
    float df = remainderf(back - a, 6.2831853f), st = (g_e.running ? 0.05f : 0.028f) * VBL_PER_FRAME;
    if ((keysHeld() & (KEY_UP | KEY_LEFT | KEY_RIGHT)) && !cut) { float na = a + (df > st ? st : df < -st ? -st : df); if (clear_dist(x, z, y, na, 1.5f) >= 1.4f) a = na; }
    float c = clear_dist(x, z, y, a, D), want = d > D ? D : d < D * 0.8f ? d + 0.06f : d; d = want < c ? want : c; if (d < 0.3f) d = 0.3f;
    s_fx = x + sinf(a) * d; s_fz = z - cosf(a) * d;
    float up = 1.75f + (d < 2.0f ? (2.0f - d) * 0.35f : 0);
    *ex = (fx)(s_fx * 4096); *ez = (fx)(s_fz * 4096); *ey = (fx)((y + up) * 4096); lift_eye(y, *ex, ey, *ez);
    *tx = (fx)(x * 4096); *tz = (fx)(z * 4096); *ty = (fx)((y + 1.15f) * 4096); g_e.fovy = DEG(60); g_e.camFree = true;
    return cut;
}
static bool open_air(void) { return g_room.name[0] == 'c'; }
static bool tuned_room(void) { return g_room.name[0] == 'c' && g_room.name[1] == 'a' && (g_room.name[2] == '0' ? g_room.name[3] == '4' : g_room.name[2] == '1' && (g_room.name[3] == '1' || g_room.name[3] == '2')); }

bool roadcam_update(fx *ex, fx *ey, fx *ez, fx *tx, fx *ty, fx *tz) {
    float x = g_e.pl.x / 4096.0f, y = g_e.pl.y / 4096.0f, z = g_e.pl.z / 4096.0f;
#ifdef HDK_GAME
    extern bool g_boat; static bool s_bon;
#ifndef HDK_OLDCAM
    { bool cut; if (g_scriptCam < 0 && !g_boat && gcam_update(ex, ey, ez, tx, ty, tz, &cut)) {
        extern bool g_backFollow; static bool was; if (g_backFollow) { was = true; return free_cam(x, y, z, open_air() ? 3.0f : 2.4f, ex, ey, ez, tx, ty, tz); }      // R: behind him
        s_fok = false; if (was) { was = false; cut = true; } return cut; } }    // the game's own camera module
#endif
    if (g_boat) {                                      // rowing: behind the boat, turning after it, looking out over the bow
        static float a; float w = a2r(g_e.pl.angle), k = remainderf(w - a, 6.2831853f); bool cut = !s_bon || fabsf(k) > 2; a = cut ? w : a + k * 0.03f * VBL_PER_FRAME; s_bon = true;
        float sn = sinf(a), cs = cosf(a); *ex = (fx)((x - sn * 3.9f) * 4096); *ez = (fx)((z + cs * 3.9f) * 4096); *ey = (fx)((y + 1.95f) * 4096);
        *tx = (fx)((x + sn * 3) * 4096); *tz = (fx)((z - cs * 3) * 4096); *ty = (fx)((y + 1.1f) * 4096); g_e.fovy = DEG(60); g_e.camFree = true; g_e.road = -1; s_fok = false; return cut;
    }
    s_bon = false;
#endif
    if (!g_room.road || !g_room.h->road_count || (open_air() && !tuned_room() && g_room.name[1] == 'a')) return free_cam(x, y, z, open_air() ? 3.4f : 2.6f, ex, ey, ez, tx, ty, tz);
    int prev = g_e.road;
    g_e.road = (g_scriptCam >= 0 && (u32)g_scriptCam < g_room.h->road_count) ? g_scriptCam   // held by a script
             : road_pick(x, y, z, prev);
    if (g_e.road < 0) return false;
    const HdkRoad *r = &g_room.road[g_e.road];
    g_e.camFree = false;
    {   // walker far from every camera road (a converted room with roads only in one corner): chase camera
        float qx = x, qz = z;
        rect_clamp(&r->sw, &qx, &qz);
        bool far_ = (qx - x) * (qx - x) + (qz - z) * (qz - z) > 8.0f * 8.0f;
        if (far_ && !tuned_room()) return free_cam(x, y, z, open_air() ? 3.4f : 2.6f, ex, ey, ez, tx, ty, tz);
        if (tuned_room() || far_) {     // forest: always the far chase (PS2 distance)
            float a = a2r(g_e.pl.angle);
            // at the edge of the map the camera comes closer: more than 0.8 m outside, the void below the ground shows
            float d = 3.4f; const HdkHeader *h = g_room.h;
            while (d > 1.4f && (x - sinf(a) * d < h->bbmin[0] * 0.01f - 0.8f || x - sinf(a) * d > h->bbmax[0] * 0.01f + 0.8f ||
                                z + cosf(a) * d < h->bbmin[2] * 0.01f - 0.8f || z + cosf(a) * d > h->bbmax[2] * 0.01f + 0.8f)) d -= 0.1f;
            *ex = (fx)((x - sinf(a) * d) * 4096); *ez = (fx)((z + cosf(a) * d) * 4096);
            *ey = (fx)((y + 2.5f) * 4096); lift_eye(y, *ex, ey, *ez);
            *tx = g_e.pl.x; *ty = (fx)((y + (g_room.name[0] == 'c' ? 1.0f : WATCH)) * 4096); *tz = g_e.pl.z;
            g_e.fovy = DEG(60); g_e.camFree = true;
            return g_e.road != prev;
        }
    }
    float wy = y + WATCH + r->watch_up * 0.01f;
    float cx, cy, cz;
    if (r->move == 2) {
        float p = a2r((s16)r->pitch), w = a2r(r->yaw), d = r->dist * 0.01f;
        float lx = sinf(w) * cosf(p), ly = sinf(p), lz = -cosf(w) * cosf(p);
        cx = x - lx * d; cy = wy - ly * d + r->up * 0.01f; cz = z - lz * d;
    } else {
        float d = CHASE_DIST[r->size & 3], a = a2r(g_e.pl.angle);
        cx = x - sinf(a) * d; cz = z + cosf(a) * d;
        cy = y + EYE + (r->move == 0 ? r->up * 0.01f : 0);
    }
    rect_clamp(&r->rd, &cx, &cz);
    if (r->move != 2) {     // pinned close by the road rectangle: rise and look over the shoulder
        float h = sqrtf((cx - x) * (cx - x) + (cz - z) * (cz - z));
        if (g_e.road != prev) s_free = false;
        s_free = h < (s_free ? 2.3f : 1.5f);
        if (s_free) return free_cam(x, y, z, 2.6f, ex, ey, ez, tx, ty, tz) || g_e.road != prev;
        s_fok = false;
        if (h < LIFT_REACH) cy += (LIFT_REACH - h) * LIFT;
    }
    bool lowcam = false;
#ifdef HDK_GAME
    if (open_air() && !tuned_room() && col_on()) {       // streets: a camera behind a wall of the game's collision -> free camera
        static int bad; float t = col_ray_fx(g_e.pl.x, g_e.pl.y, g_e.pl.z, (fx)(cx * 4096), (fx)(cz * 4096), 600, 900);
        bad = t < 1 || walk_solid((fx)(cx * 4096), (fx)(cz * 4096), g_e.pl.y, 130, 185) ? 30 : bad > 0 ? bad - 1 : 0;
        if (bad) return free_cam(x, y, z, 3.4f, ex, ey, ez, tx, ty, tz) || g_e.road != prev;
        s_fok = false;
    }
#ifndef HDK_NOOCC
    else if (!open_air() && col_on()) {                  // rooms: a camera standing in the room itself (floor below it) with a visible wall or pillar between
        static int blk, room_, how; static float keep; fx f; int hit = 0, n = 0; float ux = cx - x, uz = cz - z, l = sqrtf(ux * ux + uz * uz), first = 0;
        if (room_ != *(int *)g_room.name) blk = 0, room_ = *(int *)g_room.name;
        float hy = cy < r->rd.ylo * 0.01f ? r->rd.ylo * 0.01f : cy; if (hy > r->rd.yhi * 0.01f) hy = r->rd.yhi * 0.01f;
        if (hy < y + 0.3f) hy = y + 0.3f;
        hy -= y; bool over = false; static int low;
        if (l > 1.0f && walk_floor((fx)(cx * 4096), (fx)(cz * 4096), (fx)((y + 0.6f) * 4096), &f))
            for (float d = 0.5f; d < l - 0.3f; d += 0.2f, n++) {
                fx X = (fx)((x + ux / l * d) * 4096), Z = (fx)((z + uz / l * d) * 4096); int at = (int)((1.4f + (hy - 1.4f) * d / l) * 100);
                if (walk_solid(X, Z, g_e.pl.y, 125, 165)) { if (!hit++) first = d; } else if (at > 165 && walk_solid(X, Z, g_e.pl.y, at - 8, at + 8)) over = true;       // a beam above the head line
            }
        low = room_ && over ? 24 : low > 0 ? low - 1 : 0;
        if (low && cy > y + 1.6f) cy = y + 1.6f, lowcam = true;
        bool b = hit > 0 && hit <= 6 && hit * 2 < n + 4;   // many hits in a row: a wall the view runs along, not one across it
        if (blk <= 0 && b) {                               // what is possible here: closer on the same line, the free camera, or nothing better
            how = first >= 1.5f ? 1 : 0; keep = first - 0.25f;
            for (int i = 0; !how && i < 8; i++) if (clear_dist(x, z, y, i * 0.7854f, 2.6f) >= 1.6f) how = 2;
            if (!how && first >= 0.9f) how = 1;            // a tight corner: right behind him
        }
        blk = b ? (blk < 0 ? blk + 1 : 24) : blk > 0 ? blk - 1 : g_e.road != prev ? 0 : -6;      // starts after 6 ticks, ends 24 after it is clear
        if (blk > 0 && how == 1) { if (b && first >= 0.9f) keep = first - 0.25f; if (keep < l) { cx = x + ux / l * keep; cz = z + uz / l * keep; } }
        if (blk > 0 && how == 2) return free_cam(x, y, z, 2.6f, ex, ey, ez, tx, ty, tz) || g_e.road != prev;
        s_fok = false;
    }
#endif
#endif
    float lo = r->rd.ylo * 0.01f, hi = r->rd.yhi * 0.01f;
    if (cy < lo && !lowcam) cy = lo;
    if (cy > hi) cy = hi;
    if (!open_air() && cy < y + 0.3f) cy = y + 0.3f;      // never under the floor he stands on
    {   // roads that look up (watch point high over him): never so far that he leaves the picture at the bottom
        float h = sqrtf((cx - x) * (cx - x) + (cz - z) * (cz - z)); if (h < 0.5f) h = 0.5f;
        float up = atan2f(y + 0.9f - cy, h) + a2r(r->fovy) * 0.42f;
        if (up < 1.4f && wy > cy + h * tanf(up)) wy = cy + h * tanf(up);
    }
    int fov = r->fovy;
#ifdef HDK_GAME
    {   // the first two outdoor places: James larger there too, as in the rest of the game (kira/gcam.c); a part of the same picture, never more than it showed
        float h = sqrtf((cx - x) * (cx - x) + (cz - z) * (cz - z)); if (h < 0.5f) h = 0.5f;
        float f = a2r(fov), at = atan2f(wy - cy, h), feet = atan2f(y - cy, h), tall = atan2f(y + 1.8f - cy, h) - feet, q = 1.35f;
        if (tall * q > f * .6f) q = f * .6f / tall;
        if (q > 1 && (open_air() || g_room.name[0] == 'o')) {
            float n = 2 * atanf(tanf(f / 2) / q), low = at - (f - n) / 2; if (feet < at - n * .42f) { at = feet + n * .42f; if (at < low) at = low; }
            wy = cy + h * tanf(at); fov = (int)(n * (32768 / 6.2831853f));
        }
    }
#endif
    *ex = (fx)(cx * 4096); *ey = (fx)(cy * 4096); *ez = (fx)(cz * 4096);
    *tx = g_e.pl.x; *ty = (fx)(wy * 4096); *tz = g_e.pl.z;
    g_e.fovy = fov;
    return g_e.road != prev;
}
