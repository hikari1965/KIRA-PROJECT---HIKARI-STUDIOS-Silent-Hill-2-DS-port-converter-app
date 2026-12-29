// HIKARI DEMAKE KIT engine, game layer - the light on the figures. The PC gives every figure an ambient, up to three parallel lights and the
// strongest point and spot lights where it stands; a staged scene brings lights of its own. Rules read from the open 3DS port (sh23ds
// chrlight.c, demo.c); here they become the four hardware lights of the DS, worked out once per figure and frame. Tables: tools/mkfiglight.py
// from the user's own data. Only figures whose lists carry normals (converter/hdkchar_hi.py) are lit. GPL-3.0-or-later.
#include "hdk.h"
#include "compat.h"
#include "events.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct __attribute__((packed)) { char name[6]; u8 var, n; s16 dark, amb[3], lit[3], ts, te; } Rec;
typedef struct __attribute__((packed)) { u8 kind, pad; u16 col[3]; s32 pos[3]; s16 dir[3], st, en, c; } Src;       // kind: 0 parallel, 1 point, 2 spot, 3 fake point, 4 fake spot
typedef struct __attribute__((packed)) { u16 frame; u8 id, on; s16 pos[3], dir[3]; u16 col[3], st, en; s16 cone; } Key;
typedef struct { float dir[3], col[3], w; } Lit;     // direction the light travels, room axes
#define MAXS 24
#define GAIN 1.35f        // the kit's textures and the small screen: a figure in the open keeps the brightness it had
static Rec s_rec; static Src s_src[MAXS]; static float s_p[MAXS][3]; static int s_n; static bool s_ok;
static Key *s_key; static int s_nkey, s_at, s_np, s_ns; static const Key *s_cur[16]; static fx s_off[3];
extern bool g_demoOn; int demo_frame(void);
static u32 s_seq;            // room or scene changed: every kept light is stale

void figlight_room(void) {
    s_seq++; s_ok = false; s_n = 0; const Tile *t = tile_of(g_room.name); if (!t) return;
    const char *n = strcmp(g_room.name, "ru74") ? g_room.name : "ru73"; int want = ev_stage() >= 53 ? 3 : ev_flag(251) ? (n[0] == 'c' ? 1 : !strncmp(n, "er", 2) ? 2 : 0) : 0;
    FILE *f = fopen("nitro:/events/figlight.bin", "rb"); if (!f) return;
    Rec r; fseek(f, 4, SEEK_SET);
    while (fread(&r, sizeof r, 1, f) == 1) {
        bool hit = !strncmp(r.name, n, 6) && (r.var == want || (r.var == 0 && !s_ok));
        if (!hit) { fseek(f, r.n * sizeof(Src), SEEK_CUR); if (s_ok && strncmp(r.name, n, 6)) break; continue; }
        s_rec = r; s_ok = true; s_n = r.n > MAXS ? MAXS : r.n; fread(s_src, sizeof(Src), s_n, f); if (r.n > s_n) fseek(f, (r.n - s_n) * sizeof(Src), SEEK_CUR);
        if (r.var == want) break;
    }
    fclose(f);
    for (int i = 0; i < s_n; i++) { s_p[i][0] = s_src[i].pos[0] / 500.0f - t->ox; s_p[i][1] = -s_src[i].pos[1] / 500.0f - t->oy; s_p[i][2] = -s_src[i].pos[2] / 500.0f - t->oz; }
}

void figlight_scene(const char *name, const fx *off) {          // NULL: the scene is over
    s_seq++; free(s_key); s_key = NULL; s_nkey = 0; s_at = 0; memset(s_cur, 0, sizeof s_cur); if (!name) return;
    char p[48]; snprintf(p, sizeof p, "nitro:/demo/%s.lgt", name); FILE *f = fopen(p, "rb"); if (!f) return;
    struct { char m[4]; u8 np, ns, nr, z; u32 n; } h;
    if (fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.m, "HLG1", 4) && (s_key = malloc(h.n * sizeof(Key) + 4))) { s_nkey = fread(s_key, sizeof(Key), h.n, f); s_np = h.np; s_ns = h.ns; memcpy(s_off, off, sizeof s_off); }
    fclose(f);
}

