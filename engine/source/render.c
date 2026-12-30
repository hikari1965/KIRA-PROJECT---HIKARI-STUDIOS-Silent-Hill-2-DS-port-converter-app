// HIKARI DEMAKE KIT - 3D: cameras, chunk culling under the DS polygon budget, CPU flashlight
// (vertex colours patched into the display lists), hardware fog, display lists by DMA.
// Fog table and the cone-light maths come from LINEWALKER (same author, GPL-3.0-or-later).
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hdk.h"

// The hardware keeps at most 2048 polygons / 6144 vertices per frame AFTER clipping and back-face
// culling, so the number of triangles we may SEND is larger. It adapts from the hardware counter
// of the previous frame: over 1900 -> send less, under 1700 -> send more (nearest chunks first,
// so anything dropped is far away in the fog).
#ifndef BUDGET_LATE
#define BUDGET_LATE 2900  // a late frame alone never cuts below this: a slower picture is better than missing walls
#endif
#ifndef BUDGET_MIN
#define BUDGET_MIN 2000
#endif
#ifndef BUDGET_MAX
#define BUDGET_MAX 5200   // above the converter road_tris (3600); polygon/vertex RAM are per frame
#endif
#ifndef BUDGET_CUT
#define BUDGET_CUT 3400
#endif
int g_starve;               // 1: figures and furniture left too little room for the walls (a fight in a small room): lighter figures, fewer objects, until the room changes or there is plenty of room
int g_figFew;               // > 0: a picture was just too full; only the nearest monster wears its detailed skin for three seconds
// 2026-12-24: what a list costs in the polygon memory cannot be told from its triangles (60 to 90 % of what is sent is turned away or outside). So nothing
// is chosen beforehand any more: nearest first, everything is sent, and the console's own counters (polygons, vertices) and the clock say when to stop.
// As the games of the study do it (HIKARI CODER research/ds-games-study/REPORT-NINE-GAMES.md). -DHDK_OLDBUDGET = the triangle budget of before.
#ifdef HDK_OLDBUDGET
#define SENDMAX s_budget
#else
#define SENDMAX 100000
#define LIVE
#endif
#define FULL_P 1985      // stop here: up to 60 polygons are still on their way through the queue
#define FULL_V 5920
extern volatile int g_vbl;
static int s_t0;         // line the picture began at (render_begin)
void render_begin(int line) { s_t0 = line; }
static int now_line(void) { int a = g_vbl, b = vline(); if (a != g_vbl) { a = g_vbl; b = 0; } return a * 263 + b; }
static int s_newRoom;                                // pictures until the new room may be shown: its first one must be whole, the photo of the old one stands meanwhile
// Time is the last reason: a picture that comes a blank or two late is not seen, a wall that is missing in one picture is (AKIRA's flicker in the streets). Rooms that
// are slow all the time are cut by the budget (g_missed), evenly in every picture
static inline bool full_up(void) { return GFX_POLYGON_RAM_USAGE >= FULL_P || GFX_VERTEX_RAM_USAGE >= FULL_V; }
static bool too_late(void) { return !s_newRoom && now_line() - s_t0 > (VBL_PER_FRAME + 3) * 263; }      // asked once for each chunk
static int s_budget = 3000, s_settle;      // s_settle: pictures after a room change (dark) in which late frames do not count
#ifdef HDK_PASSDBG
static int g_passP[5];
#endif
int heap_raw(void);        // room.c
int g_workFree = 60;       // lines the last picture had left over, its light not counted (main.c)
int g_stage[4], g_lastCut, g_lastPolys, g_lastVerts;       // g_lastPolys: hardware polygons of the frame before (g_rs is cleared at the start of a frame)
int s_figPolys;            // hardware polygons of the figures alone (measured while they are drawn one-sided)
// CPU torch: at most this many vertices relit per frame; nearer chunks first, the rest keep
// last frame's colours and catch up when the light stops moving
#define LIGHT_BUDGET (HDK_FPS == 30 ? 5000 : 2500)
int g_missed;   // set by main: the previous frame missed its vblank
#define NEAR_F 0.15f
static float s_near = NEAR_F;     // room camera roads may push the near plane out
RenderStats g_rs;
static float s_far = 20.0f;
static u8 s_stamp = 1;            // lighting stamp: changes when ambient-only colours are valid
int g_fogExtraCm;                 // room camera: fog is measured from the walker, not the camera
static int s_fogExtraCm = -1;
static float s_cutDist = 99;     // distance of the nearest chunk left out for the polygon budget (m)

// ---- fog ------------------------------------------------------------------------
static void make_fog(float start, float end) {
    // entry i covers Z-buffer depth OFFSET + i*STEP (15-bit depth = (ndc*0.5+0.5)*0x7FFF)
    const int OFFSET = 0x6000, SHIFT = 2, STEP = 0x400 >> SHIFT;
    const float n = s_near, f = s_far;
    glFogShift(SHIFT);
    glFogOffset(OFFSET);
    for (int i = 0; i < 32; i++) {
        float d = (OFFSET + i * STEP + STEP / 2) / 32767.0f;
        float ndc = d * 2.0f - 1.0f;
        float dist = 2.0f * f * n / ((f + n) - ndc * (f - n));
        float t = (dist - start) / (end - start);
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        t = t * t * (3 - 2 * t);
        int dens = (int)(t * 127);
        if (ndc >= 1.0f || dist < 0) dens = 127;
        glFogDensity(i, dens);
    }
}

// The room's own fog (PC 0x458de0): visibility A + B / depth is a straight line in the DS's depth units, so a table that covers just the
// stretch between clear and full reproduces it exactly. k < 1 pulls the whole curve nearer (polygon budget).
RoomFog g_env;
static float s_envK = 1;
static int zdepth(float w) { const float n = s_near, f = s_far; int d = (int)((((f + n) - 2 * f * n / w) / (f - n) * 0.5f + 0.5f) * 32767); return d < 0 ? 0 : d > 32767 ? 32767 : d; }
static void make_env_fog(float k) {
    float A = g_env.A, B = g_env.B * k; int d1 = zdepth(B / (1 - A)), d0 = zdepth(B / -A), shift = 10;
    while (shift > 0 && 32 * (0x400 >> shift) < d0 - d1 + 1) shift--;
    int step = 0x400 >> shift; if (d1 + 32 * step > 32767) d1 = 32767 - 32 * step;
    if (d1 < 0) d1 = 0;
    glFogShift(shift); glFogOffset(d1);
    for (int i = 0; i < 32; i++) {
        float ndc = (d1 + (i + 1) * step) / 32767.0f * 2 - 1, q = (s_far + s_near) - ndc * (s_far - s_near), w = q > 1e-4f ? 2 * s_far * s_near / q : 1e4f, t = 1 - (A + B / w);
        glFogDensity(i, t <= 0 ? 0 : t >= 1 ? 127 : (int)(t * 127 + .5f));
    }
}

#ifdef HDK_VTDBG
s16 g_vtDump[1300]; int g_vtAge[4];
#endif
void render_init(void) {
    glInit();
    glEnable(GL_TEXTURE_2D | GL_FOG | GL_ANTIALIAS | GL_BLEND);
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);
}

// where a place of the room is on the screen, with the camera of the picture being drawn
static int s_eye[12];
bool render_project(fx x, fx y, fx z, int *sx, int *sy) {
    s64 a = x - g_e.ex, b = y - g_e.ey, c = z - g_e.ez; const int *m = s_eye;
    int r = (int)((a * m[0] + b * m[1] + c * m[2]) >> 12), u = (int)((a * m[3] + b * m[4] + c * m[5]) >> 12), d = (int)((a * m[6] + b * m[7] + c * m[8]) >> 12);
    if (d < 800) return false;
    int t = divf32(isin(m[9] / 2), icos(m[9] / 2)), k = mulf32(d, t); if (k < 1) return false;      // half the picture's height at that distance
    *sx = 128 + (int)((s64)r * 96 / k); *sy = 96 - (int)((s64)u * 96 / k); return true;
}
static void classes(void);
void render_room_setup(void) {
    HdkHeader *h = g_room.h; classes();
    s_near = NEAR_F; s_budget = BUDGET_MAX; s_settle = 24; s_newRoom = 2;      // a new room starts with everything and gives back what does not fit while the screen is still dark
    s_far = h->fog_end_cm / 100.0f + 0.5f;     // fully fogged beyond fog end: cull there
    make_fog(h->fog_start_cm / 100.0f, h->fog_end_cm / 100.0f);
    s_fogExtraCm = -1;                          // recomputed by the first frame
    glFogColor(h->fog[0], h->fog[1], h->fog[2], 31);
    s_stamp++;
    if (!s_stamp) s_stamp = 1;
}

// ---- lighting (CPU, per vertex, written into the display list COLOR words) -------
// No divisions per vertex: 1/d^2 comes from a 256-entry reciprocal table indexed by the top
// bits of d^2 (CLZ is one cycle on the ARM9); the other divisors are per-frame constants.
static int s_lx, s_ly, s_lz, s_dx, s_dy, s_dz;   // light pos in vertex units, dir *4096
static int s_amb, s_R2, s_sp2, s_shift;
static u32 s_kR, s_kS;                            // 2^32 * 256 / R2, 2^32 * 64 / sp2
static u16 s_recip[256];                          // 2^24 / (256 + i)
static int s_lastKey[8];

bool figlight_dark(void);
static bool s_hwTorch, s_vtxTorch, s_poor;      // s_poor: a DS without the memory for light at the corners (bw01): the light of the 3D hardware stays, at full strength
static fx s_tx, s_ty, s_tz;           // torch position (fx12 world)
static int s_lastK = -1;              // last torch light level sent this frame

// hardware torch, per chunk, after the original's beam (read in sh23ds main.c / envlight.c): 2 x beam x cookie x ramp x N.L. The ramp is full up
// to 3 m and gone at 12 m, the cookie 1 - tan^2(angle) / tan^2(45 deg); the doubling saturates, so near walls are fully lit. The DS light has no
// place, only a direction: every chunk gets its own, from the lamp to its middle (a chunk around James: along the beam), so floors catch it too.
static void hw_torch_chunk(const HdkChunk *ch) {
    int cx = (ch->c[0] * 4096 / 100) - s_tx, cy = (ch->c[1] * 4096 / 100) - s_ty, cz = (ch->c[2] * 4096 / 100) - s_tz;
    int64_t d2 = (int64_t)cx * cx + (int64_t)cy * cy + (int64_t)cz * cz;      // fx24
    int len = (int)sqrt64(d2) + 1, rad = ch->radius * 4096 / 100;               // fx12
    int d = len - rad; if (d < 0) d = 0;
    int ramp = d <= FX(3) ? 4096 : d >= FX(12) ? 0 : (FX(12) - d) / 9;
    int cookie = 4096;
    if (rad < len) {
        int co = (int)(((int64_t)cx * s_dx + (int64_t)cy * s_dy + (int64_t)cz * s_dz) / len);       // fx12 cosine to its middle
        int r = rad * 2048 / len; co = co + ((4096 - co) * r >> 12);             // half of its own width counts
        if (co > 4096) co = 4096;
        cookie = co < 2900 ? 0 : 8192 - (int)((int64_t)(1 << 24) * 4096 / (co * co));
        if (cookie < 0) cookie = 0;
    }
    if (s_vtxTorch && !s_poor) cookie = rad >= len ? 1500 : cookie * 5 >> 3;               // only until its corners have their own light: about what they will get, so that it does not flash up first
    int k = (62 * (ramp * (410 + (cookie * 3686 >> 12)) >> 12)) >> 12;           // a tenth spills over: the small screen needs it
    if (k > 31) k = 31;
    int vx = cx + (int)((int64_t)s_dx * rad >> 12), vy = cy + (int)((int64_t)s_dy * rad >> 12), vz = cz + (int)((int64_t)s_dz * rad >> 12);
    int vl = (int)sqrt64((int64_t)vx * vx + (int64_t)vy * vy + (int64_t)vz * vz) + 1;
    int lx = (int)((int64_t)vx * 511 / vl), ly = (int)((int64_t)vy * 511 / vl), lz = (int)((int64_t)vz * 511 / vl);
    int key = k << 18 ^ (lx & 1016) << 9 ^ (ly & 1016) << 2 ^ (lz & 1016) >> 3; if (!k) key = 0;
    if (key == s_lastK) return;                                                 // same light: no command
    s_lastK = key; while (DMA_CR(0) & DMA_BUSY) {}                               // (a list may still be on its way)
    glLight(0, RGB15(k, k * 30 / 31, k * 27 / 31), lx, ly, lz);
}

