// HIKARI DEMAKE KIT engine, game layer - effects: blood where a blow lands and under a fallen enemy, the fire and smoke of the burning
// stairs, the light the boat steers by. Places, times and motion rules: the open 3DS port (sh23ds blood.c, roomfx.c), with fewer, larger
// particles for the DS. Pictures: nitro:/props/fx.bin made by tools/mkfx.py from the user's install. GPL-3.0-or-later.
#include "hdk.h"
#include "compat.h"
#include "events.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
extern volatile int g_vbl; extern bool g_demoOn; extern char g_demoName[16]; int demo_frame(void);
typedef struct { u16 w, h; u8 fmt, z; u16 n; u32 px, pal; } T;
enum { BLOOD, FIRE, SMOKE, FLARE, MOTH, NTEX };
static int s_tex[NTEX]; static bool s_no[NTEX]; static char s_room[8]; static int s_kind;            // 0 none, 1 burning stairs, 2 lake
typedef struct { bool on; s8 mode; u8 cell; float p[3], v[3], floor; int t; } Pt;             // 0 spray, 1 drop
typedef struct { u8 on; bool pool; float p[3]; int t; u8 rot, size; } St;                      // stain or pool, room metres
static Pt s_p[24]; static St s_s[20]; static St *s_last_st; static int s_pi, s_last;
static float s_r[3], s_u[3], s_o[3];       // camera right, up, position (vertices are sent relative to it: +-32 m)
 static u8 s_id;

void fx_unload(void) { for (int i = 0; i < NTEX; i++) { if (s_tex[i]) glDeleteTextures(1, &s_tex[i]); s_tex[i] = 0; s_no[i] = false; } memset(s_p, 0, sizeof s_p); memset(s_s, 0, sizeof s_s); s_room[0] = 0; }
static bool tex(int i) {
    if (s_tex[i]) { glBindTexture(GL_TEXTURE_2D, s_tex[i]); return true; }
    if (s_no[i]) return false;
    s_no[i] = true; FILE *f = fopen("nitro:/props/fx.bin", "rb"); if (!f) return false;
    T t; fseek(f, 4 + i * sizeof t, SEEK_SET); u8 *b = NULL; int sz = 0;
    if (fread(&t, sizeof t, 1, f) == 1 && (b = memalign(4, sz = t.w * t.h + t.n * 2))) {
        fseek(f, t.px, SEEK_SET); int n = 0;
        if (fread(b, 1, sz, f) == (size_t)sz && glGenTextures(1, &n)) {
            DC_FlushRange(b, sz); glBindTexture(GL_TEXTURE_2D, n);
            if (glTexImage2D(0, 0, (GL_TEXTURE_TYPE_ENUM)t.fmt, t.w, t.h, 0, TEXGEN_OFF, b) && glColorTableEXT(0, 0, t.n, 0, 0, (u16 *)(b + t.w * t.h))) s_tex[i] = n;
            else glDeleteTextures(1, &n);
        }
        free(b);
    }
    fclose(f); if (s_tex[i]) glBindTexture(GL_TEXTURE_2D, s_tex[i]);
    return s_tex[i] != 0;
}
int p_rand(void);
static int rnd(int n) { return (p_rand() & 0x7fff) % n; }
// a hit: the point (room metres), the direction away from James
void fx_hit(float x, float y, float z, float fy, float dx, float dz, bool gun) {        // fy: the floor the enemy stands on
    for (int i = 0; i < 9; i++) {
        Pt *p = &s_p[s_pi]; s_pi = (s_pi + 1) % 24; bool drop = i > 4; float sp = drop ? 1.2f : gun ? 4 : 2;
        *p = (Pt){ true, drop, rnd(8), { x, y, z }, { dx * sp * (gun ? 1 : -.4f) + (rnd(200) - 100) * .008f, drop ? rnd(100) * .012f : (rnd(200) - 80) * .006f, dz * sp * (gun ? 1 : -.4f) + (rnd(200) - 100) * .008f }, fy, -rnd(5) };
    }
}
// the Lying Figure's spray: grey mist driven forward from his chest
void fx_acid(float x, float y, float z, int angle) {
    float a = angle * 6.2831853f / 32768, s = sinf(a), c = -cosf(a);
    for (int i = 0; i < 2; i++) { Pt *p = &s_p[s_pi]; s_pi = (s_pi + 1) % 24; float v = 3.6f + rnd(100) * .012f; *p = (Pt){ true, 2, rnd(8), { x + s * .25f, y, z + c * .25f }, { s * v + (rnd(200) - 100) * .004f, (rnd(200) - 130) * .004f, c * v + (rnd(200) - 100) * .004f }, 0, -rnd(3) }; }
}
static void stain(float x, float y, float z, bool pool) { static u8 a, b; St *s = &s_s[pool ? 11 + (a = (a + 1) % 9) : (b = (b + 1) % 11)]; s_last_st = s; *s = (St){ 1, pool, { x, y, z }, 0, rnd(4), rnd(5) }; }
void fx_pool(float x, float y, float z) {
    if (s_room[0] == 'b') return;
    for (int i = 0; i < 3; i++) { stain(x + (rnd(80) - 40) * .01f, y, z + (rnd(80) - 40) * .01f, true); s_last_st->t = -30 * i; }
}
static void bill(const float *c, float hw, float up, float dn, int s0, int t0, int s1, int t1) {           // camera-facing quad; heights above and below c
    float a[3], b[3], q[3]; for (int k = 0; k < 3; k++) { a[k] = c[k] + s_u[k] * up; b[k] = c[k] - s_u[k] * dn; q[k] = s_r[k] * hw; }
    #define V(p, sg, s, t) glTexCoord2t16((s) << 4, (t) << 4); glVertex3v16((s16)((p[0] - s_o[0] sg q[0]) * 1024), (s16)((p[1] - s_o[1] sg q[1]) * 1024), (s16)((p[2] - s_o[2] sg q[2]) * 1024));
    V(a, -, s0, t0) V(b, -, s0, t1) V(b, +, s1, t1) V(a, +, s1, t0)
}
// ---- the burning stairs: the director's list (place, second place, sort of fire and smoke, first and last scene frame) ----
typedef struct { s32 p[3]; s16 oy; u8 fire, smoke; s16 a, b; u8 fixed; } Row;                 // stage units; fire / smoke 255 = none
static const struct { u8 n; float grav, alpha, scale; s16 len[3], vel[3]; } F[8] = {
    { 80, .18f, 80, 190, { 10, 250, 500 }, { 700, 100, 700 } }, { 100, .3f, 90, 210, { 10, 350, 700 }, { 100, 100, 700 } }, { 80, .18f, 80, 190, { 500, 250, 10 }, { 700, 100, 700 } },
    { 80, .2f, 100, 170, { 10, 600, 100 }, { 700, 100, 700 } }, { 100, .2f, 80, 180, { 10, 700, 100 }, { 700, 100, 700 } }, { 100, .25f, 90, 190, { 10, 600, 200 }, { 100, 100, 700 } },
    { 70, .15f, 128, 120, { 150, 200, 150 }, { 700, 100, 700 } }, { 100, .3f, 100, 200, { 400, 300, 400 }, { 900, 300, 900 } } };