bool figlight_dark(void) { return !s_ok || s_rec.dark; }       // the flashlight shines in dark rooms only, as on the PC
static float cl01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static Lit s_l[MAXS + 2]; static int s_nl;
static void add(float x, float y, float z, const float *col) {
    float w = .3f * col[0] + .6f * col[1] + .1f * col[2]; if (w < .02f || s_nl >= MAXS + 2) return;
    float l = sqrtf(x * x + y * y + z * z); if (l < .01f) { x = 0; y = -1; z = 0; l = 1; }
    Lit *q = &s_l[s_nl++]; q->dir[0] = x / l; q->dir[1] = y / l; q->dir[2] = z / l; memcpy(q->col, col, sizeof q->col); q->w = w;
}

// Lights for a figure whose feet are at x, y, z. Call it with the view alone in the matrix (before the figure's own turn). Returns the
// POLY_FORMAT_LIGHT bits for its polygons.
typedef struct { u32 key, bits, da, se; int n; struct { u8 id; u16 col; s16 d[3]; } l[4]; } Set;
static Set s_set[8]; static int s_seti;
static u32 send(const Set *s) {
    for (int i = 0; i < s->n; i++) glLight(s->l[i].id, s->l[i].col, s->l[i].d[0], s->l[i].d[1], s->l[i].d[2]);
    if (s->da) GFX_DIFFUSE_AMBIENT = s->da;
    GFX_SPECULAR_EMISSION = s->se; return s->bits;
}
u32 fig_light(fx fx_, fx fy, fx fz, bool james, bool plain) {
    // the sums are soft float: a figure that has hardly moved keeps its lights for a few frames (the hardware turns them with the camera)
    u32 key = (u32)(fx_ >> 9) * 73856093u ^ (u32)(fy >> 10) * 19349663u ^ (u32)(fz >> 9) * 83492791u ^ (u32)((g_e.ex >> 11) + (g_e.ez >> 11) * 31) * 2654435761u;
    key ^= (g_demoOn ? demo_frame() / 8 + 1 : 0) * 7919u + s_seq * 104729u + james + plain * 2 + g_e.light * 4; if (!james && g_e.light && !g_demoOn) key += (u32)(g_e.pl.angle >> 9) * 6151u + (g_e.pl.x >> 10) * 12289u + (g_e.pl.z >> 10) * 24593u;
    for (int i = 0; i < 8; i++) if (s_set[i].key == key && s_set[i].bits) return send(&s_set[i]);
    Set *S = &s_set[s_seti = (s_seti + 1) & 7]; memset(S, 0, sizeof *S); S->key = key;
    float p[3] = { fx_ / 4096.0f, fy / 4096.0f + 1.1f, fz / 4096.0f }, e[3], k = 1.0f / 1024; s_nl = 0;         // the chest
    bool own = g_demoOn && s_key; float off = s_rec.dark && !g_e.light ? (ev_have_item(18) ? .3f : 1) : 0;
    if (!s_ok) { e[0] = e[1] = e[2] = .5f; }
    else if (own) for (int i = 0; i < 3; i++) e[i] = 1.4f * (s_rec.lit[i] * k + s_rec.amb[i] * k * (.5f + .25f * off));
    else for (int i = 0; i < 3; i++) e[i] = (2.1f * s_rec.amb[i] * k + .3f * off) * .3f;
    if (own) {
        int f = demo_frame(); while (s_at < s_nkey && s_key[s_at].frame <= f) { s_cur[s_key[s_at].id & 15] = &s_key[s_at]; s_at++; }
        for (int i = 0; i < 16; i++) {
            const Key *q = s_cur[i]; if (!q || !q->on) continue;
            float c[3] = { q->col[0] * k * .5f, q->col[1] * k * .5f, q->col[2] * k * .5f };
            if (i >= s_np + s_ns) { add(q->dir[0], q->dir[1], q->dir[2], c); continue; }
            float d[3]; for (int m = 0; m < 3; m++) d[m] = p[m] - (q->pos[m] / 100.0f + s_off[m] / 4096.0f);
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), a = cl01((q->en - l * 500) / (float)(q->en - q->st));
            if (i >= s_np && l > .3f) { float x = (d[0] * q->dir[0] + d[1] * q->dir[1] + d[2] * q->dir[2]) / (4096 * l), co = q->cone / 4096.0f, ci = co + (1 - co) * .5f, u = cl01((x - co) / (ci - co)); a *= u * u * (3 - 2 * u); }
            for (int m = 0; m < 3; m++) c[m] *= a;
            add(d[0], d[1], d[2], c);
        }
    } else if (s_ok) {
        for (int i = 0; i < s_n; i++) {
            const Src *q = &s_src[i]; float c[3] = { q->col[0] * k * .7f, q->col[1] * k * .7f, q->col[2] * k * .7f };
            if (q->kind == 0) { add(q->dir[0], -q->dir[1], -q->dir[2], c); continue; }
            float d[3]; for (int m = 0; m < 3; m++) d[m] = p[m] - s_p[i][m];
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), en = q->en > q->st ? q->en : q->st + 1, a = cl01((en - l * 500) / (en - q->st)); if (a <= 0) continue;
            if ((q->kind == 2 || q->kind == 4) && l > .3f) { float x = (d[0] * q->dir[0] - d[1] * q->dir[1] - d[2] * q->dir[2]) / (4096 * l), co = q->c / 4096.0f; a *= q->kind == 2 ? cl01(x - co) : cl01((x - co) / (1.001f - co)); }
            for (int m = 0; m < 3; m++) c[m] *= a;
            add(d[0], d[1], d[2], c);
        }
        if (s_rec.dark && g_e.light && !james) {                   // James' flashlight on somebody else
            float a = g_e.pl.angle * (6.2831853f / 32768), fx1 = sinf(a), fz1 = -cosf(a), d[3] = { p[0] - g_e.pl.x / 4096.0f, p[1] - g_e.pl.y / 4096.0f - 1.5f, p[2] - g_e.pl.z / 4096.0f };
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + .01f, x = (d[0] * fx1 - d[1] * .3f + d[2] * fz1) / (l * 1.044f), t = cl01((x - .707f) / .293f) * cl01((s_rec.te - l * 500) / (float)(s_rec.te - s_rec.ts + 1)) * 1.3f;
            add(d[0], d[1], d[2], (float[3]){ t, t, t * .94f });
        }
    }
    // a small screen in a lit room swallows what a television still shows: never darker than this, and a weak light from the camera keeps the shape readable
    float lo = own ? .26f : .28f; for (int i = 0; i < 3; i++) { e[i] *= GAIN; if (e[i] < lo) e[i] = lo; }
    const int top = plain ? 3 : 4;
    for (int i = 0; i < s_nl && i < top; i++) { int b = i; for (int j = i + 1; j < s_nl; j++) if (s_l[j].w > s_l[b].w) b = j; Lit t = s_l[i]; s_l[i] = s_l[b]; s_l[b] = t; }     // the four strongest
    int n = s_nl > top ? top : s_nl; u32 bits = 0;
    if (n < top) { float c[3] = { .18f, .18f, .18f }; s_nl = n; add(g_e.tx - g_e.ex, g_e.ty - g_e.ey - FX(.8), g_e.tz - g_e.ez, c); n = s_nl; }
    for (int i = 0; i < n; i++) {
        int c[3]; for (int m = 0; m < 3; m++) { c[m] = (int)(s_l[i].col[m] * GAIN * 31 + .5f); if (c[m] > 31) c[m] = 31; }
        S->l[S->n].id = i; S->l[S->n].col = RGB15(c[0], c[1], c[2]); for (int m = 0; m < 3; m++) S->l[S->n].d[m] = (int)(s_l[i].dir[m] * 511); S->n++; bits |= POLY_FORMAT_LIGHT0 << i;
    }
    int c[3]; for (int m = 0; m < 3; m++) { c[m] = (int)(e[m] * 31 + .5f); if (c[m] > 31) c[m] = 31; }
    if (plain) {        // no texture: the lists set material = colour, ambient = half of it. Every light adds its ambient share too, so a light without
        int a[3];       // direction brings the rest of the room's ambient.
        for (int m = 0; m < 3; m++) { a[m] = 2 * (int)(e[m] * 31 + .5f); for (int i = 0; i < n; i++) { int v = (int)(s_l[i].col[m] * GAIN * 31 + .5f); a[m] -= v > 31 ? 31 : v; } if (a[m] < 0) a[m] = 0; if (a[m] > 31) a[m] = 31; }
        S->l[S->n].id = 3; S->l[S->n++].col = RGB15(a[0], a[1], a[2]); S->bits = bits | POLY_FORMAT_LIGHT0 << 3; return send(S);
    }
    S->da = RGB15(31, 31, 31); S->se = (u32)RGB15(c[0], c[1], c[2]) << 16; S->bits = bits;
    return send(S);
}