// ---- torch per corner (DSi: the CPU has the time). The strength at every corner goes into its emission, so light runs smoothly over walls and floors; one light per
// chunk gave whole walls the same light and saw teeth where two chunks meet. Same beam as hw_torch_chunk: 2 x beam x cookie x ramp x N.L, here with the true angle.
#ifdef HDK_EVLOG
extern u32 g_perf[];
#define VT_T0 int vt0 = REG_VCOUNT;
#define VT_T1(i) { u32 q = vsince(REG_VCOUNT, vt0); g_perf[i]++; g_perf[i + 1] += q; if (q > g_perf[i + 2]) g_perf[i + 2] = q; }
#else
#define VT_T0
#define VT_T1(i)
#endif
static u16 s_isq[768]; static u16 s_cook[76]; int g_vtSpent; static int s_lastVerts;
static void vt_tables(void) {
    for (int i = 0; i < 768; i++) { int v = (int)(1048576.0f / sqrtf(i + 256)); s_isq[i] = v > 65535 ? 65535 : v; }
    for (int i = 0; i < 76; i++) { float c = (2900 + i * 16) / 4096.0f; int v = (int)((2 - 1 / (c * c)) * 4096); s_cook[i] = v < 0 ? 0 : v > 4096 ? 4096 : v; }
}
static u32 vt_count_skip(u32 c) {                            // words that follow a command word
    static const u8 NP[256] = { [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 2, [0x24] = 1, [0x25] = 1, [0x26] = 1, [0x27] = 1, [0x28] = 1, [0x29] = 1, [0x2a] = 1, [0x30] = 1, [0x31] = 1, [0x40] = 1 };
    return NP[c & 255] + NP[c >> 8 & 255] + NP[c >> 16 & 255] + NP[c >> 24];
}
static int vt_count(const u32 *w, u32 n) { const u32 *e = w + n; int k = 0; while (w < e) { u32 c = *w++; if ((c & 0xffffff) == 0x222131) k++; w += vt_count_skip(c); } return k; }      // corners of a list
typedef struct { s16 x, y, z; u16 c; u32 n; u16 refs, now; } VU;   // a corner; many polygons share it, so its light is worked out once and written to every place that uses it
static u32 *s_chLo, *s_chHi;      // the part of the list that changed (it must leave the cache before the DS draws it)
ARM_CODE ITCM_CODE __attribute__((noinline)) static void vt_light(u32 *list, VU *v, int nv, const u16 *ref) {
    u32 *lo = (u32 *)0xffffffff, *hi = NULL;
    const int lx = s_lx, ly = s_ly, lz = s_lz, dx = s_dx, dy = s_dy, dz = s_dz, sh = s_shift - 6;
    for (; nv--; v++) {
        u32 bc = v->c, nw = v->n; int a = (v->x - lx) >> sh, b = (v->y - ly) >> sh, d = (v->z - lz) >> sh, T = 0;       // 1/64 m
        int nd = ((s32)(nw << 22) >> 22) * a + ((s32)(nw << 12) >> 22) * b + ((s32)(nw << 2) >> 22) * d;
        if (nd < 0) {
            u32 d2 = a * a + b * b + d * d;
            if (d2 < 768 * 768 && d2 >= 256) {
                int q = (31 - __builtin_clz(d2)) & ~1, r = (q - 8) >> 1; u32 m = d2 >> (q - 8), is = s_isq[m - 256];    // 1 / distance = is / 2^20 >> r
                int len = (int)((m * is >> 16) << r) >> 4, ramp = len <= 192 ? 4096 : (768 - len) * 455 >> 6;
                int dot = (a * dx + b * dy + d * dz) >> 12, co = dot > 0 ? (int)((u32)dot * is >> 8) >> r : 0, k = 410;
                int l = (int)(is >> 3) >> r; if (l > 2048) l = 2048;                                 // a metre of width counts half: soft edge
                co += (4096 - co) * l >> 12; if (co > 4096) co = 4096;
                if (co > 2900) k += s_cook[(co - 2900) >> 4] * 3686 >> 12;
                int ndl = (int)(((u32)(-nd) >> 4) * is >> 13) >> r; if (ndl > 4096) ndl = 4096;
                T = (k * ramp >> 12) * ndl >> 12; T = T * (58 - (T * 30 >> 12)) >> 12; if (T > 31) T = 31;        // bends over towards 28: the plain doubling burnt white doors and floors out
            }
        }
        if (T) {
            int cr = (bc & 31) + T, cg = (bc >> 5 & 31) + (T * 31 >> 5), cb = (bc >> 10 & 31) + (T * 28 >> 5);
            if (cr > 31) cr = 31;
            if (cg > 31) cg = 31;
            if (cb > 31) cb = 31;
            bc = cr | cg << 5 | cb << 10;
        }
        int n = v->refs; if (bc == v->now) { ref += n; continue; }          // most corners look away from the lamp or lie beyond it: nothing to write
        v->now = bc; bc <<= 16; do { u32 *o = list + *ref++; *o = bc; if (o < lo) lo = o; if (o > hi) hi = o; } while (--n);
    }
    s_chLo = lo; s_chHi = hi;
}

// Big polygons near the lamp are divided into pieces of about a metre while James is close: a wall panel of 3 x 3 m has no corner where the beam lands, and stayed dark.
struct TChunk { u32 *w, *at; VU *v; u16 *ref; u32 n, nv, nr; u8 state, no, hot, div, cold, age, lit; };      // w: the divided list, NULL = the chunk's own list; hot: the beam was on it when it was last lit
typedef struct { s16 x, y, z, s, t; u16 c; u32 n; } TV;
// A DS (4 MB, half the speed) lights only the pieces the beam is on this way, with a tenth of the memory; the others keep the light of the 3D hardware.
static int TV_MAX = 2600, TO_MAX = 48000, VU_MAX = 8000, VR_MAX = 16000; static u32 TESS_ALL = 1500 << 10;
typedef struct { u16 hash[8192]; TV *tv; u32 *to; VU *v; u16 *head, *next, *off; } TWork;
static TWork *s_w; static int s_on, s_nv, s_nr; static u32 s_tessBytes;
static u32 tsize(const struct TChunk *t) { return t->n * 4 + t->nv * sizeof(VU) + t->nr * 2; }
static void tfree(struct TChunk *t, u32 *own) {               // own: the chunk's list gets its own colours back (NULL: it goes away too)
    if (!t->v) return;
    if (own && !t->w) { const u16 *r = t->ref; for (u32 i = 0; i < t->nv; i++) for (int k = t->v[i].refs; k--; ) own[*r++] = (u32)t->v[i].c << 16; }
    s_tessBytes -= tsize(t); free(t->w); free(t->at); free(t->v); free(t->ref); t->w = t->at = NULL; t->v = NULL; t->ref = NULL; t->n = t->nv = t->nr = 0; t->state = t->hot = t->div = t->lit = 0;
}
// Dividing a big piece takes a DS up to a third of a picture: the work stops when its share of this picture is used up, and goes on in the next one.
// While it runs the piece keeps the light it has (`own`: its true colours, for its list holds lit ones): without that every wall fell back to one flat light when James came near it.
static struct { int c, b, idle; bool div; u32 *at; u16 *own; } s_job = { -1, 0, 0, false, NULL, NULL };
static void job_end(void) { free(s_job.at); free(s_job.own); s_job.at = NULL; s_job.own = NULL; s_job.c = -1; s_job.idle = 0; }
// memory is wanted for something that must come (a figure): the light at the corners goes, every piece gets its own colours back; it is worked out again when there is room
void torch_rest(void) {
    if (!g_room.tc) return; job_end();
    for (u32 c = 0; c < g_room.h->chunk_count; c++) if (g_room.tc[c].v && g_room.clist[c]) { tfree(&g_room.tc[c], g_room.clist[c]); DC_FlushRange(g_room.clist[c], g_room.cwords[c] * 4); }
    if (!big_ram()) { free(s_w); s_w = NULL; }                   // the work area, 300 KB in one piece: back when 500 KB more are free
}
void torch_free(int c) {
    if (c < 0 || c == s_job.c) job_end();
    if (!g_room.tc) return;
    if (c >= 0) { tfree(&g_room.tc[c], NULL); return; }
    for (u32 i = 0; i < g_room.h->chunk_count; i++) tfree(&g_room.tc[i], NULL);
    free(g_room.tc); g_room.tc = NULL; if (!big_ram()) { free(s_w); s_w = NULL; }
}
ARM_CODE ITCM_CODE __attribute__((noinline)) static bool vreg(const TV *v, u32 off) {                      // the corner whose colour lies at this word of the list
    TWork *w = s_w; if (s_nr >= VR_MAX || off > 65535) return false;
    u32 h = ((u16)v->x * 73856093u ^ (u16)v->y * 19349663u ^ (u16)v->z * 83492791u ^ v->n * 2654435761u ^ v->c) ; h = (h ^ h >> 15) & 8191; int i;
    while ((i = w->hash[h]) != 0xffff) { const VU *o = &w->v[i]; if (o->x == v->x && o->y == v->y && o->z == v->z && o->n == v->n && o->c == v->c) break; h = (h + 1) & 8191; }
    if (i == 0xffff) { if (s_nv >= VU_MAX) return false; i = s_nv++; w->hash[h] = i; w->v[i] = (VU){ v->x, v->y, v->z, v->c, v->n, 0, v->c }; w->head[i] = 0xffff; }
    w->v[i].refs++; w->off[s_nr] = off; w->next[s_nr] = w->head[i]; w->head[i] = s_nr++; return true;
}
static bool to_begin(int prim) { if (s_on + 2 > TO_MAX) return false; s_w->to[s_on++] = 0x40; s_w->to[s_on++] = prim; return true; }
ARM_CODE ITCM_CODE __attribute__((noinline)) static bool to_v(const TV *v) {
    if (s_on + 6 > TO_MAX || !vreg(v, s_on + 1)) return false;
    u32 *o = s_w->to + s_on; o[0] = 0x23222131; o[1] = (u32)v->c << 16; o[2] = v->n; o[3] = (u16)v->s | (u32)(u16)v->t << 16; o[4] = (u16)v->x | (u32)(u16)v->y << 16; o[5] = (u16)v->z; s_on += 6; return true;
}
static inline int n10(u32 n, int k) { return (s32)(n << (22 - 10 * k)) >> 22; }
static void tmid(TV *o, const TV *a, const TV *b) {           // the same point from both sides of an edge
    o->x = (a->x + b->x) >> 1; o->y = (a->y + b->y) >> 1; o->z = (a->z + b->z) >> 1; o->s = (a->s + b->s) >> 1; o->t = (a->t + b->t) >> 1;
    o->c = ((a->c & 0x7bde) >> 1) + ((b->c & 0x7bde) >> 1) + (a->c & b->c & 0x0421); o->n = ((n10(a->n, 0) + n10(b->n, 0)) >> 1 & 1023) | ((n10(a->n, 1) + n10(b->n, 1)) >> 1 & 1023) << 10 | ((n10(a->n, 2) + n10(b->n, 2)) >> 1 & 1023) << 20;
}
// An edge is halved until its pieces are under 1.25 m. Only the edge itself decides, so two polygons that share it are always divided at the same points: no cracks, no jumps in the light.
static int elen(const TV *a, const TV *b) { int sh = s_shift - 6, x = (a->x - b->x) >> sh, y = (a->y - b->y) >> sh, z = (a->z - b->z) >> sh; return x * x + y * y + z * z; }
#define EMAX (80 * 80)
static bool ttri(const TV *a, const TV *b, const TV *c, int deep) {
    int ab = elen(a, b), bc = elen(b, c), ca = elen(c, a); TV m;
    if (deep > 9 || (ab <= EMAX && bc <= EMAX && ca <= EMAX)) return to_begin(0) && to_v(a) && to_v(b) && to_v(c);
    if (ab >= bc && ab >= ca) { tmid(&m, a, b); return ttri(a, &m, c, deep + 1) && ttri(&m, b, c, deep + 1); }
    if (bc >= ca) { tmid(&m, b, c); return ttri(a, b, &m, deep + 1) && ttri(a, &m, c, deep + 1); }
    tmid(&m, c, a); return ttri(a, b, &m, deep + 1) && ttri(&m, b, c, deep + 1);
}
static bool tquad(const TV *a, const TV *b, const TV *c, const TV *d) {
    int ab = elen(a, b), bc = elen(b, c), cd = elen(c, d), da = elen(d, a); TV m, n;
    if (ab <= EMAX && bc <= EMAX && cd <= EMAX && da <= EMAX) return to_begin(1) && to_v(a) && to_v(b) && to_v(c) && to_v(d);
    bool u = ab > EMAX && cd > EMAX, v = bc > EMAX && da > EMAX;
    if (u && (!v || ab + cd >= bc + da)) { tmid(&m, a, b); tmid(&n, c, d); return tquad(a, &m, &n, d) && tquad(&m, b, c, &n); }
    if (v) { tmid(&m, b, c); tmid(&n, d, a); return tquad(a, b, &m, &n) && tquad(&n, &m, c, d); }
    return ttri(a, b, c, 0) && ttri(a, c, d, 0);
}
static bool trun(int prim, int n) {                           // the corners of one BEGIN
    TV *v = s_w->tv; bool big = false;
    if (prim == 0) for (int i = 0; i + 2 < n && !big; i += 3) big = elen(v + i, v + i + 1) > EMAX || elen(v + i + 1, v + i + 2) > EMAX || elen(v + i + 2, v + i) > EMAX;
    else if (prim == 1) for (int i = 0; i + 3 < n && !big; i += 4) big = elen(v + i, v + i + 1) > EMAX || elen(v + i + 1, v + i + 2) > EMAX || elen(v + i + 2, v + i + 3) > EMAX || elen(v + i + 3, v + i) > EMAX;
    else for (int i = 0; i + 2 < n && !big; i++) big = elen(v + i, v + i + 1) > EMAX || elen(v + i, v + i + 2) > EMAX;
    if (!big) { if (!to_begin(prim)) return false; for (int i = 0; i < n; i++) if (!to_v(v + i)) return false; return true; }
    if (prim == 0) { for (int i = 0; i + 2 < n; i += 3) if (!ttri(v + i, v + i + 1, v + i + 2, 0)) return false; }
    else if (prim == 1) { for (int i = 0; i + 3 < n; i += 4) if (!tquad(v + i, v + i + 1, v + i + 2, v + i + 3)) return false; }
    else if (prim == 2) { for (int i = 0; i + 2 < n; i++) if (!(i & 1 ? ttri(v + i + 1, v + i, v + i + 2, 0) : ttri(v + i, v + i + 1, v + i + 2, 0))) return false; }
    else for (int i = 0; i + 3 < n; i += 2) if (!tquad(v + i, v + i + 1, v + i + 3, v + i + 2)) return false;
    return true;
}
static bool s_tessFull;                                              // no memory at this moment: the piece asks again later (it is not one that cannot be lit)
static int tess(int c, bool div, int lines) {                           // the corners of a chunk; div: with a copy of its list where the big polygons are divided
    Room *r = &g_room; struct TChunk *t = &r->tc[c]; const HdkChunk *ch = &r->chunk[c];
    if (!s_w) {      // one piece: the hash and six tables behind it (a DS takes it only where the light is used, torch_free)
        if (!big_ram()) { TV_MAX = 1400; TO_MAX = 24000; VU_MAX = 6000; VR_MAX = 16000; TESS_ALL = 640 << 10; }
        u32 z = sizeof *s_w + TV_MAX * sizeof(TV) + TO_MAX * 4 + VU_MAX * (sizeof(VU) + 2) + VR_MAX * 4; static int no; if (!big_ram() && ((no && g_vbl - no < 600) || heap_free() < (int)z + (500 << 10))) { s_tessFull = true; return false; }      // (each try takes the memory of the room made ready)
        no = 0; if (!(s_w = malloc(z))) { no = g_vbl | 1; s_tessFull = true; return false; }
        s_w->to = (u32 *)(s_w + 1); s_w->v = (VU *)(s_w->to + TO_MAX); s_w->tv = (TV *)(s_w->v + VU_MAX); s_w->head = (u16 *)(s_w->tv + TV_MAX); s_w->next = s_w->head + VU_MAX; s_w->off = s_w->next + VR_MAX;
    }
    if (s_job.c != c || s_job.div != div) {
        job_end(); if (div && !(s_job.at = malloc((ch->batch_count + 1) * 4))) { s_tessFull = true; return false; }
        if (t->v && !t->w) { if (!(s_job.own = malloc(r->cwords[c] * 2))) { job_end(); s_tessFull = true; return false; } const u16 *o = t->ref; for (u32 i = 0; i < t->nv; i++) for (int k = t->v[i].refs; k--; ) s_job.own[*o++] = t->v[i].c; }
        s_job.c = c; s_job.b = 0; s_job.div = div; s_on = s_nv = s_nr = 0; memset(s_w->hash, 0xff, sizeof s_w->hash);
    }
    s_job.idle = 0; u32 *at = s_job.at; bool ok = true; const int t0 = g_vbl * 263 + vline();
    for (int b = s_job.b; b < ch->batch_count && ok; b++) {
        if (b > s_job.b && g_vbl * 263 + vline() - t0 >= lines) { s_job.b = b; return 2; }      // (at least one batch a picture)
        const HdkBatch *bt = &r->batch[ch->batch_first + b]; const u32 *l0 = r->clist[c], *w = l0 + (bt->list_word - r->cfirst[c]), *e = w + bt->list_words; if (div) at[b] = s_on; int prim = 0, n = 0; TV v = { 0 };
        while (w < e && ok) {
            u32 q = *w++;
            if ((q & 0xffffff) != 0x222131) {
                if (!div) { w += vt_count_skip(q); continue; }
                for (; q && ok; q >>= 8) { int k = q & 255; if (k == 0x40) { if (n) ok = trun(prim, n); n = 0; prim = *w++ & 3; } else if (k) { int m = vt_count_skip(k); if (s_on + 1 + m > TO_MAX) { ok = false; break; } s_w->to[s_on++] = k; while (m--) s_w->to[s_on++] = *w++; } }
                continue;
            }
            u32 p = w[3], off = w - l0; v.c = s_job.own ? s_job.own[off] : w[0] >> 16; v.n = w[1] & 0x3fffffff; v.s = (s16)w[2]; v.t = (s32)w[2] >> 16; w += 4;
            switch (q >> 24) {
                case 0x23: v.x = (s16)p; v.y = (s32)p >> 16; v.z = (s16)*w++; break;
                case 0x25: v.x = (s16)p; v.y = (s32)p >> 16; break;
                case 0x26: v.x = (s16)p; v.z = (s32)p >> 16; break;
                case 0x27: v.y = (s16)p; v.z = (s32)p >> 16; break;
                case 0x28: v.x += n10(p, 0); v.y += n10(p, 1); v.z += n10(p, 2); break;
            }
            if (!div) { ok = vreg(&v, off); continue; }
            if (n >= TV_MAX) { ok = false; break; }
            s_w->tv[n++] = v;
        }
        if (n && ok) ok = trun(prim, n);
    }
    if (ok && s_job.b < ch->batch_count && g_vbl * 263 + vline() - t0 >= lines) { s_job.b = ch->batch_count; return 2; }
    s_job.at = NULL; free(s_job.own); s_job.own = NULL; s_job.c = -1;      // `at` is ours now
    if (div) at[ch->batch_count] = s_on;
    if (!ok || !s_nv) { free(at); return false; }
    if (div && !big_ram() && s_on > 11000 && s_tessBytes + s_on * 4 + s_nv * sizeof(VU) + s_nr * 2 > TESS_ALL / 2) { free(at); return false; }      // a very big piece only where the room is simple (the wall with the writing, ap42): elsewhere it took the light of three others
    if (s_tessBytes + s_on * 4 + s_nv * sizeof(VU) + s_nr * 2 > TESS_ALL) { free(at); s_tessFull = true; return false; }       // no room now: later, when another piece has gone
    u32 *w = div ? malloc(s_on * 4) : NULL; VU *v = malloc(s_nv * sizeof *v); u16 *ref = malloc(s_nr * 2); if ((div && !w) || !v || !ref) { free(w); free(v); free(ref); free(at); s_tessFull = true; return false; }
    if (div) memcpy(w, s_w->to, s_on * 4);
    memcpy(v, s_w->v, s_nv * sizeof *v); u16 *o = ref; for (int i = 0; i < s_nv; i++) for (int k = s_w->head[i]; k != 0xffff; k = s_w->next[k]) *o++ = s_w->off[k];
    if (t->v) { u8 hot = t->hot; tfree(t, r->clist[c]); DC_FlushRange(r->clist[c], r->cwords[c] * 4); t->hot = hot; }
    t->w = w; t->at = at; t->v = v; t->ref = ref; t->n = s_on; t->nv = s_nv; t->nr = s_nr; t->div = div; t->state = 0; s_tessBytes += tsize(t); return true;
}
static bool vt_beam(const HdkChunk *ch) {                      // is any of it inside the cone (45 degrees and a little)?
    int cx = (ch->c[0] * 4096 / 100) - s_tx, cy = (ch->c[1] * 4096 / 100) - s_ty, cz = (ch->c[2] * 4096 / 100) - s_tz, rad = ch->radius * 4096 / 100;
    int len = (int)sqrt64((s64)cx * cx + (s64)cy * cy + (s64)cz * cz) + 1; if (rad >= len) return true;
    int along = (int)(((s64)cx * s_dx + (s64)cy * s_dy + (s64)cz * s_dz) >> 12), side = (int)sqrt64((s64)len * len - (s64)along * along); return side - along < rad * 3 / 2 + 1024;
}
static int vt_reach(const HdkChunk *ch) {                      // metres (fx) from the lamp to the edge of a chunk
    int cx = (ch->c[0] * 4096 / 100) - s_tx, cy = (ch->c[1] * 4096 / 100) - s_ty, cz = (ch->c[2] * 4096 / 100) - s_tz; return (int)sqrt64((s64)cx * cx + (s64)cy * cy + (s64)cz * cz) - ch->radius * 4096 / 100;
}

ARM_CODE ITCM_CODE __attribute__((noinline)) static void light_batch(u32 *words, const HdkBatch *b, bool flash) {
    u32 *w = words + 2;
    const u16 *base = g_room.base + BATCH_VTX(b);
    const u32 *nrm = g_room.nrm + BATCH_VTX(b);
    int n = BATCH_VERTS(b);
    int amb = s_amb, R2 = s_R2, sp2 = s_sp2;
    (void)amb;
    for (int k = 0; k < n; k++, w += 5) {
        int T = 0;                                     // torch light, added (0..~300)
        if (flash) {
            u32 xy = w[3];
            int a = (s16)(xy & 0xFFFF) - s_lx, bb = (s16)(xy >> 16) - s_ly, c = (s16)(w[4] & 0xFFFF) - s_lz;
            if (a > 16000) a = 16000; else if (a < -16000) a = -16000;
            if (bb > 16000) bb = 16000; else if (bb < -16000) bb = -16000;
            if (c > 16000) c = 16000; else if (c < -16000) c = -16000;
            int d2 = a * a + bb * bb + c * c;
            u32 nw = nrm[k];
            int ndot = ((s8)(nw & 255) * a + (s8)((nw >> 8) & 255) * bb + (s8)((nw >> 16) & 255) * c) >> 7;
            if (ndot < 0 && d2 < R2 && d2 >= 256) {   // the surface faces the torch
                int e0 = 31 - __builtin_clz(d2);
                int lam = (int)(((u64)(u32)(ndot * ndot) * s_recip[(d2 >> (e0 - 8)) - 256]) >> (e0 + 8));   // cos^2 incidence, 0..256
                int fall = (int)(((u64)(u32)(R2 - d2) * s_kR) >> 32);     // 0..256
                fall = fall * fall >> 8;
                if (d2 < sp2) T += (int)(((u64)(u32)(sp2 - d2) * s_kS) >> 32);
                int dot = (a * s_dx + bb * s_dy + c * s_dz) >> 12;
                if (dot > 0 && d2 >= 256) {
                    int e = 31 - __builtin_clz(d2);
                    int m = d2 >> (e - 8);
                    int cos2 = (int)(((u64)(u32)(dot * dot) * s_recip[m - 256]) >> (e + 8));
                    int cone = ((cos2 - 160) * 936) >> 8;
                    if (cone > 0) {
                        if (cone > 256) cone = 256;
                        T += (cone * fall >> 8) * 300 >> 8;
                    }
                }
                T = T * (lam > 256 ? 256 : lam) >> 8;
            }
        }
        u16 bc = base[k];
        // pre-lit colour scaled by the room ambient, plus a white torch (the texture tints it in hardware)
        int t = T * 31 >> 8;
        int r = (((bc & 31) * amb) >> 7) + t, g = ((((bc >> 5) & 31) * amb) >> 7) + t,
            bl = ((((bc >> 10) & 31) * amb) >> 7) + t;
        if (r > 31) r = 31;
        if (g > 31) g = 31;
        if (bl > 31) bl = 31;
        w[1] = r | (g << 5) | (bl << 10);
    }
}

// A list is only started here: the CPU looks for the next piece while it goes out. Nothing else may be sent to the 3D hardware before gx_sync().
static inline void gx_sync(void) { while (DMA_CR(0) & DMA_BUSY) {} }
static inline void call_list(const u32 *list, u32 words) {
    gx_sync();
    DMA_SRC(0) = (u32)list;
    DMA_DEST(0) = 0x4000400;
    DMA_CR(0) = DMA_FIFO | words;
}

// ---- player figure (original, simple boxes) ----------------------------------------
static void box(fx x0, fx y0, fx z0, fx x1, fx y1, fx z1, int r, int g, int b) {
    glBegin(GL_QUADS);
    glColor3b(r, g, b);
    glVertex3v16(x0, y1, z0); glVertex3v16(x1, y1, z0); glVertex3v16(x1, y1, z1); glVertex3v16(x0, y1, z1);
    glColor3b(r * 3 / 4, g * 3 / 4, b * 3 / 4);
    glVertex3v16(x0, y0, z1); glVertex3v16(x1, y0, z1); glVertex3v16(x1, y1, z1); glVertex3v16(x0, y1, z1);
    glVertex3v16(x1, y0, z0); glVertex3v16(x0, y0, z0); glVertex3v16(x0, y1, z0); glVertex3v16(x1, y1, z0);
    glColor3b(r / 2, g / 2, b / 2);
    glVertex3v16(x0, y0, z0); glVertex3v16(x0, y0, z1); glVertex3v16(x0, y1, z1); glVertex3v16(x0, y1, z0);
    glVertex3v16(x1, y0, z1); glVertex3v16(x1, y0, z0); glVertex3v16(x1, y1, z0); glVertex3v16(x1, y1, z1);
    glEnd();
}

// Jointed mannequin: hips/shoulders swing with the distance walked (own simple walk cycle, no game data).
static void limb(fx px, fx py, int ang, fx x0, fx y0, fx z0, fx x1, fx y1, fx z1, int r, int g, int b) {
    glPushMatrix();
    glTranslatef32(px, py, 0);
    glRotateXi(ang);                  // swing about the joint (x axis)
    box(x0, y0 - py, z0, x1, y1 - py, z1, r, g, b);
    glPopMatrix(1);
}

// ---- drop shadows: the original flattens every figure's legs and body onto the floor under it, soft towards 1.4 m (3DS port, shadow.c,
// shadow_begin_drop). Here one soft dark patch a figure, as Resident Evil DS and LEGO do it: one polygon, laid on the floor at its four corners.
static int s_shTex;
void shadow_init(void) {
    static u8 px[32 * 32]; static const u16 black[8] = { 0 };
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
        int dx = 2 * x - 31, dy = 2 * y - 31, r = dx * dx + dy * dy, a = r >= 961 ? 0 : (961 - r) * 40 / 961; px[y * 32 + x] = (a > 31 ? 31 : a) << 3;
    }
    DC_FlushRange(px, sizeof px); if (!glGenTextures(1, &s_shTex)) return;
    glBindTexture(GL_TEXTURE_2D, s_shTex);
    if (!glTexImage2D(0, 0, GL_RGB8_A5, 32, 32, 0, TEXGEN_OFF, px) || !glColorTableEXT(0, 0, 8, 0, 0, black)) { glDeleteTextures(1, &s_shTex); s_shTex = 0; }
    glBindTexture(GL_TEXTURE_2D, 0);
}
void shadow_blob(fx x, fx y, fx z, int angle, int wide, int deep, int alpha) {      // half sizes in cm; alpha 1-30
    static const s8 K[4][2] = { { -1, -1 }, { -1, 1 }, { 1, 1 }, { 1, -1 } }; fx f, d2 = 0;
    if (!s_shTex || !walk_floor(x, z, y + FX(.4), &f) || y - f > FX(1)) return;       // in the air: none
    { fx dx = (x - g_e.ex) >> 6, dz = (z - g_e.ez) >> 6; d2 = dx * dx + dz * dz; } if (d2 > (FX(18) >> 6) * (FX(18) >> 6)) return;
    if (y > f) alpha -= alpha * (y - f) / FX(1); if (alpha < 2) return;
    int sn = isin(angle), cs = icos(angle);
    glPushMatrix(); glTranslatef32(x, f + FX(.03), z);
    glBindTexture(GL_TEXTURE_2D, s_shTex); glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_FOG | POLY_ID(41)); glColor3b(255, 255, 255);
    glBegin(GL_QUADS);
    for (int i = 0; i < 4; i++) {
        int a = K[i][0] * wide * 4096 / 100, b = K[i][1] * deep * 4096 / 100; fx X = (a * cs - b * sn) >> 12, Z = (a * sn + b * cs) >> 12, g;
        if (!walk_floor(x + X, z + Z, f + FX(.3), &g) || abs(g - f) > FX(.3)) g = f;
        glTexCoord2t16(K[i][0] > 0 ? 32 << 4 : 0, K[i][1] > 0 ? 32 << 4 : 0); glVertex3v16(X, g - f, Z);
    }
    glEnd(); glPopMatrix(1);
}
void enemy_shadows(void);