static const Row R[] = {
    { { -100550, -3600, -74800 }, -500, 5, 2, 0, 10000, 1 }, { { -100550, -3700, -75600 }, -500, 1, 2, 0, 10000, 1 }, { { -100400, 0, -79400 }, -700, 7, 3, 0, 10000, 0 },
    { { -100500, -400, -78700 }, -500, 0, 0, 0, 10000, 1 }, { { -100500, -750, -78450 }, -500, 0, 0, 0, 10000, 1 }, { { -100500, -1200, -78100 }, -500, 4, 2, 0, 10000, 1 },
    { { -100500, -2500, -76800 }, -500, 0, 0, 0, 10000, 1 }, { { -100550, -2000, -76400 }, -500, 4, 2, 0, 10000, 1 }, { { -99500, -2800, -76800 }, -500, 1, 255, 0, 10000, 1 },
    { { -99500, -2200, -76100 }, -500, 5, 255, 0, 10000, 1 }, { { -99500, -4000, -74900 }, -700, 7, 3, 0, 10000, 1 }, { { -99800, -2500, -75700 }, -500, 6, 2, 0, 10000, 1 },
    { { -100200, -4500, -73700 }, -500, 2, 1, 0, 10000, 1 }, { { -99750, -5600, -72600 }, -500, 2, 1, 0, 10000, 1 }, { { -99500, 0, -78400 }, -500, 6, 255, 0, 10000, 1 },
    { { -100300, -910, -77300 }, -500, 6, 255, 4950, 10000, 1 }, { { -99850, -900, -77300 }, -500, 2, 255, 4950, 10000, 1 } };
