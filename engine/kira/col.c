// The rooms' own collision (nitro:/col/<room>.kcl, tools/kira_col.py): one-sided wall segments, floor triangles, poles.
// An integer version of the open 3DS port's collide.c / walk_step (GPL-3.0-or-later): 1 unit = 1/500 m, Y down.
#include "../source/hdk.h"
#include "game.h"
#include "compat.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

typedef struct { int v[9]; } Fl;
typedef struct { int x0, z0, x1, z1, top, bot, one; } Wl;
typedef struct { int x, z, bot, top, r; } Cl;
static u8 *s_d; static Fl *s_f; static Wl *s_w; static Cl *s_c; static int s_nf, s_nw, s_nc;
static float s_o[3];
typedef struct { s16 x0, x1, z0, z1; } Bx; static Bx *s_b;      // the outline of every floor piece in 1/31 m, a little wide: most are ruled out by it
#define EXTRA 64
static Wl s_x[EXTRA]; static int s_nx;

void col_extra_clear(void) { s_nx = 0; }
void col_extra_wall(float a, float b, float c, float d, float t, float o, bool one) {
    if (s_nx < EXTRA) s_x[s_nx++] = (Wl){ a, b, c, d, t, o, one };
}
bool col_on(void) { return s_d != NULL; }
void col_room(const char *name) {
    free(s_d); s_d = NULL; free(s_b); s_b = NULL; s_nx = 0;
    const Tile *t = tile_of(name); if (!t) return;
    s_o[0] = t->ox; s_o[1] = t->oy; s_o[2] = t->oz;
    char p[64]; snprintf(p, sizeof p, "nitro:/col/%s.kcl", name);
    FILE *f = fopen(p, "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    s_d = malloc(n);
    if (!s_d || fread(s_d, 1, n, f) != (size_t)n || memcmp(s_d, "KCL1", 4)) { free(s_d); s_d = NULL; fclose(f); return; }
    fclose(f);
    u32 *h = (u32 *)s_d; s_nf = h[1]; s_nw = h[2]; s_nc = h[3];
    s_f = (Fl *)(s_d + 16); s_w = (Wl *)(s_f + s_nf); s_c = (Cl *)(s_w + s_nw);
    s_b = malloc(s_nf * sizeof(Bx) + 4);
    if (s_b) for (int i = 0; i < s_nf; i++) {
        int lo[2], hi[2]; for (int a = 0; a < 2; a++) { const int *v = s_f[i].v + a * 2; lo[a] = hi[a] = v[0]; for (int k = 3; k < 9; k += 3) { if (v[k] < lo[a]) lo[a] = v[k]; if (v[k] > hi[a]) hi[a] = v[k]; } lo[a] = (lo[a] >> 4) - 1; hi[a] = (hi[a] >> 4) + 1; if (lo[a] < -32768) lo[a] = -32768; if (hi[a] > 32767) hi[a] = 32767; }
        s_b[i] = (Bx){ lo[0], hi[0], lo[1], hi[1] };
    }
}
static inline int abs_(int v) { return v < 0 ? -v : v; }
static const Wl *wall(int i) { return i < s_nw ? &s_w[i] : &s_x[i - s_nw]; }
static inline s64 side(const Wl *w, int x, int z) { return (s64)(x - w->x0) * (w->z1 - w->z0) - (s64)(z - w->z0) * (w->x1 - w->x0); }
ARM_CODE ITCM_CODE __attribute__((noinline)) static bool tri_y(const Fl *t, int x, int z, int *y) {
    const int *v = t->v;
    if ((x < v[0] && x < v[3] && x < v[6]) || (x > v[0] && x > v[3] && x > v[6]) || (z < v[2] && z < v[5] && z < v[8]) || (z > v[2] && z > v[5] && z > v[8])) return false;
    s64 d = (s64)(v[5] - v[8]) * (v[0] - v[6]) + (s64)(v[6] - v[3]) * (v[2] - v[8]); if (!d) return false;
    s64 a = (s64)(v[5] - v[8]) * (x - v[6]) + (s64)(v[6] - v[3]) * (z - v[8]), b = (s64)(v[8] - v[2]) * (x - v[6]) + (s64)(v[0] - v[6]) * (z - v[8]);
    if (d < 0) d = -d, a = -a, b = -b;
    s64 e = d >> 13;                                 // a hair over the edge still counts
    if (a < -e || b < -e || d - a - b < -e) return false;
    float fa = (float)a / (float)d, fb = (float)b / (float)d;
    *y = v[7] + (int)(fa * (v[1] - v[7]) + fb * (v[4] - v[7])); return true;
}
// next floor piece from i on whose outline holds the place
ARM_CODE ITCM_CODE __attribute__((noinline)) static int fl_next(int i, int x, int z) {
    const Bx *b = s_b; if (!b) return i; const int X = x >> 4, Z = z >> 4;
    for (; i < s_nf; i++) if (X >= b[i].x0 && X <= b[i].x1 && Z >= b[i].z0 && Z <= b[i].z1) return i;
    return i;
}
static bool floor_climb(int x, int z, int yr, int up, int down, int *out) {      // highest floor from up above to down below
    bool ok = false; int best = 0, y;
    for (int i = 0; (i = fl_next(i, x, z)) < s_nf; i++) if (tri_y(&s_f[i], x, z, &y) && y >= yr - up && y <= yr + down && (!ok || y < best)) best = y, ok = true;
    if (ok) *out = best;
    return ok;
}
static bool floor_near(int x, int z, int yr, int step, int *out) {
    bool ok = false; int best = 0, y;
    for (int i = 0; (i = fl_next(i, x, z)) < s_nf; i++) if (tri_y(&s_f[i], x, z, &y) && abs_(y - yr) <= step && (!ok || abs_(y - yr) < abs_(best - yr))) best = y, ok = true;
    if (ok) *out = best;
    return ok;
}
static inline bool spans(const Wl *w, int y, int h) { return w->top < y - 10 && w->bot > y - h; }
ARM_CODE ITCM_CODE __attribute__((noinline)) static void push(int *x, int *z, int y, int h, int r) {
    for (int it = 0; it < 3; it++) {
        bool mv = false;
        for (int i = 0; i < s_nw + s_nx; i++) {
            const Wl *w = wall(i);
            if ((*x < w->x0 - r && *x < w->x1 - r) || (*x > w->x0 + r && *x > w->x1 + r) || (*z < w->z0 - r && *z < w->z1 - r) || (*z > w->z0 + r && *z > w->z1 + r)) continue;
            if (!spans(w, y, h) || (w->one && side(w, *x, *z) < 0)) continue;
            float dx = w->x1 - w->x0, dz = w->z1 - w->z0, l2 = dx * dx + dz * dz; if (l2 < 1) continue;
            float t = ((*x - w->x0) * dx + (*z - w->z0) * dz) / l2; t = t < 0 ? 0 : t > 1 ? 1 : t;
            float ox = *x - (w->x0 + dx * t), oz = *z - (w->z0 + dz * t), d2 = ox * ox + oz * oz;
            if (d2 >= (float)r * r) continue;
            float d = sqrtf(d2);
            if (d < 1) { float l = sqrtf(l2), s = w->one ? -1 : 1; ox = -dz / l * s; oz = dx / l * s; d = 0; } else ox /= d, oz /= d;
            *x += (int)lroundf(ox * (r - d)); *z += (int)lroundf(oz * (r - d)); if (r - d > 0.5f) mv = true;
        }
        for (int i = 0; i < s_nc; i++) {
            const Cl *k = &s_c[i]; int q = r + k->r;
            if (abs_(*x - k->x) > q || abs_(*z - k->z) > q || y < k->top || k->bot < y - h) continue;
            float dx = *x - k->x, dz = *z - k->z, d = sqrtf(dx * dx + dz * dz); if (d > q || d < 1) continue;
            float s = (q - d + 1) / d; *x += (int)lroundf(dx * s); *z += (int)lroundf(dz * s); mv = true;
        }
        if (!mv) break;
    }
}
// first wall met going from (x,z) to (qx,qz), front to back; 0..1 along the way, 2 = none
ARM_CODE ITCM_CODE __attribute__((noinline)) static float ray(int x, int z, int qx, int qz, int y, int h) {
    float best = 2; int rx = qx - x, rz = qz - z;
    int lx = x < qx ? x : qx, hx = x > qx ? x : qx, lz = z < qz ? z : qz, hz = z > qz ? z : qz;
    for (int i = 0; i < s_nw + s_nx; i++) {
        const Wl *w = wall(i);
        if ((hx < w->x0 && hx < w->x1) || (lx > w->x0 && lx > w->x1) || (hz < w->z0 && hz < w->z1) || (lz > w->z0 && lz > w->z1) || !spans(w, y, h)) continue;
        int sx = w->x1 - w->x0, sz = w->z1 - w->z0; s64 den = (s64)rx * sz - (s64)rz * sx; if (!den) continue;
        if (w->one && !(side(w, x, z) >= 0 && side(w, qx, qz) < 0)) continue;
        s64 t = (s64)(w->x0 - x) * sz - (s64)(w->z0 - z) * sx, u = (s64)(w->x0 - x) * rz - (s64)(w->z0 - z) * rx;
        if (den < 0) den = -den, t = -t, u = -u;
        if (t < 0 || t > den || u < 0 || u > den) continue;
        float ft = (float)t / (float)den; if (ft < best) best = ft;
    }
    return best;
}
static void to_u(fx x, fx y, fx z, int *X, int *Y, int *Z) {
    *X = (int)((s_o[0] + x / 4096.0f) * 500); *Y = (int)(-(s_o[1] + y / 4096.0f) * 500); *Z = (int)(-(s_o[2] + z / 4096.0f) * 500);
}
static fx yfx(int Y) { return (fx)((-Y / 500.0f - s_o[1]) * 4096); }

// highest floor at most 0.45 m above footY (any depth below): places a figure
bool col_floor_fx(fx x, fx z, fx footY, fx *out) {
    int X, Y, Z, y; to_u(x, footY, z, &X, &Y, &Z);
    if (!floor_climb(X, Z, Y, 225, 1000000, &y)) return false;
    *out = yfx(y); return true;
}
static bool step(int *x, int *y, int *z, int dx, int dz, int h, int r, int climb) {
    int nx = *x + dx, nz = *z + dz, ny; push(&nx, &nz, *y, h, r);
    if (ray(*x, *z, nx, nz, *y, h) <= 1) { nx = *x + dx; nz = *z + dz; if (ray(*x, *z, nx, nz, *y, h) <= 1) return false; int qx = nx, qz = nz; push(&qx, &qz, *y, h, r); if (abs_(qx - nx) + abs_(qz - nz) > r) return false; }
    if (floor_climb(nx, nz, *y, climb, climb, &ny)) { *x = nx; *y = ny; *z = nz; return true; }
    if (nx == *x && nz == *z) return false;
    float mx = nx - *x, mz = nz - *z, l = sqrtf(mx * mx + mz * mz);                 // small gaps between street maps
    if (!floor_near(*x + (int)(mx / l * 100), *z + (int)(mz / l * 100), *y, 40, &ny)) return false;
    *x = nx; *z = nz; return true;
}
bool col_move_fx(fx *x, fx *y, fx *z, fx dx, fx dz, int tall, int radius) {          // James: 900, 130 (install units)
    int X, Y, Z; to_u(*x, *y, *z, &X, &Y, &Z);
    int ax = X, ay = Y, az = Z, n = 1; float ux = dx * 500 / 4096.0f, uz = -dz * 500 / 4096.0f, l = sqrtf(ux * ux + uz * uz);
    if (l > 60) n = (int)ceilf(l / 60);
    float fx_ = X, fz_ = Z;
    for (int i = 0; i < n; i++) { fx_ += ux / n; fz_ += uz / n; if (!step(&X, &Y, &Z, (int)lroundf(fx_) - X, (int)lroundf(fz_) - Z, tall, radius, 160)) break; fx_ = X; fz_ = Z; }
    if (X == ax && Z == az) return false;
    *x += (fx)((X - ax) * (4096 / 500.0f)); *z -= (fx)((Z - az) * (4096 / 500.0f)); if (Y != ay) *y = yfx(Y);
    return true;
}
// free line at a height above the feet: 0..1 of the way to the first wall
float col_ray_fx(fx x, fx y, fx z, fx qx, fx qz, int lo, int hi) {
    int X, Y, Z, A, B, C; to_u(x, y, z, &X, &Y, &Z); to_u(qx, y, qz, &A, &B, &C);
    float t = ray(X, Z, A, C, Y - lo, hi - lo); return t > 1 ? 1 : t;
}

// is there floor in another map near this height? (stage metres; reads only that map's small collision file)
bool col_peek(const char *room, float wx, float wy, float wz) {
    char p[64]; snprintf(p, sizeof p, "nitro:/col/%s.kcl", room); FILE *f = fopen(p, "rb");
    if (!f) { p[strlen(p) - 1] = 'p'; f = fopen(p, "rb"); }
    if (!f) return true;                                  // unknown: the caller tries it
    u32 h[4]; bool ok = false; int X = (int)(wx * 500), Y = (int)(-wy * 500), Z = (int)(-wz * 500), y; Fl t[8];
    if (fread(h, 4, 4, f) == 4) for (u32 n = h[1]; n && !ok;) { u32 c = n > 8 ? 8 : n; if (fread(t, sizeof(Fl), c, f) != c) break; n -= c; for (u32 i = 0; i < c; i++) if (tri_y(&t[i], X, Z, &y) && abs_(y - Y) < 500) ok = true; }
    fclose(f); return ok;
}

#ifdef HDK_PT
bool col_floor_u(float x, float z, float yr, float st, float *o) { int y; if (!s_d || !floor_near((int)x, (int)z, (int)yr, (int)st, &y)) return false; *o = y; return true; }
#endif