static void draw_npc(void) {
    if (!g_npcOn) return;
    actor_slot(1);
    extern char g_npcRoom[24];                             // she belongs to that room: the girl of the graveyard stood at the same numbers in every street (AKIRA 2026-12-27)
    if (strcmp(g_npcRoom, g_room.name)) { g_npcOn = false; actor_free(); actor_slot(0); return; }
    if (actor_ready()) {
        static int t60; t60 += VBL_PER_FRAME;
        fx nx = g_npcPos[0] * 4096 / 100, nz = g_npcPos[2] * 4096 / 100, ny = g_npcPos[1] * 4096 / 100, fy;
        if (walk_floor(nx, nz, g_e.pl.y + FX(2), &fy)) ny = fy;       // stand on the floor under the spot
        actor_fine(true); u32 lit = actor_lit(nx, ny, nz, false); glPushMatrix();
        glTranslatef32(nx, ny, nz);
        glRotateYi(-(g_npcPos[3] * 32768 / 360));
        glBindTexture(GL_TEXTURE_2D, 0); 
        glPolyFmt(POLY_ALPHA(31) | actor_cull() | POLY_FOG | lit);
        actor_draw(0, t60);
        glPopMatrix(1);
    }
    actor_slot(0);
}

extern fx g_lampPos[3]; extern int g_lampDir[3], g_lampAt; extern volatile int g_vbl; void lamp_body(void);
static void draw_player(void) {
    static fx lx, lz; static int phase, swing;
    fx dx = g_e.pl.x - lx, dz = g_e.pl.z - lz; lx = g_e.pl.x; lz = g_e.pl.z;
    int moved = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);          // 4.12 metres this frame
    if (moved > 8 && moved < 6000) { phase += moved * 6; swing += (DEG(28) - swing) / 4; }
    else swing -= swing / 4;                                         // ease back to standing
    int sw = (isin(phase) * swing) >> 12;                            // isin: 4.12 -> angle units
    actor_fine(true); if (g_starve && actor_has_mid()) actor_mid(true);       // a crowded fight: his lighter mesh, same skin
    u32 lit = actor_lit(g_e.pl.x, g_e.pl.y, g_e.pl.z, true);
    glPushMatrix();
    glTranslatef32(g_e.pl.x, g_e.pl.y, g_e.pl.z);
    glRotateYi(-g_e.pl.angle);        // front of the figure is -z
    glBindTexture(GL_TEXTURE_2D, 0);