#define NR ((int)(sizeof R / sizeof *R))
static bool s_scene;
static u32 hash(u32 a) { a ^= a >> 15; a *= 0x2c1b3c6d; a ^= a >> 12; a *= 0x297a2d39; return a ^ a >> 15; }
ARM_CODE static void fire_draw(const Tile *t) {
    if (g_demoOn) s_scene = true;
    if (!s_scene) return;
    int f = g_demoOn ? demo_frame() : 20000; float ex = g_e.ex / 4096.0f, ey = g_e.ey / 4096.0f, ez = g_e.ez / 4096.0f; int quads = 0, ri[3], ui[3]; for (int m = 0; m < 3; m++) { ri[m] = (int)(s_r[m] * 4096); ui[m] = (int)(s_u[m] * 4096); }
    // no particle memory: each one's life is worked out from the clock (n-th life = new random start)
    for (int pass = 0; pass < 2; pass++) {
        if (!tex(pass ? SMOKE : FIRE)) continue;
        for (int i = 0; i < NR; i++) {
            const Row *r = &R[i]; if ((pass ? r->smoke : r->fire) == 255 || (g_demoOn ? f < r->a || f > r->b : !r->fixed)) continue;
            float c[3] = { r->p[0] / 500.0f - t->ox, -(r->p[1] + (pass ? r->oy : 0)) / 500.0f - t->oy, -r->p[2] / 500.0f - t->oz };
            float dx = c[0] - ex, dy = c[1] - ey, dz = c[2] - ez, d2 = dx * dx + dy * dy + dz * dz; if (d2 > 900) continue;
            float gr = g_demoOn && r->a ? (f - r->a) / 110.0f : 1; if (gr > 1) gr = 1;
            // whole numbers from here on (metres * 4096): 190 flames in soft float cost more than a frame
            const int k = r->fire & 7; int n = pass ? 2 : d2 < 100 ? 11 : 7, rel[3], len[3], vel[3], grav = (int)((pass ? .09f : F[k].grav) * 2450 / 500 * 4096), sc = pass ? 3932 : (int)(F[k].scale * 1.45f / 500 * gr * 4096), am = (int)(F[k].alpha * 31 * 1.3f * 2);
            for (int m = 0; m < 3; m++) { rel[m] = (int)((c[m] - s_o[m]) * 4096); len[m] = (int)(F[k].len[m] / 500.0f * gr * 4096); vel[m] = (int)(F[k].vel[m] / 1000.0f * 4096); }
            for (int j = 0; j < n && quads < 190; j++) {
                int life = pass ? 70 + j * 13 : 22 + (int)(hash(i * 977 + j * 131) % 34), at = g_vbl / 2 + (int)(hash(i * 31 + j * 7919) & 1023), life_n = at / life, age = at - life_n * life; u32 h = hash(i * 7001 + j * 389 + life_n * 53 + pass);
                int q = age * 4096 / life, tm = age * 137, w, a, p[3]; if (tm > 5325 && !pass) tm = 5325;        // 4096 / 30 frames
                p[0] = rel[0] + (((int)(h & 255) - 128) * len[0] >> 8) + ((((int)(h >> 5 & 255) - 128) * vel[0] >> 8) * tm >> 12);
                p[1] = rel[1] + (((int)(h >> 8 & 255) - 128) * len[1] >> 8) + ((grav * tm >> 12) * tm >> 12);
                p[2] = rel[2] - (((int)(h >> 16 & 255) - 128) * len[2] >> 8) + ((((int)(h >> 13 & 255) - 128) * vel[2] >> 8) * tm >> 12);
                if (pass) { w = q * sc >> 12; a = (q * (4096 - q) >> 12) * 40 >> 12; }
                else { w = (4096 - q) * sc >> 12; a = (q < 1024 ? q * 4 : 4096 - ((q - 1024) * 1362 >> 10)) * am >> 20; }
                if (a < 1 || w < 82) continue; if (a > 30) a = 30;
                s_id = 8 + (s_id + 1) % 48; glPolyFmt(POLY_ALPHA(a) | POLY_CULL_NONE | POLY_ID(s_id)); glBegin(GL_QUADS);
                int g = pass ? 4 : 31, up = pass ? w : w * 2, dn = pass ? w : 0, cc = h >> 20 & 15, s0, t0, x[3], y[3], z[3]; glColor(RGB15(g, g, g));
                if (pass) { s0 = (cc & 1) * 32; t0 = (cc >> 1 & 1) * 32; } else { s0 = (cc >> 2) * 32; t0 = (cc & 3) * 32; }
                for (int m = 0; m < 3; m++) { x[m] = p[m] + (ui[m] * up >> 12); y[m] = p[m] - (ui[m] * dn >> 12); z[m] = ri[m] * w >> 12; }
                #define Q(P, sg, S, T) glTexCoord2t16((S) << 4, (T) << 4); glVertex3v16((s16)((P[0] sg z[0]) >> 2), (s16)((P[1] sg z[1]) >> 2), (s16)((P[2] sg z[2]) >> 2));
                Q(x, -, s0, t0) Q(y, -, s0, t0 + 32) Q(y, +, s0 + 32, t0 + 32) Q(x, +, s0 + 32, t0)
                glEnd(); quads++;
            }
        }
    }
}
static void flare_draw(const Tile *t) {                    // the light over the far shore: larger and brighter as the camera nears it
    if (!tex(FLARE)) return;
    static const float A[3] = { -5426, 1150, -114753 }, B[3] = { -12338, 1150, -19510 }; float c[3] = { (g_e.ex / 4096.0f + t->ox) * 500, 1150, -(g_e.ez / 4096.0f + t->oz) * 500 };
    float len = hypotf(B[0] - A[0], B[2] - A[2]), d = hypotf(c[0] - B[0], c[2] - B[2]), f = d / len; if (f > 1) return;
    float br = f < .1f ? f * 10 : f > .9f ? (1 - f) * 10 : 1, dir[3] = { (B[0] - c[0]) / d, 0, -(B[2] - c[2]) / d }, p[3] = { g_e.ex / 4096.0f + dir[0] * 6, g_e.ey / 4096.0f + (-2.3f - t->oy - g_e.ey / 4096.0f) * 3000 / d, g_e.ez / 4096.0f + dir[2] * 6 };
    float w = ((1 - f) * 3 + 1) * .16f; int a = (int)(br * 24); if (a < 1) return;
    glPolyFmt(POLY_ALPHA(a) | POLY_CULL_NONE | POLY_ID(60)); glColor(RGB15(31, 31, 29)); glBegin(GL_QUADS); bill(p, w, w, w, 0, 0, 32, 32); glEnd();
}
static void blood_draw(int dt) {
    bool any = false; for (int i = 0; i < 24; i++) any |= s_p[i].on; for (int i = 0; i < 20; i++) any |= s_s[i].on; if (!any || !tex(BLOOD)) return;
    for (int i = 0; i < 20; i++) {                         // on the floor: the round blob, growing; stains fade after 30 s
        St *s = &s_s[i]; if (!s->on) continue; s->t += dt; if (s->t < 0) continue;
        float sec = s->t / 60.0f; if (!s->pool && sec > 33) { s->on = 0; continue; }
        float k = s->pool ? (sec < 2 ? sec * .15f : sec < 8 ? .3f + (sec - 2) * .1167f : 1) * .4f * (1 + s->size * .04f) : .045f + s->size * .006f; int a = s->pool ? 26 : sec > 30 ? (int)((33 - sec) * 8) : 24; if (a < 1) continue;
        float x = s->p[0], y = s->p[1] + .012f + i * .0006f, z = s->p[2], kz = k * (.8f + s->rot * .08f); int c = s->pool ? 8 - (int)(sec < 8 ? sec / 2 : 4) : 6;
        if (fabsf(x - s_o[0]) > 25 || fabsf(z - s_o[2]) > 25) continue;
        glPolyFmt(POLY_ALPHA(a) | POLY_CULL_NONE | POLY_FOG | POLY_ID(40 + (i & 15))); glColor(RGB15(c, 0, 0)); glBegin(GL_QUADS);
        #define W(X, Z, S, U) glTexCoord2t16((S) << 4, (U) << 4); glVertex3v16((s16)((X - s_o[0]) * 1024), (s16)((y - s_o[1]) * 1024), (s16)((Z - s_o[2]) * 1024));
        W(x - k, z - kz, 0, 64) W(x - k, z + kz, 0, 127) W(x + k, z + kz, 63, 127) W(x + k, z - kz, 63, 64) glEnd();
    }
    for (int i = 0; i < 24; i++) {
        Pt *p = &s_p[i]; if (!p->on) continue; p->t += dt; if (p->t < 0) continue;
        float t = p->t / 60.0f, q[3] = { p->p[0] + p->v[0] * t, p->p[1] + p->v[1] * t - (p->mode ? 5.4f : 1) * t * t, p->p[2] + p->v[2] * t };
        if (p->mode == 2) {
            if (t > .75f) { p->on = false; continue; }
            float w = .08f + .5f * t; int cx = (p->cell & 1) * 64;
            glPolyFmt(POLY_ALPHA((int)(17 * (1 - t / .75f)) + 1) | POLY_CULL_NONE | POLY_FOG | POLY_ID(16 + i)); glColor(RGB15(17, 18, 14)); glBegin(GL_QUADS); bill(q, w, w, w, cx, 0, cx + 63, 63); glEnd(); continue;
        }
        if (p->mode && q[1] <= p->floor) { p->on = false; stain(q[0], p->floor, q[2], false); continue; }
        if (t > (p->mode ? 1.5f : .375f)) { p->on = false; continue; }
        float w = .05f * (p->mode ? .8f + t * 2 : .8f + 6.2f * t / .375f), al = p->mode ? 26 : 22 * (1 - t / .375f) + 1; int cx = (p->cell & 1) * 64;
        glPolyFmt(POLY_ALPHA((int)al) | POLY_CULL_NONE | POLY_FOG | POLY_ID(16 + i)); glColor(RGB15(15, 0, 1)); glBegin(GL_QUADS); bill(q, w, w, w, cx, 0, cx + 63, 63); glEnd();
    }
}
// the moths of the last fight: 33 in the game, 20 here; each on its own circle round the swarm, wings by the clock
void enemy_moths(void);
void fx_moths(float x, float y, float z, float spread) {
    if (!tex(MOTH)) return;
    float t = g_vbl / 60.0f;
    for (int k = 0; k < 20; k++) {
        float a = k * 2.399963f + t * (.6f + (k % 7) * .12f) * (k & 1 ? 2.2f : -2.2f), r = spread * (.35f + ((k * 53) % 13) / 19.0f), q[3] = { x + cosf(a) * r, y + ((k * 37) % 11 - 5) * .12f * spread + sinf(t * 7 + k) * .08f, z + sinf(a) * r };
        if (fabsf(q[0] - s_o[0]) > 25 || fabsf(q[2] - s_o[2]) > 25) continue;
        int f = ((int)(t * 25.6f) + k) & 3, s = (f & 1) * 32, u = (f >> 1) * 32;
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(8 + k)); glColor(RGB15(22, 21, 19)); glBegin(GL_QUADS); bill(q, .1f, .1f, .1f, s, u, s + 32, u + 32); glEnd();
    }
}
// ---- the flashlight on James' chest (tools/mklamp.py, from his own model) and its glow when it points at the camera. Rules of the glow: lensflare.c of the
// 3DS port (depth and angle tables, fade of .3 a picture, none in scenes); the DS has no adding, so it is a soft white picture of the game's own flare
extern fx g_lampPos[3]; extern int g_lampDir[3], g_lampAt; bool figlight_dark(void);
void lamp_body(void) {                                     // in the figure's space, right after actor_draw*
    static s16 *b; static bool no; m4x3 m; if (no || ev_item_count(18) < 1 || !actor_lamp_matrix(&m)) return;
    if (!b) { FILE *f = fopen("nitro:/props/lamp.bin", "rb"); b = malloc(1024); if (!f || !b || fread(b, 1, 1024, f) < 24) no = true; if (f) fclose(f); if (no) return; }
    bool on = g_e.light; glPushMatrix(); glMultMatrix4x3(&m); glBindTexture(GL_TEXTURE_2D, 0); glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(3)); glBegin(GL_TRIANGLES);
    const s16 *p = b + 2; for (int i = 0, n = b[0] + b[1]; i < n && i < 48; i++, p += 10) { glColor(i >= b[0] && on ? RGB15(31, 31, 28) : (u16)p[0]); for (int k = 0; k < 3; k++) glVertex3v16(p[1 + k * 3], p[2 + k * 3], p[3 + k * 3]); }
    glEnd(); glPopMatrix(1);
}
static float s_lum;
static void lamp_glow(const float *v) {                    // v: where the camera looks
    float goal = 0, c[3], z = 0;
    if (g_e.light && !g_demoOn && g_vbl - g_lampAt < 12 && ev_item_count(18) > 0 && figlight_dark()) {
        for (int k = 0; k < 3; k++) { c[k] = g_lampPos[k] / 4096.0f; z += (c[k] - s_o[k]) * v[k]; }
        float co = -(g_lampDir[0] * v[0] + g_lampDir[1] * v[1] + g_lampDir[2] * v[2]) / 4096;      // 1: straight at the camera
        if (z > .5f && co > -.21f) { float a = co < .3f ? .15f + (co + .21f) * .2f : co < .8f ? .25f + (co - .3f) * .2f : .35f + (co - .8f) * 4.75f, d = z < 1.5f ? 2 : z < 4 ? 1.1f - (z - 1.5f) * .2f : z < 7 ? .6f - (z - 4) * .13f : .2f; goal = a * d; if (goal > 2) goal = 2; }
    }
    s_lum += (goal - s_lum) * .4f; if (goal <= 0 || s_lum < .02f || !tex(FLARE)) return;
    float px = z * .0019f, S = 128 - sqrtf(z * 750), h = (s_lum + 2) * .25f * S * px, w = 13 * px; int al = 5 + (int)(s_lum * 9); if (al > 20) al = 20;
    for (int k = 0; k < 3; k++) c[k] -= v[k] * .12f;       // before his jacket
    al = al * 9 / 4 > 30 ? 30 : al * 9 / 4;      // grey and denser: finer steps to its edge than white would have
    glColor(RGB15(14, 14, 13)); glPolyFmt(POLY_ALPHA(al) | POLY_CULL_NONE | POLY_ID(58)); glBegin(GL_QUADS); bill(c, h, h, h, 0, 0, 32, 32); glEnd();
    glColor(RGB15(31, 31, 29)); glPolyFmt(POLY_ALPHA(28) | POLY_CULL_NONE | POLY_ID(59)); glBegin(GL_QUADS); bill(c, w, w, w, 0, 0, 32, 32); glEnd();
}
void fx_draw(void) {
    const Tile *t = tile_of(g_room.name); if (!t) return;
    int dt = g_vbl - s_last; s_last = g_vbl; if (dt < 0 || dt > 8) dt = 2;
    if (strncmp(s_room, g_room.name, 7)) { strncpy(s_room, g_room.name, 7); s_scene = false; }
#ifdef HDK_FXTEST                                          // test build: blood in front of James every 2 s, the staircase always burning
    s_scene = true; static int s_ft; if (g_vbl - s_ft > 120) { s_ft = g_vbl; float a = g_e.pl.angle * 3.14159265f / 16384 + 3.7f, X = g_e.pl.x / 4096.0f + sinf(a) * 1.5f, Y = g_e.pl.y / 4096.0f, Z = g_e.pl.z / 4096.0f - cosf(a) * 1.5f; fx_hit(X, Y + 1, Z, Y, 1, 0, (s_ft >> 7) & 1); static int c; if (!(c++ & 3)) fx_pool(X, Y, Z); }
#endif
    s_kind = !strcmp(s_room, "ru21") ? 1 : g_boat ? 2 : 0;
    float v[3] = { (g_e.tx - g_e.ex) / 4096.0f, (g_e.ty - g_e.ey) / 4096.0f, (g_e.tz - g_e.ez) / 4096.0f }, l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l < .01f) return;
    for (int k = 0; k < 3; k++) v[k] /= l;
    float h = hypotf(v[0], v[2]); if (h < .01f) h = .01f; s_r[0] = -v[2] / h; s_r[1] = 0; s_r[2] = v[0] / h; s_u[0] = -s_r[2] * v[1]; s_u[1] = s_r[2] * v[0] - s_r[0] * v[2]; s_u[2] = s_r[0] * v[1];
    s_o[0] = g_e.ex / 4096.0f; s_o[1] = g_e.ey / 4096.0f; s_o[2] = g_e.ez / 4096.0f;
    glPushMatrix(); glTranslatef32(g_e.ex, g_e.ey, g_e.ez); glScalef32(4 << 12, 4 << 12, 4 << 12);
    if (s_kind == 1) fire_draw(t); else if (s_kind == 2) flare_draw(t);
    blood_draw(dt); enemy_moths(); lamp_glow(v);
    glPopMatrix(1); glBindTexture(GL_TEXTURE_2D, 0);
}