#ifdef HDK_JID                                           // test: James has his own polygon ID, so the meter can count his pixels (tools/check/cam_farm.py)
    lit |= POLY_ID(62);
#endif
    glPolyFmt(POLY_ALPHA(31) | actor_cull() | POLY_FOG | lit);
    if (actor_ready()) {              // converted actor from nitro:/actor/player.hka
        // His steps follow the way he really goes: one loop of the clip is so many metres (the original's speeds and clip rates, 3DS port move.c; checked with
        // tools/check/strides.py), so the foot on the ground stands still. Backwards and turning on the spot have clips of their own, as in the original.
        static int cIdle = -1, cWalk, cRun, cBack, cL, cR, ph, rnd, la, still, st; static bool mar;
        if (cIdle < 0 || mar != actor_is_maria()) {
            mar = actor_is_maria(); cIdle = actor_clip_by_name("idle"); cWalk = actor_clip_by_name("walk"); cRun = actor_clip_by_name("run");
            cBack = actor_clip_find("back"); cL = actor_clip_find("roundL"); cR = actor_clip_find("roundR"); if (cBack < 0) cBack = cWalk; if (cL < 0) cL = cR = cIdle;
        }
        int da = ((g_e.pl.angle - la) << 17) >> 17, fwd = (int)(((s64)dx * isin(g_e.pl.angle) - (s64)dz * icos(g_e.pl.angle)) >> 12); la = g_e.pl.angle;
        if (moved > 8 && moved < 6000) {
            int now = fwd < 0 ? 3 : g_e.running ? 2 : 1, way = fwd < 0 ? -fwd : fwd; still = 0; if ((now == 3) != (st == 3) || !st || st > 3) ph = 0; st = now;
            ph += (way << 16) / ((now == 1 ? 7152 : now == 2 ? 14990 : 5800) * (mar ? 4 : 5) / 5);            // 65536 = one loop
        } else if ((da > 40 || da < -40) && da < 3000 && da > -3000) { still = 0; int now = da < 0 ? 4 : 5; if (st != now) rnd = 0; st = now; rnd += (da < 0 ? -da : da) * 65536 / 10012; }
        else if (++still > 1) st = 0;
        int clip = st == 1 ? cWalk : st == 2 ? cRun : st == 3 ? cBack : st == 4 ? cL : st == 5 ? cR : cIdle, len = actor_clip_poses(clip);
        int t256 = st == 0 ? -1 : (int)(((st > 3 ? rnd : ph) & 65535) * len >> 8);
        int act = -1, at = 0;
#ifdef HDK_GAME
        if (!game_player_clip(&at, &act)) act = -1;                    // attack / hurt clip of the game layer
#endif
        if (act >= 0) actor_draw(act, at);
        else if (t256 < 0) actor_draw(cIdle, g_vbl);
        else actor_draw_at(clip, t256);
#ifdef HDK_GAME
        lamp_body();
        fx q[3]; int d[3];
        if (actor_lamp(q, d)) {                                        // the beam leaves the lamp on his chest and moves with it
            int ca = icos(g_e.pl.angle), sa = isin(g_e.pl.angle);
            g_lampPos[0] = g_e.pl.x + ((q[0] * ca - q[2] * sa) >> 12); g_lampPos[1] = g_e.pl.y + q[1]; g_lampPos[2] = g_e.pl.z + ((q[0] * sa + q[2] * ca) >> 12);
            g_lampDir[0] = (d[0] * ca - d[2] * sa) >> 12; g_lampDir[1] = d[1]; g_lampDir[2] = (d[0] * sa + d[2] * ca) >> 12; g_lampAt = g_vbl;
        }
#endif
        glPopMatrix(1);
        if (mirror_push(g_e.pl.x, g_e.pl.y, g_e.pl.z)) {              // James in the glass
            actor_fine(true); actor_mid(actor_has_mid()); glTranslatef32(g_e.pl.x, g_e.pl.y, g_e.pl.z); glRotateYi(-g_e.pl.angle);
            glBindTexture(GL_TEXTURE_2D, 0); glPolyFmt(POLY_ALPHA(31) | mirror_cull() | POLY_FOG | lit);
            if (act >= 0) actor_draw(act, at); else if (t256 < 0) actor_draw(cIdle, g_vbl); else actor_draw_at(clip, t256);
            glPopMatrix(1);
        }
        return;
    }
    // units: v16 4.12, so 4096 = 1 m
    limb(0, 3500, sw,  -1100, 0, -500, -150, 3500, 500, 60, 60, 70);      // left leg (hip pivot)
    limb(0, 3500, -sw,  150, 0, -500, 1100, 3500, 500, 60, 60, 70);       // right leg
    box(-1300, 3500, -700, 1300, 6200, 700, 150, 120, 40);                // jacket
    limb(0, 6100, -sw, -1900, 3700, -350, -1300, 6100, 350, 150, 120, 40); // left arm (shoulder pivot)
    limb(0, 6100, sw,  1300, 3700, -350, 1900, 6100, 350, 150, 120, 40);   // right arm
    box(-700, 6200, -600, 700, 7300, 600, 200, 170, 150);                 // head
    box(-250, 6400, -1100, 250, 6800, -600, 250, 240, 200);               // lamp (front = -z)
    glPopMatrix(1);
}

// ---- backdrop: baked panorama on panels of a cylinder around the camera (no fog) ----
// Each panel = its own azimuth range and tan(pitch) range, the same texture width; drawn as quads
// of at most ~6 degrees so the flat quads follow the cylinder.
static void draw_backdrop(void) {
    HdkHeader *h = g_room.h;
    if (h->bd_tex < 0 || h->bd_tex >= g_room.ntex || !g_room.panel) return;
    const HdkTex *t = &g_room.tex[h->bd_tex];
    float R = s_far * 0.92f;                       // inside the far plane
    glPushMatrix();
    glTranslatef32(g_e.ex, g_e.ey, g_e.ez);
    fx sc = (fx)(R / 4.0f * 4096);                 // unit cylinder of radius 4 m (fits v16)
    glScalef32(sc, sc, sc);
    glBindTexture(GL_TEXTURE_2D, g_room.texName[h->bd_tex]);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(2));
    glColor3b(255, 255, 255);
    int n = h->bd_count, cw = t->w * 16 / n, vb = t->h * 16;
    glBegin(GL_QUADS);
    for (int p = 0; p < n; p++) {
        const HdkPanel *pn = &g_room.panel[p];
        int span = (u16)(pn->az1 - pn->az0);
        int ylo = pn->tlo * 4, yhi = pn->thi * 4;  // 4 m * tan, 4.12 units
        if (ylo < -32000) ylo = -32000;
        if (yhi > 32000) yhi = 32000;
        int k = span / DEG(6) + 1;
        for (int i = 0; i < k; i++) {
            int a0 = pn->az0 + span * i / k, a1 = pn->az0 + span * (i + 1) / k;
            s16 x0 = (s16)(isin(a0) * 4), z0 = (s16)(-icos(a0) * 4), x1 = (s16)(isin(a1) * 4), z1 = (s16)(-icos(a1) * 4);
            int u0 = p * cw + cw * i / k, u1 = p * cw + cw * (i + 1) / k;
            glTexCoord2t16(u0, 0);  glVertex3v16(x0, yhi, z0);
            glTexCoord2t16(u0, vb); glVertex3v16(x0, ylo, z0);
            glTexCoord2t16(u1, vb); glVertex3v16(x1, ylo, z1);
            glTexCoord2t16(u1, 0);  glVertex3v16(x1, yhi, z1);
        }
    }
    glEnd();
    glPopMatrix(1);
}

float render_far(void) { return s_far; }
static float s_open = 1;
float render_open(void) { return s_open; }      // the finished picture before: how far the street was drawn, as a part of the way to the end of the fog (under 1: the fog closes in)
bool render_torch_at(fx x, fx y, fx z, int rad_cm) {      // sets light 0 for a thing standing there; false: no torch
    if (!s_hwTorch) return false;
    HdkChunk c = { { (s16)(x * 100 / 4096), (s16)(y * 100 / 4096), (s16)(z * 100 / 4096) }, rad_cm, 0, 0, 0, 0 };
    hw_torch_chunk(&c); return true;
}

// ---- frame ---------------------------------------------------------------------
typedef struct { int i; int d;  bool x; u8 p, q; bool g; } Vis;   // q, p: how many of its solid / cut-out (leaves) batches are drawn
static Vis s_vis[512];
static int cmp_vis(const void *a, const void *b) { if (((const Vis *)a)->x != ((const Vis *)b)->x) return ((const Vis *)a)->x - ((const Vis *)b)->x; return ((const Vis *)a)->d - ((const Vis *)b)->d; }

// parts of a room the story switches (HdkMat.pad = map number << 8 | variant, 0 = always there)
#ifdef HDK_GAME
extern u16 g_partMask[256];
static inline bool part_off(HdkBatch *b) { int p = g_room.mat[b->mat].pad; return p && !((g_partMask[p >> 8] >> ((p & 255) - 1)) & 1); }
#else
static inline bool part_off(HdkBatch *b) { return g_room.mat[b->mat].pad && (g_room.mat[b->mat].pad & 255) != 1; }
#endif
// (0x2000: tiny pieces of small objects, marked by tools/groundflag.py: they wait for the walls and the floor like the leaves do)
// Order when the frame is full (tools/groundflag.py measured it with the game's own cameras): 0x1000 = fills much of the picture for few triangles,
// taken with the walls even if its picture has holes; 0x2000 = little or nothing to see, taken last. Decals always go last (they lie on a surface).
static inline bool leafy(HdkBatch *b) { int t = g_room.mat[b->mat].tex, f = t >= 0 ? g_room.tex[t].flags & 3 : 0; if (f & 2) return true; if (b->tris & 0x1000) return false; return (b->tris & 0x2000) || f; }
static inline bool ground(HdkBatch *b) { int t = g_room.mat[b->mat].tex; return (b->tris & 0x4000) && !(t >= 0 && (g_room.tex[t].flags & 2)); }   // (many street pages also hold cut-out pieces: still ground)
// The answers of these for every batch, made once per room: each picture asks them several times for each piece
enum { C_GROUND = 1, C_LEAFY = 2, C_DECAL = 4, C_ONE = 8, C_PART = 16 };
static inline bool decal(HdkMat *m) { return m->tex >= 0 && (g_room.tex[m->tex].flags & 2); }      // stains, writing, wire: translucent sheet over the surfaces
static void classes(void) {
    u8 *c = g_room.litState; if (!c) return; c += g_room.h->batch_count;
    for (u32 i = 0; i < g_room.h->batch_count; i++) { HdkBatch *b = &g_room.batch[i]; HdkMat *m = &g_room.mat[b->mat]; c[i] = (ground(b) ? C_GROUND : 0) | (leafy(b) ? C_LEAFY : 0) | (decal(m) ? C_DECAL : 0) | (BATCH_ONESIDE(b) ? C_ONE : 0) | (m->pad ? C_PART : 0); }
}
static int s_fov; static bool s_bias;
static void project(bool bias) {                      // bias: the picture shrunk toward the eye by 1/512: same place on the screen, a hair nearer (8 mm at 4 m)
    if (bias == s_bias) return;
    s_bias = bias; glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspectivef32(s_fov, FX(256.0 / 192.0), (fx)(s_near * 4096), (fx)(s_far * 4096)); if (bias) glScalef32(4088, 4088, 4088); glMatrixMode(GL_MODELVIEW);
}

extern fx g_lampPos[3]; extern int g_lampDir[3], g_lampAt; extern volatile int g_vbl;
ARM_CODE void render_frame(void) {
    if (g_scriptBlank) {                 // cutscene without picture: no 3D work at all, plain black on the top screen
        glClearFogEnable(false); glClearColor(0, 0, 0, 31); glFlush(0); if (g_veil == 1) g_veil = 2; still_show();
        g_rs.hwPolys = 0; g_rs.hwVerts = 0;
#ifdef HDK_GAME
        fogsheet_tick(false, 0, 0, 0, 0, 0, 4096, 0);
#endif
        return;
    }
#ifdef HDK_GAME
    if (items_view_draw()) { fogsheet_tick(false, 0, 0, 0, 0, 0, 4096, 0); return; }        // the item screen
#endif
    HdkHeader *h = g_room.h;
    // Room camera: the camera can be far from the walker (telephoto shots), so fog start/end and
    // the far plane are pushed out by the camera-to-watch distance (in 0.5 m steps).
    if (g_env.on) {
        float jx = (g_e.pl.x - g_e.ex) / 4096.0f, jz = (g_e.pl.z - g_e.ez) / 4096.0f, jd = g_demoOn ? 3 : sqrtf(jx * jx + jz * jz);
        g_fogExtraCm = (int)(jd * 2) * 50;                                       // rooms stream around him: the camera's distance on top
        static float k = 1; static bool was; extern int g_demoFog; float st = g_demoOn && g_demoFog ? g_demoFog / g_env.end : 1, full = g_env.end * st, low = jd + 3; if (low > full) low = full;
        float want = s_cutDist < full ? (s_cutDist < low ? low : s_cutDist) / g_env.end : st;
        if (st > 1 || k > 1) k = want; else k = want < k ? (k - want > .05f ? k - .05f : want) : (want - k > .006f ? k + .006f : want);      // closes quickly to the first piece left out, opens slowly
        float dk = k - s_envK; if (!was || s_near != NEAR_F || s_far != full + .5f || dk > .012f || dk < -.012f) { s_near = NEAR_F; s_far = full + .5f; s_envK = k; make_env_fog(k); }
        was = true; s_fogExtraCm = -1;
    } else {
        int extra = 0;
        if (g_e.mode == CAM_ROOM) {
            float vx = (g_e.tx - g_e.ex) / 4096.0f, vy = (g_e.ty - g_e.ey) / 4096.0f, vz = (g_e.tz - g_e.ez) / 4096.0f;
            extra = ((int)(sqrtf(vx * vx + vy * vy + vz * vz) * 2.0f)) * 50;
        }
        float nearw = NEAR_F;
        if (g_e.mode == CAM_ROOM && !g_e.search && !g_demoOn && !g_e.camFree && g_room.road && g_e.road >= 0 && g_room.road[g_e.road].near)      // (a scene has its own camera: with the near limit of a far road its foreground was cut off, ob01)
            nearw = g_room.road[g_e.road].near * 0.1f;
        // over the polygon budget: the fog closes in to the first piece that had to be left out (quickly), and opens again slowly
        static float cap = 99, shown; float full = (h->fog_end_cm + extra) / 100.0f;
        float low = extra / 100.0f + 3.5f; if (low > full) low = full;     // never over James himself
        float want = s_cutDist < full ? (s_cutDist < low ? low : s_cutDist) : full;
        // a cut to a nearer or farther camera takes the limit along: left behind the camera's own distance, start > end turns the fog inside out
        if (s_fogExtraCm >= 0 && extra != s_fogExtraCm) cap += (extra - s_fogExtraCm) / 100.0f;
        if (cap < low) cap = low;
        if (cap > full) cap = full;
        cap = want < cap ? (cap - want > 0.6f ? cap - 0.6f : want) : (want - cap > 0.06f ? cap + 0.06f : want);
        float dc = cap - shown; if (dc < 0) dc = -dc;
        if (extra != s_fogExtraCm || nearw != s_near || dc > 0.15f) {
            shown = cap;
            s_near = nearw;
            s_fogExtraCm = g_fogExtraCm = extra;
            s_far = (h->fog_end_cm + extra) / 100.0f + 0.5f;
            {   // the part beyond James closes in, never the stretch between a far camera and him
                float ex = extra / 100.0f, own = full - ex;
                make_fog(ex + h->fog_start_cm / 100.0f * (own > 0.1f ? (cap - ex) / own : 1.0f), cap);
            }
        }
    }
    memset(&g_rs, 0, sizeof g_rs);
#ifdef HDK_HOLES
    glClearColor(31, 0, 31, 31);                   // test build: whatever nothing covers shows in magenta (tools/check/rooms_farm.py)
#else
    glClearColor(h->fog[0], h->fog[1], h->fog[2], 31);
    glClearFogEnable(true);                        // a see-through pixel gets fog only if what is behind it has fog too: fences, wires, road marks in front of the empty background
#endif
    if (g_e.fog) glEnable(GL_FOG); else glDisable(GL_FOG);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    int fov = g_e.fovy > DEG(10) ? g_e.fovy : DEG(60);
    s_fov = fov; s_bias = false;
    gluPerspectivef32(fov, FX(256.0 / 192.0), (fx)(s_near * 4096), (fx)(s_far * 4096));
    // frustum test factors from the field of view: |x| <= z*tx + r*sqrt(1+tx^2), same for y
    float tyf = (float)isin(fov / 2) / (float)icos(fov / 2), txf = tyf * (256.0f / 192.0f);
    fx kx = (fx)(txf * 4096), krx = (fx)(sqrtf(1 + txf * txf) * 4096);
    fx ky = (fx)(tyf * 4096), kry = (fx)(sqrtf(1 + tyf * tyf) * 4096);
    // room camera: only the chunks this camera road can see (computed by the converter)
    const u32 *mask = (g_e.mode == CAM_ROOM && !g_e.search && g_room.road && g_e.road >= 0 && !g_e.camFree && !g_demoOn)   // a scene has its own camera
                      ? g_room.mask + g_room.road[g_e.road].mask_word : NULL;
    if (mask) {                                    // a road whose walkers the converter hardly sampled (upper floors): its mask is not to be trusted
        static const u32 *seen; static bool thin;
        if (mask != seen) { seen = mask; u32 n = 0; for (u32 c = 0; c < h->chunk_count; c++) n += (mask[c >> 5] >> (c & 31)) & 1; thin = n * 4 < h->chunk_count; }
        if (thin) mask = NULL;
    }
#ifdef HDK_NOMASK
    mask = NULL;                                   // debug: draw every chunk in the view
#endif
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // view direction (unit, 4096)
    fx fxv = g_e.tx - g_e.ex, fyv = g_e.ty - g_e.ey, fzv = g_e.tz - g_e.ez;
    int fl = (int)sqrt64((s64)fxv * fxv + (s64)fyv * fyv + (s64)fzv * fzv);
    if (fl < 1) fl = 1;
    int dx = div64((s64)fxv * 4096, fl), dy = div64((s64)fyv * 4096, fl), dz = div64((s64)fzv * 4096, fl);
    // camera basis for the frustum test: right = f x up, up' = right x f (all *4096)
    int rx = -dz, rz = dx;                       // f x (0,1,0) = (-fz, 0, fx)
    { int rl = (int)sqrt64((s64)rx * rx + (s64)rz * rz); if (rl < 1) rl = 1; rx = rx * 4096 / rl; rz = rz * 4096 / rl; }
    int ux = (-rz * dy) >> 12, uy = (rz * dx - rx * dz) >> 12, uz = (rx * dy) >> 12;
    int ry = 0;
    if (g_demoOn && g_demoRoll) {                // tilted scene cameras: the up vector leans to the left by the roll (sh23ds demo.c)
        int c = icos(g_demoRoll), s = isin(g_demoRoll);
        int ax = (ux * c - rx * s) >> 12, ay = (uy * c) >> 12, az = (uz * c - rz * s) >> 12;
        rx = (rx * c + ux * s) >> 12; ry = (uy * s) >> 12; rz = (rz * c + uz * s) >> 12; ux = ax; uy = ay; uz = az;
        gluLookAtf32(g_e.ex, g_e.ey, g_e.ez, g_e.tx, g_e.ty, g_e.tz, ux, uy, uz);
    } else gluLookAtf32(g_e.ex, g_e.ey, g_e.ez, g_e.tx, g_e.ty, g_e.tz, 0, FX(1), 0);
    { int m[12] = { rx, ry, rz, ux, uy, uz, dx, dy, dz, fov }; memcpy(s_eye, m, sizeof m); }
#ifdef HDK_GAME
#ifndef HDK_HOLES
    extern bool g_demoClear;
    fogsheet_tick(!(g_demoOn && g_demoClear) && g_env.on && g_env.sheet && g_e.fog && !game_fading(), g_e.ex, g_e.ey, g_e.ez, dx, dy, dz, fov);
#endif
#endif
    int sh = h->pos_shift;
    int nvis = 0, culled = 0;
    fx far = (fx)(s_far * 4096);
    for (u32 c = 0; c < h->chunk_count && nvis < 512; c++) {
        bool extra = mask && !(mask[c >> 5] & (1u << (c & 31)));       // not in this road's mask: drawn last, only near, if the budget allows
        HdkChunk *ch = &g_room.chunk[c];
        fx cx = CM2FX(ch->c[0]) - g_e.ex, cy = CM2FX(ch->c[1]) - g_e.ey, cz = CM2FX(ch->c[2]) - g_e.ez;
        fx rad = CM2FX(ch->radius);
        fx zv = (fx)(((int64_t)cx * dx + (int64_t)cy * dy + (int64_t)cz * dz) >> 12);
        fx xv = (fx)(((int64_t)cx * rx + (int64_t)cy * ry + (int64_t)cz * rz) >> 12);
        fx yv = (fx)(((int64_t)cx * ux + (int64_t)cy * uy + (int64_t)cz * uz) >> 12);
        bool in = zv > -rad && zv - rad < far &&                       // near / fog distance
                  (xv < 0 ? -xv : xv) <= fmul(zv, kx) + fmul(rad, krx) &&
                  (yv < 0 ? -yv : yv) <= fmul(zv, ky) + fmul(rad, kry);
        if (!in) { culled++; continue; }
        int dist = (int)sqrt64((s64)cx * cx + (s64)cy * cy + (s64)cz * cz) - rad;   // nearest surface
        if (extra && dist > FX(6)) { culled++; continue; }
        if (g_demoOn && ch->tris <= 16) dist -= FX(1000);                  // scenes look far: cheap pieces (ground, big walls) before the detail
        s_vis[nvis].i = c; s_vis[nvis].d = dist; s_vis[nvis].x = extra;
        nvis++;
    }
    g_rs.frustumCut = culled;
    qsort(s_vis, nvis, sizeof(Vis), cmp_vis);

    // light setup (vertex units); relight only when something changed
    bool flash = g_e.light && figlight_dark() && !(g_demoOn && (!strncmp(g_demoName, "bowl_mae", 8) || !strcmp(g_demoName, "end_maria_a")));      // two scenes with it switched off (3DS port, after the Enhanced Edition)
    s_shift = sh;
    s_amb = h->ambient;
    int key[8] = { flash, 0, 0, 0, 0, 0, 0, s_amb };
    if (flash) {
        fx lx, ly, lz; int ddx, ddy, ddz;
        if (g_e.mode == CAM_FLY) { lx = g_e.ex; ly = g_e.ey; lz = g_e.ez; ddx = dx; ddy = dy; ddz = dz; }
        else if (g_vbl - g_lampAt < 12 && (g_demoOn || (abs(g_lampPos[0] - g_e.pl.x) < FX(1) && abs(g_lampPos[2] - g_e.pl.z) < FX(1) && abs(g_lampPos[1] - g_e.pl.y) < FX(2.2)))) { lx = g_lampPos[0]; ly = g_lampPos[1]; lz = g_lampPos[2]; ddx = g_lampDir[0]; ddy = g_lampDir[1]; ddz = g_lampDir[2]; }     // a scene: where his figure holds it
        else {
            ddx = isin(g_e.pl.angle); ddz = -icos(g_e.pl.angle); ddy = -600;
            lx = g_e.pl.x + fmul(ddx, FX(0.3)); ly = g_e.pl.y + FX(1.6); lz = g_e.pl.z + fmul(ddz, FX(0.3));
        }
        s_lx = lx >> (12 - sh); s_ly = ly >> (12 - sh); s_lz = lz >> (12 - sh);
        s_dx = ddx; s_dy = ddy; s_dz = ddz;
        int R = 12 << sh; s_R2 = R * R;
        int sp = (3 << sh) / 2; s_sp2 = sp * sp;
        s_kR = (u32)((256ULL << 32) / (u32)s_R2);
        s_kS = (u32)((64ULL << 32) / (u32)s_sp2);
        if (!s_recip[0]) for (int i = 0; i < 256; i++) s_recip[i] = (u16)((1 << 24) / (256 + i) - (i == 0));
        key[1] = s_lx >> (sh > 4 ? sh - 4 : 0); key[2] = s_ly >> (sh > 4 ? sh - 4 : 0); key[3] = s_lz >> (sh > 4 ? sh - 4 : 0);   // 1/16 m
        key[4] = ddx >> 7; key[5] = ddy >> 7; key[6] = ddz >> 7;                          // ~2 deg
    }
    if (memcmp(key, s_lastKey, sizeof key)) {
        memcpy(s_lastKey, key, sizeof key);
        if (++s_stamp == 0) s_stamp = 1;
    }

    // hardware torch (room flags bit 1, converter --hwlight): the lists carry emission + normals, the
    // DS evaluates light 0 per vertex; no CPU relighting. Fall-off and cone per chunk (light colour).
    bool hw = (h->flags & 2) != 0;
    s_hwTorch = hw && flash;
    if (s_hwTorch) {
        s_tx = s_lx << (12 - sh); s_ty = s_ly << (12 - sh); s_tz = s_lz << (12 - sh);   // fx12 world
        s_lastK = -1;
    }
#ifndef HDK_CHUNKTORCH
#ifdef HDK_DSCHUNK
    s_vtxTorch = hw && big_ram() && sh >= 6;
#else
    s_vtxTorch = hw && sh >= 6;
#endif
#endif

#ifndef HDK_OLDCUT
    // The view has jumped (another camera): the budget the last view had grown to may be far too much for this one, and what does not fit in the
    // polygon memory is simply missing from the picture. Start from what fits nearly everywhere and climb fast.
    { static fx q[3], f[3]; fx jump = abs(g_e.ex - q[0]) + abs(g_e.ey - q[1]) + abs(g_e.ez - q[2]); int turn = ((s64)dx * f[0] + (s64)dy * f[1] + (s64)dz * f[2]) >> 12;
      q[0] = g_e.ex; q[1] = g_e.ey; q[2] = g_e.ez; f[0] = dx; f[1] = dy; f[2] = dz;
      int start = g_demoOn ? BUDGET_CUT + 600 : BUDGET_CUT;
      if (s_newRoom) ;                                  // other numbers for the same place: no jump (whole walls were missing for one picture at every change of street piece)
      else if (jump > FX(.7) || turn < FX(.8)) { extern bool g_actorTight; g_actorTight = true; if (s_budget > start) s_budget = start; } }      // figures: without their hidden sides until it is known to fit
#endif
    // pick under the budget, nearest surface first: solid batches of every chunk, then the cut-out ones (leaves, fences) with what is left.
    // Dense leaf cards next to the camera used to take the whole budget and the ground behind them fell out (cd11, ca15).
    // The ground near the walker comes before everything (BATCH_GROUND, tools/groundflag.py): a tight budget may cost a far house, never the floor.
    const u8 *cls = g_room.litState + h->batch_count;
    int tris = 0, used = 0; const fx CUT = FX(99); fx cut = CUT; bool xcut = false;
    for (int v = 0; v < nvis; v++) {
        s_vis[v].g = false;
#ifdef HDK_NOGROUND
        continue;
#endif
        if (s_vis[v].x || (s_vis[v].d > FX(14) && !g_demoOn) || !g_room.clist[s_vis[v].i]) continue;
        HdkChunk *ch = &g_room.chunk[s_vis[v].i]; int n = 0;
        for (int b = 0; b < ch->batch_count; b++) { HdkBatch *bt = &g_room.batch[ch->batch_first + b]; int cl = cls[ch->batch_first + b]; if ((cl & C_GROUND) && !((cl & C_PART) && part_off(bt))) n += bt->tris & 0x0FFF; }
        if (n && tris + n <= SENDMAX * 3 / 4) { s_vis[v].g = true; tris += n; }
    }
    for (int v = 0; v < nvis; v++) {
        HdkChunk *ch = &g_room.chunk[s_vis[v].i];
        if (!g_room.clist[s_vis[v].i]) { g_room.streamMiss++; continue; }   // still streaming in
        fx dm = s_vis[v].d;
        if (s_vis[v].x && !xcut) { xcut = true; s_cutDist = cut / 4096.0f; cut = CUT; }        // the extra chunks have their own cut
        if (dm > cut + FX(0.5)) { g_rs.budgetCut++; if (s_vis[v].g) { s_vis[used] = s_vis[v]; s_vis[used].q = 0; s_vis[used++].p = 0; } continue; }
        int q = 0; bool full = false;
        for (int b = 0; b < ch->batch_count; b++) {         // a big piece may be taken in part (batches of up to 256 triangles)
            HdkBatch *bt = &g_room.batch[ch->batch_first + b];
            int cl = cls[ch->batch_first + b]; if ((cl & C_LEAFY) || ((cl & C_GROUND) && s_vis[v].g) || ((cl & C_PART) && part_off(bt))) continue;
            int n = bt->tris & 0x0FFF;
            if (tris + n > SENDMAX) { full = true; break; }
            tris += n; q++;
        }
        if (full) { g_rs.budgetCut++; if (dm < cut && !g_demoOn) cut = dm; if (!q && !s_vis[v].g) continue; }      // scenes: pass over it, smaller ones may still fit
        s_vis[used] = s_vis[v]; s_vis[used].q = q; s_vis[used++].p = 0;
    }
    if (!xcut) s_cutDist = cut / 4096.0f;
    for (int v = 0; v < used; v++) {
        HdkChunk *ch = &g_room.chunk[s_vis[v].i];
        for (int b = 0; b < ch->batch_count; b++) {
            HdkBatch *bt = &g_room.batch[ch->batch_first + b];
            int cl = cls[ch->batch_first + b]; if (!(cl & C_LEAFY) || ((cl & C_GROUND) && s_vis[v].g) || ((cl & C_PART) && part_off(bt))) continue;
            int n = bt->tris & 0x0FFF;
            if (tris + n > SENDMAX) { g_rs.budgetCut++; break; }
            tris += n; s_vis[v].p++;
        }
    }
    // relight: chunks within 5 m always (when stale), then the others round-robin up to the cap,
    // so nothing stays stale for long and the torch cost never takes the frame
    prof(4); int l0 = REG_VCOUNT;
    static int s_rr;
    for (int pass = 0; pass < (hw ? 0 : 2); pass++) {
        for (int k = 0; k < used; k++) {
            int v = pass == 0 ? k : (k + s_rr) % used;
            bool nearc = s_vis[v].d < FX(2.5);
            if (pass == 0 && g_rs.litVerts >= LIGHT_BUDGET * 2 / 3) break;     // near chunks: up to 2/3 of the cap
            if ((pass == 0) != nearc) continue;
            HdkChunk *ch = &g_room.chunk[s_vis[v].i];
            for (int b = 0; b < ch->batch_count; b++) {
                int bi = ch->batch_first + b;
                HdkBatch *bt = &g_room.batch[bi];
                if (g_room.litState[bi] == s_stamp) continue;
                if (g_rs.litVerts >= LIGHT_BUDGET) { s_rr = v; goto lit_done; }   // cap: the rest next frame
                u32 *wl = g_room.clist[s_vis[v].i] + (bt->list_word - g_room.cfirst[s_vis[v].i]);
                light_batch(wl, bt, flash); DC_FlushRange(wl, bt->list_words * 4);      // (a list from the card is flushed when it arrives: room.c)
                g_room.litState[bi] = s_stamp;
                g_rs.litVerts += BATCH_VERTS(bt);
            }
        }
    }
lit_done:
    if (s_vtxTorch) {
        Room *r = &g_room; if (!s_cook[75]) vt_tables(); if (!r->tc) r->tc = calloc(h->chunk_count, sizeof *r->tc);
        if (!r->tc) s_vtxTorch = false;
        // first what the beam touches or has just left, then the others in turn (they get only the weak spill): never more than about a fifth of the picture's time
        static int rr; int made = 0, spent = 0, last = REG_VCOUNT;
        // a full picture: fewer divided chunks (they cost polygons), and slowly more again when there is room
        const bool big = big_ram(); const fx DIVR = big ? FX(4.5) : FX(3); const int cap = big ? g_optFast ? 100 : 170 : g_workFree < 40 ? 40 : g_workFree > 240 ? 240 : g_workFree;
        static fx s_divR = FX(3); if (g_lastPolys > 1850 || s_lastVerts > 5700) { if (s_divR > 0) s_divR -= g_lastPolys >= 2040 || s_lastVerts >= 6130 ? FX(1.5) : FX(.25); } else if (g_lastPolys < 1500 && s_lastVerts < 4800 && s_divR < DIVR) s_divR += FX(.05);
        // Those that have waited longest go first: with a fixed order the same far pieces of a big room never got their turn and kept the light of
        // an older place of the lamp (bright and dark bands on the walls of the stair halls, AKIRA's DSi 2026-12-26).
        if (s_job.c >= 0 && ++s_job.idle > 4) job_end();      // its piece went out of the picture
        static int mem = 1 << 24, memAt; if (!big && !(memAt++ & 7)) mem = heap_free(); s_poor = mem < 420 << 10;
        static int raw = 0; if (!big && (memAt & 7) == 4) raw = heap_raw();      // (without what the next room has taken in advance)
        const bool roomy = raw > 700 << 10 && g_workFree > 120;               // memory and time left: the pieces beside the beam get their corners too, before he turns to them
             // (it goes through the whole heap: not every picture)
        static int full; if (full) full--;                    // no table room: not asked again in every picture
        for (int pass = 0; pass < 3 && s_vtxTorch; pass++) for (int k0 = 0; k0 < used; k0++) {
            int k = pass == 2 ? (k0 + rr) % used : k0, c = s_vis[k].i; const HdkChunk *ch = &r->chunk[c]; int far = vt_reach(ch); bool on = s_hwTorch && far < FX(12), hot = on && vt_beam(ch);
            struct TChunk *t = &r->tc[c]; if (!big && !hot && !(far < FX(7) && (t->v ? s_tessBytes < TESS_ALL * 5 / 6 && mem > 560 << 10 : roomy && s_tessBytes < TESS_ALL / 2)) && (!t->v || t->cold > (mem > 700 << 10 && s_tessBytes < TESS_ALL * 2 / 3 ? 60 : 6))) on = false; if (!pass && t->v && t->state != s_stamp && t->age < 255) t->age++;
            if ((hot || t->hot ? t->v && t->age < 2 : t->age < 10 ? 2 : 0) != pass) continue;
            t->cold = hot ? 0 : t->cold < 255 ? t->cold + 1 : 255;
            bool div = t->div ? far < s_divR + FX(1) && t->cold < 40 : hot && far < s_divR && t->no < 1;       // no: 1 = cannot be divided, 2 = not at all
            const bool other = t->v && on && div != t->div && (!div || t->no < 1) && !full;      // the finer or the plainer one is wanted
            if (t->v && !on) { if (s_job.c == c) job_end(); tfree(t, r->clist[c]); DC_FlushRange(r->clist[c], r->cwords[c] * 4); }
#ifdef HDK_EVLOG
            { extern u32 g_perf[]; if (hot && !t->v) { if (t->no > 1) g_perf[6]++; else if (mem < 420 << 10) g_perf[8]++; else g_perf[9]++; } }
#endif
            if (!on || t->no > 1) continue;
            if (!t->v || other) {
                bool wait = false; do {
                if (made >= 3 || (!big && made && spent > cap * 2 / 3) || mem < 420 << 10 || (s_job.c >= 0 && s_job.c != c)) { wait = true; break; }      // one at a time: the piece that was begun first
                if (s_job.c == c) div = s_job.div;
                int left = big ? 9999 : cap - spent < 25 ? 25 : cap - spent > 140 ? 140 : cap - spent; made++; s_tessFull = false;
                VT_T0 int got = tess(c, div, left); if (!got && s_tessFull && div && !t->v) got = tess(c, false, left); if (!got && s_tessFull) full = 30; VT_T1(10)
                { int now = REG_VCOUNT; spent += vsince(now, last); last = now; }
                if (got == 2) { made = 99; wait = true; break; }
                if (!big) mem = heap_free();
                if (!got) { if (!s_tessFull) t->no = div ? 1 : 2;
#ifdef HDK_EVLOG
                    { extern u32 g_perf[]; if (s_tessFull) g_perf[7]++; }
#endif
                    wait = true; }
                } while (0);
                if (wait && !t->v) continue;
            }
            if (t->state == s_stamp) continue;
            int now = REG_VCOUNT; spent += vsince(now, last); last = now;
            if ((big ? spent > cap && g_rs.litVerts > 600 : spent + (t->nv * 41 >> 10) > cap && g_rs.litVerts > 200) && (!big || t->state)) { if (pass == 2) { rr = k; break; } continue; }      // it keeps the light it had
            u32 *l = t->w ? t->w : r->clist[c]; VT_T0 vt_light(l, t->v, t->nv, t->ref); VT_T1(13) if (s_chHi) DC_FlushRange(s_chLo, (s_chHi - s_chLo + 1) * 4); if (!t->state && t->w) DC_FlushRange(l, t->n * 4); t->state = s_stamp; t->lit = 1; t->age = 0; t->hot = hot; g_rs.litVerts += t->nv;
        }
        g_vtSpent = spent + vsince(REG_VCOUNT, last);
    }
#ifdef HDK_VTDBG
    { extern int g_vtAge[4]; int w = 0, n = 0; for (int k = 0; k < used && g_room.tc; k++) { struct TChunk *t = &g_room.tc[s_vis[k].i]; if (t->v && t->age > w) w = t->age; n += t->v && t->age > 10; } g_vtAge[0]++; if (w > g_vtAge[1]) g_vtAge[1] = w; if (n) g_vtAge[2]++; g_vtAge[3] = n; }
    if (g_room.tc) {      // tests: the light written at every floor corner within 2 m of the lamp (chunk, state, place in cm, own colour, colour with light)
        extern s16 g_vtDump[]; int n = 0; for (int k = 0; k < used; k++) { int c = s_vis[k].i; struct TChunk *t = &g_room.tc[c]; if (!t->v) { if (n < 1190) { g_vtDump[n++] = c; g_vtDump[n++] = -1; g_vtDump[n++] = t->no; g_vtDump[n++] = vt_reach(&g_room.chunk[c]) >> 6; for (int z = 0; z < 4; z++) g_vtDump[n++] = 0; } continue; }
            const u32 *l = t->w ? t->w : g_room.clist[c]; const u16 *r = t->ref; for (u32 i = 0; i < t->nv; r += t->v[i++].refs) { const VU *v = &t->v[i]; int a = (v->x - s_lx) >> (s_shift - 6), b = (v->z - s_lz) >> (s_shift - 6); if (a * a + b * b > 128 * 128 || abs(n10(v->n, 1)) < 400 || v->y > s_ly || n > 1190) continue;
                g_vtDump[n++] = c; g_vtDump[n++] = (t->state == s_stamp) | t->hot << 1 | t->div << 2 | t->no << 3; g_vtDump[n++] = v->x * 100 >> s_shift; g_vtDump[n++] = v->y * 100 >> s_shift; g_vtDump[n++] = v->z * 100 >> s_shift; g_vtDump[n++] = v->c; g_vtDump[n++] = l[*r] >> 16; g_vtDump[n++] = n10(v->n, 1); } }
        g_vtDump[n] = -9; }
    { static int t; if (++t % 5 == 0 && g_room.tc) { int tc = 0, no = 0, lit = 0; for (u32 i = 0; i < h->chunk_count; i++) { tc += g_room.tc[i].w != NULL; no += g_room.tc[i].no; lit += g_room.tc[i].v != NULL; } char l[64]; snprintf(l, sizeof l, "T%d no%d lit%d v%d %luK l%d u%d/%lu   ", tc, no, lit, g_rs.litVerts, (unsigned long)(s_tessBytes >> 10), g_vtSpent, used, h->chunk_count); ui_touch_text(9, 0, l); } }
#endif
    g_rs.lightLines = vsince(REG_VCOUNT, l0);   // (wraps above 263: the cap keeps it far below)
    g_rs.visChunks = used;
    g_rs.drawTris = tris;

    prof(5); draw_backdrop();
    // characters first: when polygon RAM (2048) overflows it is the far room geometry that is dropped, never James
    if (g_demoOn) { extern void enemy_own_draw(void); demo_draw(); enemy_own_draw(); }      // a staged scene brings its own characters (James included)
    else {
        if (g_e.mode != CAM_FLY && !(g_e.mode == CAM_ROOM && g_e.search)) draw_player();
        draw_npc();
        enemy_draw();
        if (g_e.mode != CAM_FLY && !(g_e.mode == CAM_ROOM && g_e.search)
#ifdef HDK_GAME
            && !g_boat
#endif
            ) shadow_blob(g_e.pl.x, g_e.pl.y, g_e.pl.z, g_e.pl.angle, 36, 42, 26);
        enemy_shadows();
    }
    { extern bool g_actorTight; if (g_actorTight) { while (GFX_STATUS & (1 << 27)) {} s_figPolys = GFX_POLYGON_RAM_USAGE; } }
#ifdef HDK_EVLOG
#define STAGE(i) { while (GFX_STATUS & (1 << 27)) {} g_stage[i] = GFX_POLYGON_RAM_USAGE; }     // tests: who fills the polygon memory
#else
#define STAGE(i)
#endif
    STAGE(0) prof(6);
#ifdef HDK_GAME
    water_draw();                               // the lake (game layer)
    if (g_e.mode != CAM_FLY) { stagemdl_draw(); fx_draw(); }   // placed objects and pickups; blood, fire
#endif
    STAGE(1) prof(7);
    glPushMatrix();
    glScalef32(FX(1) << (12 - sh), FX(1) << (12 - sh), FX(1) << (12 - sh));
    // the original's grey fill along the view (0x50a7d0), there in dark rooms only: it keeps black walls readable on the small screen
    bool fill = (h->flags & 2) && figlight_dark();
    if (fill) { int fx1 = g_e.tx - g_e.ex, fy1 = g_e.ty - g_e.ey, fz1 = g_e.tz - g_e.ez, fl = (int)sqrt64((int64_t)fx1 * fx1 + (int64_t)fy1 * fy1 + (int64_t)fz1 * fz1) + 1;
        glLight(1, s_hwTorch ? RGB15(4, 4, 4) : RGB15(5, 5, 5), (int)((int64_t)fx1 * 511 / fl), (int)((int64_t)fy1 * 511 / fl), (int)((int64_t)fz1 * 511 / fl)); }
    int lastTex = -2, pend = 0; u32 lastFmt = ~0u;      // pend: triangles of the list that may still be on its way
    bool indoor = g_room.name[0] != 'c' && g_room.name[0] != 'o';
    bool stop = false; fx stopAt = CUT;
    // The order decides what is missing when the picture is full: the ground near him, solids up to 8 m, pieces with holes up to 8 m (a fence or a bush in
    // front counts more than a wall in the fog: garden of ma81), solids farther on, and last what is left (far leaves, pieces that hardly show).
    static const u8 PART[5] = { 0, 1, 2, 1, 2 };
    for (int pass = 0; pass < 5 && !stop; pass++)
    for (int v = 0; v < used && !stop; v++) {
#ifdef HDK_PASSDBG
        { static int lp = -1; if (v == 0) { gx_sync(); while (GFX_STATUS & (1 << 27)) {} if (pass == 0) lp = 0; g_passP[pass] = GFX_POLYGON_RAM_USAGE; } (void)lp; }
#endif
        const int part = PART[pass]; const bool far = s_vis[v].d > FX(8);
        if ((pass == 1 || pass == 2) ? far : pass == 3 ? !far : false) continue;
        int left = part == 2 ? s_vis[v].p : part == 1 ? s_vis[v].q : s_vis[v].g; if (!left) continue;
        HdkChunk *ch = &g_room.chunk[s_vis[v].i];
        const bool late = part && too_late();
        const bool vt = s_vtxTorch && g_room.tc && g_room.tc[s_vis[v].i].v && g_room.tc[s_vis[v].i].lit;      // its corners carry the light
        if (s_hwTorch && !vt) hw_torch_chunk(ch);
        for (int b = 0; b < ch->batch_count; b++) {
            HdkBatch *bt = &g_room.batch[ch->batch_first + b];
            const int cl = cls[ch->batch_first + b];
            if (part == 0) { if (!(cl & C_GROUND)) continue; }
            else if (!(cl & C_LEAFY) != (part != 2) || ((cl & C_GROUND) && s_vis[v].g)) continue;
            if ((cl & C_PART) && part_off(bt)) continue;
            if (part && left-- <= 0) break;
            if (part == 2) { const bool small = (bt->tris & 0x2000) && !(cl & C_DECAL); if (pass == 2 ? small : !far && !small) continue; }      // hardly shows: last
#ifdef LIVE
            if (part) {      // this one would not fit whole; a smaller one behind it may
                int need = (bt->tris & 0x0FFF) * ((cl & C_ONE) ? 7 : g_room.mat[bt->mat].flags & 1 || !g_e.cull ? 6 : 4) / 8; const struct TChunk *t = s_vtxTorch && g_room.tc ? &g_room.tc[s_vis[v].i] : NULL;
                if (t && t->w && bt->list_words) need = need * (int)(t->at[b + 1] - t->at[b]) / (int)bt->list_words;       // divided for the flashlight: more pieces
                if (GFX_POLYGON_RAM_USAGE + need + pend > 1800 || GFX_VERTEX_RAM_USAGE + 3 * pend > 5400) { gx_sync(); pend = 0; while (GFX_STATUS & (1 << 27)) {} }      // nearly full: count what is still in the queue too
                if (GFX_POLYGON_RAM_USAGE + need > 2030 && !full_up()) { g_rs.budgetCut++; continue; }
            }
            if (part && (late || full_up())) { stop = true; stopAt = pass < 4 ? s_vis[v].d : CUT; g_rs.budgetCut++;
#ifdef HDK_EVLOG
                { extern int g_stopWhy[5]; g_stopWhy[0] = GFX_POLYGON_RAM_USAGE; g_stopWhy[1] = GFX_VERTEX_RAM_USAGE; g_stopWhy[2] = now_line() - s_t0; g_stopWhy[3] = pass; g_stopWhy[4]++; }
#endif
                break; }
#endif
            HdkMat *m = &g_room.mat[bt->mat];
            if (m->tex < 0 && indoor) continue;  // untextured backing panels: after the reduction they poke through the walls
#ifdef HDK_NOTRANS
            if (m->flags & 1) continue;      // debug: skip the transparent group
#endif
            const bool bias = part == 2 && (cl & C_DECAL); if (bias != s_bias) { gx_sync(); project(bias); }
            if (m->tex != lastTex) {
                gx_sync(); lastFmt = ~0u;
                #ifdef HDK_NOTEX
                glBindTexture(GL_TEXTURE_2D, 0);
#else
                glBindTexture(GL_TEXTURE_2D, m->tex >= 0 ? g_room.texName[m->tex] : 0);
#endif
                lastTex = m->tex;
            }
            u32 fmt = POLY_ALPHA(m->alpha) | POLY_FOG | POLY_ID(m->alpha < 31 ? 1 : (cl & C_DECAL) ? 6 : 0) | POLY_RENDER_FAR_POLYS | (s_hwTorch && !vt ? POLY_FORMAT_LIGHT0 : 0) | (fill ? POLY_FORMAT_LIGHT1 : 0);
            fmt |= (g_e.cull && (!(m->flags & 1) || (cl & C_ONE))) ? POLY_CULL_BACK : POLY_CULL_NONE;
            if (fmt != lastFmt) { gx_sync(); glPolyFmt(fmt); lastFmt = fmt; }
            pend = bt->tris & 0x0FFF;
            { struct TChunk *t = s_vtxTorch && g_room.tc ? &g_room.tc[s_vis[v].i] : NULL; if (t && t->w) { pend = pend * 2 + 60; call_list(t->w + t->at[b], t->at[b + 1] - t->at[b]); continue; } }
            call_list(g_room.clist[s_vis[v].i] + (bt->list_word - g_room.cfirst[s_vis[v].i]), bt->list_words);
        }
    }
    gx_sync(); glPopMatrix(1); project(false);
#ifdef HDK_PASSDBG
    { static int t; if (++t % 10 == 0) { char l[64]; snprintf(l, sizeof l, "P%d %d %d %d %d u%d s%d.%d    ", g_passP[0], g_passP[1], g_passP[2], g_passP[3], g_passP[4], used, stop, stopAt >> 12); ui_touch_text(9, 0, l); memset(g_passP, 0, sizeof g_passP); } }
#endif
#ifdef LIVE
    if (!g_demoOn) s_cutDist = stopAt / 4096.0f;
    { float e = g_env.on ? g_env.end : s_far; s_open = e > 1 ? s_cutDist / e : 1; }
#endif
#ifdef HDK_EVLOG
    { int have = 0; if (g_room.clist) for (u32 c = 0; c < g_room.h->chunk_count; c++) have += g_room.clist[c] != NULL; g_stage[2] = g_room.streaming << 24 | have << 12 | g_room.h->chunk_count; g_stage[3] = used << 16 | (g_rs.budgetCut & 0xffff); }
#endif
    while (GFX_STATUS & (1 << 27)) {}       // geometry engine busy
    g_lastCut = g_rs.budgetCut; g_lastPolys = g_rs.hwPolys = GFX_POLYGON_RAM_USAGE; g_lastVerts = GFX_VERTEX_RAM_USAGE;
    s_lastVerts = g_rs.hwVerts = GFX_VERTEX_RAM_USAGE;
    { extern bool g_actorTight; static bool was;       // first save on the figures' hidden sides, only then on the room
      if (g_rs.hwPolys > 1880 || g_rs.hwVerts > 5700) g_actorTight = true; else if (g_rs.hwPolys + s_figPolys < 1700) g_actorTight = false;    // both sides fit again
      if (g_actorTight && !was) { was = true; goto budget_kept; } was = g_actorTight; }
#ifdef HDK_OVER                                          // test: pictures that lost pieces because the polygon memory was full
    { extern int g_camDbg[4]; if ((g_rs.hwPolys >= 2047 || g_rs.hwVerts >= 6143) && (s_settle <= 0 || g_demoOn)) g_camDbg[1]++; if (g_demoOn) { g_camDbg[0] += g_missed != 0; g_camDbg[2]++; } }
#endif
    { static int stuck; if (s_settle <= 0) stuck = 0; else if (++stuck > 12) s_settle = stuck = 0; }       // a picture that stays full never gets to the count-down below
    { static char rn[24]; static int wait; if (strncmp(rn, g_room.name, 23)) { strncpy(rn, g_room.name, 23); mirror_room(rn); g_starve = 0; wait = 5; }
      if (g_demoOn || s_settle > 0) g_starve = 0; else if (!g_starve && g_rs.budgetCut && g_rs.hwPolys > 1880 && s_figPolys > 850) { if (--wait <= 0) g_starve = 1; } else if (g_starve && g_rs.hwPolys < 1300) g_starve = 0, wait = 20; }
    if (g_figFew > 0) g_figFew--; if ((g_rs.hwPolys >= 2044 || g_rs.hwVerts >= 6140 || stopAt < FX(7)) && !g_demoOn && s_settle <= 0) g_figFew = 60;
    static u32 loads; static int busy, hold; if (loads != g_room.streamLoads) { loads = g_room.streamLoads; busy = 4; } else if (busy) busy--;
    if (g_rs.hwPolys > (g_demoOn ? 2030 : 1950) || g_rs.hwVerts > (g_demoOn ? 6080 : 5900)) s_budget -= g_rs.hwPolys >= 2044 || g_rs.hwVerts >= 6140 ? 400 : g_demoOn ? 250 : 100;      // full: pieces are missing now, give back a lot at once. scenes: few cameras, use it all
    else if (s_settle > 0) s_settle--;
    else if (g_missed && (busy > 0 || g_rs.lightLines >= 40)) ;                  // late because the card was read, not because of the drawing
    else if (g_missed) { hold = 45; if (s_budget > BUDGET_LATE) s_budget = s_budget - 150 < BUDGET_LATE ? BUDGET_LATE : s_budget - 150; }   // geometry/DMA too slow (not the torch): the lists that hardly show go first
    else if (hold > 0) hold--;                                                   // no see-saw between fast and slow
    else if (g_demoOn && g_rs.hwPolys < 1900 && g_rs.hwVerts < 5750 && g_rs.budgetCut) s_budget += g_rs.hwPolys < 1600 ? 200 : 80;
    else if (g_rs.hwPolys < 1700 && g_rs.budgetCut && !g_demoOn) s_budget += g_rs.hwVerts < 4700 && g_rs.hwPolys < 1400 ? 200 : g_rs.hwVerts < 5000 && g_rs.hwPolys < 1600 ? 120 : 50;
    else if (g_rs.hwPolys < 1890 && g_rs.hwVerts < 5650 && g_rs.budgetCut && !g_demoOn) s_budget += 15;      // creep up to the edge, away from the 1950 where it is cut again
    // a frame that stays full at the floor (figures, bars and placed things took the rest) loses whatever is drawn last: only then go below it
    { static int floor = BUDGET_MIN; static u32 l2; if (l2 != g_room.streamLoads) { l2 = g_room.streamLoads; floor = BUDGET_MIN; }
      if (g_rs.hwPolys > 2036 && s_budget <= floor) { if ((floor -= 100) < 900) floor = 900; } else if (g_rs.hwPolys < 1500 && floor < BUDGET_MIN) floor += 20;
      if (s_budget < floor) s_budget = floor; }
    { int max = g_demoOn ? 6000 : BUDGET_MAX; if (s_budget > max) s_budget = max; }
budget_kept:
    g_rs.budget = s_budget;
#ifdef HDK_GAME
    game_low_health();
    game_action_sign();
#endif
    glFlush(0); if (g_veil == 1) g_veil = 2;
    if (s_newRoom && g_still && --s_newRoom && (g_rs.hwPolys >= 2040 || g_rs.hwVerts >= 6130)) return;      // too full: once more, with what is known now
    s_newRoom = 0; still_show();
}
