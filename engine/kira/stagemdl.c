// HIKARI DEMAKE KIT engine, game layer - placed objects and pickups (cars, furniture, bodies, keys, drinks ...). GPL-3.0-or-later.
// What stands where, the flags that show or hide it, the scale and half-turn rules by kind: tables and behaviour of the open 3DS port
// (sh23ds stagemdl.c, events/stagemdl.txt, itemmdl.txt). Models: nitro:/props/props.bin made by tools/mkprops.py from the user's install.
#include "hdk.h"
#include "compat.h"
#include "events.h"
#include <math.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
typedef struct __attribute__((packed)) { char name[24]; u32 off, size; u16 rad, tris; s16 z[2]; } Idx;
typedef struct { s16 bone, c[3]; u16 rad, tris; } Grp;
typedef struct { u8 ntex, plain, shift, z2; u16 ngrp, nlist; } Hdr;
typedef struct { u16 w, h; u8 flags, z; u16 avg; u32 px, pal; } Tex;
typedef struct { u8 grp, tex; u16 col; u32 off, words; } Lst;
typedef struct { u16 kind, foff, fon, model; s16 pickup; float pos[3], rot[3]; s8 lum; bool out, det; s32 at[3]; s16 r8, sc; } Place;   // at: place in the room (fx12), r8: radius (1/256 m), sc: scale (fx12)
// lum: brightness of the room there (0..31, -1 unknown)
typedef struct { s16 stage; Place p; } Line;
extern volatile int g_vbl;
#define MAXP 224
#define MAXM 18
#define RANGE 28.0f
#define DETAIL (9 * 256)      // the detailed version of a model from here on (1/256 m)
static FILE *s_f; static Idx *s_ix; static int s_nix = -1;
static Line *s_all; static int s_nall;
static struct { u8 item; u16 kind, model; } s_im[96]; static int s_nim;
static Place s_p[MAXP]; static int s_np, s_stage = -1;
static struct { int model; u8 *b; int tex[4]; u32 used; } s_m[MAXM]; static u32 s_tick;
static struct { int kind, bone; float d[3]; } s_bone[12];
static struct { int kind; float r[3]; } s_turn[4];
static struct { int kind, bone; float x, y; } s_spin;                   // one bone rolls about the model's x axis, y metres up (the cube between its two hands)
static float s_play = -1; static bool s_bed;
static char s_room[24];

void stagemdl_bone_move(int kind, int bone, float x, float y, float z) {
    int k = 0; while (k < 11 && s_bone[k].kind && !(s_bone[k].kind == kind && s_bone[k].bone == bone)) k++;
    s_bone[k].kind = kind; s_bone[k].bone = bone; s_bone[k].d[0] = x; s_bone[k].d[1] = y; s_bone[k].d[2] = z;
}
void stagemdl_turn(int kind, float x, float y, float z) {
    int k = 0; while (k < 3 && s_turn[k].kind && s_turn[k].kind != kind) k++;
    s_turn[k].kind = kind; s_turn[k].r[0] = x; s_turn[k].r[1] = y; s_turn[k].r[2] = z;
}
void stagemdl_spin(int kind, int bone, float x, float y) { s_spin.kind = kind; s_spin.bone = bone; s_spin.x = x; s_spin.y = y; }
void stagemdl_maria_bed(bool on) { s_bed = on; }
void stagemdl_music_box(float t) { s_play = t; }

static void drop(int i) {
    for (int k = 0; k < 4; k++) if (s_m[i].tex[k]) glDeleteTextures(1, &s_m[i].tex[k]);
    free(s_m[i].b); memset(&s_m[i], 0, sizeof s_m[i]);
}
void stagemdl_unload(void) { for (int i = 0; i < MAXM; i++) if (s_m[i].b) drop(i); s_room[0] = 0; }        // before a room loads: its textures and lists go first

static int find(const char *folder, const char *name) {
    char n[24]; memset(n, 0, sizeof n); snprintf(n, sizeof n, "%s/%s", folder, name);
    for (int i = 0; i < s_nix; i++) if (!strncmp(s_ix[i].name, n, 24)) return i;
    return -1;
}
static s16 s_vw[24][2]; static int s_nvw;
static bool tables(void) {
    if (s_nix >= 0) return s_nix > 0;
    s_nix = 0; s_f = fopen("nitro:/props/props.bin", "rb"); if (!s_f) return false;
    char m[4]; u16 n[2]; if (fread(m, 4, 1, s_f) != 1 || memcmp(m, "HKP1", 4) || fread(n, 4, 1, s_f) != 1) return false;
    s_ix = malloc(n[0] * sizeof(Idx)); if (!s_ix || fread(s_ix, sizeof(Idx), n[0], s_f) != n[0]) return false;
    s_nix = n[0];
    char l[160], fo[8], nm[24]; unsigned kind; int st, a, b;
    FILE *f = fopen("nitro:/events/stagemdl.txt", "r"); s_all = malloc(440 * sizeof(Line));
    while (f && s_all && s_nall < 440 && fgets(l, sizeof l, f)) {
        Line *q = &s_all[s_nall]; Place *p = &q->p;
        if (sscanf(l, "%d %x %7s %23s %d %d %f %f %f %f %f %f", &st, &kind, fo, nm, &a, &b, &p->pos[0], &p->pos[1], &p->pos[2], &p->rot[0], &p->rot[1], &p->rot[2]) != 12) continue;
        int k = find(fo, nm); if (k < 0) continue;
        q->stage = st; p->kind = kind; p->foff = a; p->fon = b; p->model = k; p->pickup = -1; p->lum = -1;
        if (st == 13 && kind == 0x71f && a == 0x76 && !b) p->fon = 0x5f;       // the coin in the chute shows once the juice was thrown (3DS port, after the Enhanced Edition)
        s_nall++;
    }
    if (f) fclose(f);
    f = fopen("nitro:/events/itemmdl.txt", "r");
    while (f && s_nim < 96 && fgets(l, sizeof l, f)) if (sscanf(l, "%d %x %7s %23s", &a, &kind, fo, nm) == 4 && (b = find(fo, nm)) >= 0) { s_im[s_nim].item = a; s_im[s_nim].kind = kind; s_im[s_nim++].model = b; }
    if (f) fclose(f);
    f = fopen("nitro:/ui/itemview.txt", "r");            // models of items the port's table leaves out: only for the item screen
    while (f && s_nvw < 24 && fgets(l, sizeof l, f)) if (sscanf(l, "%d %x %7s %23s", &a, &kind, fo, nm) == 4 && (b = find(fo, nm)) >= 0) { s_vw[s_nvw][0] = a; s_vw[s_nvw++][1] = b; }
    if (f) fclose(f);
    return true;
}
static bool s_fresh;
static void stage_places(int stage) {
    s_fresh = true;
    s_stage = stage; s_np = 0;
    for (int i = 0; i < s_nall && s_np < MAXP; i++) if (s_all[i].stage == stage) s_p[s_np++] = s_all[i].p;
    for (int i = 0; i < ev_pickup_count() && s_np < MAXP; i++) {
        Place p; memset(&p, 0, sizeof p); p.pickup = i; p.lum = -1; int item, k;
        if (!ev_pickup_place(i, &item, p.pos, &p.rot[1])) continue;
        for (k = 0; k < s_nim && s_im[k].item != item; k++) {}
        if (k == s_nim) continue;
        p.kind = s_im[k].kind; p.model = s_im[k].model; s_p[s_np++] = p;
    }
}
bool demo_has_kind(int kind);
static bool turned(int k) { int h = k >> 8; return h == 3 || h == 5 || h == 7 || (h == 4 && k != 0x421 && k != 0x443 && k != 0x444 && k != 0x460); }
static float scale_of(int k) {
    switch (k) {
    case 0x706: case 0x707: case 0x709: case 0x70a: case 0x728: case 0x73f: case 0x74b: return 2;
    case 0x712: case 0x717: return 1.3f;
    case 0x714: case 0x71c: case 0x72c: case 0x730: case 0x732: case 0x736: case 0x73d: case 0x747: return 1.5f;
    case 0x72f: return 2.25f; case 0x735: return 2.5f; case 0x73e: return 3;
    }
    return 1;
}
static bool shown(const Place *p) {
    if (p->pickup >= 0) return ev_pickup_shown(p->pickup);
    bool tune = s_play >= 0 && p->kind >= 0x718 && p->kind <= 0x71a;           // the figure boxes stay for the tune they are part of
    if ((p->foff && ev_flag(p->foff) && !tune) || (p->fon && !ev_flag(p->fon))) return false;
    return !demo_has_kind(p->kind);                                           // a scene moves its own copy
}
static int slot_of(int model) { for (int i = 0; i < MAXM; i++) if (s_m[i].b && s_m[i].model == model) return i; return -1; }
int heap_raw(void); void room_spare(int n); int g_propNo, g_propNoKB;      // objects refused for want of memory, and how much was free
static int load(int model, bool close) {
    int at = -1; for (int i = 0; i < MAXM; i++) { if (!s_m[i].b) { at = i; break; } if (s_m[i].used + 30 < s_tick && (at < 0 || s_m[i].used < s_m[at].used)) at = i; }
    if (at < 0) return -1;
    if (s_m[at].b) drop(at);
    const Idx *x = &s_ix[model];
#ifndef PROP_OLD
    // The next room is made ready down to 320 KB; an object was refused below 300: after a car or two the body with the gate key never came (AKIRA, KIRA 17).
    room_spare(300 * 1024 + x->size);
#endif
    int raw = heap_raw(), least = (close ? 130 : 300) * 1024;                 // scenes and rooms go first, but what lies near James must be there
#ifdef PROP_OLD
    least = 300 * 1024;
#endif
    u8 *b = raw < least ? NULL : memalign(32, (x->size + 31) & ~31);
    if (!b) { static u32 said; g_propNo++; g_propNoKB = raw >> 10; if (!said || s_tick - said > 600) { said = s_tick; log_add("  %s has no memory (%d KB free)\n", x->name, raw >> 10); } return -1; }
    fseek(s_f, x->off, SEEK_SET); if (fread(b, 1, x->size, s_f) != x->size) { free(b); return -1; }
    DC_FlushRange(b, x->size); s_m[at].b = b; s_m[at].model = model; s_m[at].used = s_tick;
    const Hdr *hd = (const Hdr *)b; const Tex *t = (const Tex *)(b + sizeof(Hdr) + hd->ngrp * sizeof(Grp));
    for (int i = 0; i < hd->ntex && i < 4; i++) {
        int n = 0; if (!glGenTextures(1, &n)) break;
        glBindTexture(GL_TEXTURE_2D, n);
        if (glTexImage2D(0, 0, t[i].flags & 2 ? GL_RGB256 : GL_RGB16, t[i].w, t[i].h, 0, TEXGEN_OFF | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T | (t[i].flags & 1 ? GL_TEXTURE_COLOR0_TRANSPARENT : 0), b + t[i].px) && glColorTableEXT(0, 0, t[i].flags & 2 ? 256 : 16, 0, 0, (const u16 *)(b + t[i].pal))) s_m[at].tex[i] = n;
        else glDeleteTextures(1, &n);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return at;
}
// how bright the room is there: the mean baked colour of the nearest piece of it, times the room's level
static int lum_at(fx x, fx y, fx z) {
    int best = -1; float bd = 1e9f;
    for (u32 c = 0; c < g_room.h->chunk_count; c++) {
        const HdkChunk *k = &g_room.chunk[c]; float a = CM2FX(k->c[0]) - x, b = CM2FX(k->c[1]) - y, d = CM2FX(k->c[2]) - z, r = CM2FX(k->radius);
        d = sqrtf(a * a + b * b + d * d); d = d < r ? d / r * 100 : 100 + d - r; if (d < bd) { bd = d; best = c; }
    }
    if (best < 0) return 12;
    const HdkChunk *k = &g_room.chunk[best]; u32 s = 0, n = 0;
    for (int b = 0; b < k->batch_count; b++) {
        const HdkBatch *t = &g_room.batch[k->batch_first + b]; int v = BATCH_VERTS(t); if (t->tris & 0x4000) v = 4;
        for (int i = 0; i < v && BATCH_VTX(t) + i < g_room.h->vtx_count; i += 3) { int c = g_room.base[BATCH_VTX(t) + i], r = c & 31, g = c >> 5 & 31, q = c >> 10 & 31; s += r > g ? (r > q ? r : q) : (g > q ? g : q); n++; }
    }
    int l = n ? (int)(s / n) * g_room.h->ambient >> 7 : 12; return l < 5 ? 5 : l > 31 ? 31 : l;
}
#ifdef HDK_PROPCAM
bool stagemdl_nearest(fx *q) {
    const Tile *t = tile_of(g_room.name); if (!t || !s_np) return false; float bd = 36; bool ok = false;
    for (int i = 0; i < s_np; i++) {
        const Place *p = &s_p[i]; float x = p->pos[0] / 500 - t->ox, y = -p->pos[1] / 500 - t->oy, z = -p->pos[2] / 500 - t->oz, a = x - g_e.pl.x / 4096.0f, b = z - g_e.pl.z / 4096.0f, c = y - g_e.pl.y / 4096.0f; a = a * a + b * b + c * c;
        if (a < bd && shown(p)) { bd = a; ok = true; q[0] = (fx)(x * 4096); q[1] = (fx)(y * 4096); q[2] = (fx)(z * 4096); }
    }
    return ok;
}
#endif
bool render_torch_at(fx x, fx y, fx z, int rad_cm); float render_far(void);
// Maria lying in the day room S3 (stage 20): the stage places her itself (3DS port, stagemdl.c)
#define BED_SLOT 11
static bool s_bedIn;
static void bed_draw(const Tile *t) {
    if (g_demoOn) { s_bedIn = false; return; }                                // a scene may use the slot
    if (!s_bed || ev_stage() != 20) { if (s_bedIn) { actor_slot(BED_SLOT); actor_free(); actor_slot(0); s_bedIn = false; } return; }
    fx x = (fx)((99742.56f / 500 - t->ox) * 4096), y = (fx)((-203.28f / 500 - t->oy) * 4096), z = (fx)((-58623.12f / 500 - t->oz) * 4096);
    if (abs((x - g_e.pl.x) >> 12) > 14 || abs((z - g_e.pl.z) >> 12) > 14) return;
    actor_slot(BED_SLOT); if (!s_bedIn) s_bedIn = actor_load("mar_bed");
    if (s_bedIn) {
        actor_fine(false); u32 lit = actor_lit(x, y, z, false); glPushMatrix(); glTranslatef32(x, y, z); glRotateYi(16384); glBindTexture(GL_TEXTURE_2D, 0);
        glPolyFmt(POLY_ALPHA(31) | actor_cull() | POLY_FOG | POLY_ID(3) | lit); actor_draw(0, g_vbl); glPopMatrix(1);
    }
    actor_slot(0);
}
int g_propTris, g_propN;
void stagemdl_draw(void) {
    g_propTris = g_propN = 0;
    if (!tables() || !g_room.h) return;
    const Tile *t = tile_of(g_room.name); if (!t) return;
    s_tick++; bed_draw(t);
    if (ev_stage() != s_stage || (s_tick & 255) == 0) stage_places(ev_stage());
    const HdkHeader *h = g_room.h; bool inside = t->group < 0; static int s_ready = -1;
    if (strncmp(s_room, g_room.name, 23)) { strncpy(s_room, g_room.name, 23); s_ready = -1; for (int i = 0; i < s_np; i++) s_p[i].lum = -1; }
    if (s_ready != s_np || s_fresh) {                                             // once per room: everything into fixed point
        s_ready = s_np; s_fresh = false;
        for (int i = 0; i < s_np; i++) {
            Place *p = &s_p[i]; float x = p->pos[0] / 500 - t->ox, y = -p->pos[1] / 500 - t->oy, z = -p->pos[2] / 500 - t->oz, r = s_ix[p->model].rad / 100.0f * scale_of(p->kind);
            p->at[0] = (s32)(x * 4096); p->at[1] = (s32)(y * 4096); p->at[2] = (s32)(z * 4096); p->r8 = (s16)(r * 256); p->sc = (s16)(scale_of(p->kind) * 4096);
            p->out = inside && r < 6 && (x < h->bbmin[0] / 100.0f - .3f || x > h->bbmax[0] / 100.0f + .3f || z < h->bbmin[2] / 100.0f - .3f || z > h->bbmax[2] / 100.0f + .3f);
        }
    }
    int vx = (g_e.tx - g_e.ex) >> 4, vy = (g_e.ty - g_e.ey) >> 4, vz = (g_e.tz - g_e.ez) >> 4;      // the view direction, length 4096
    int l = sqrt64((s64)vx * vx + (s64)vy * vy + (s64)vz * vz); if (l < 3) return;
    vx = div32(vx * 4096, l); vy = div32(vy * 4096, l); vz = div32(vz * 4096, l);
    int half = g_e.fovy * 27 / 40; if (half > 6780) half = 6780;                  // the cone around the picture (32768 = a full turn)
    int cs = cosLerp(half), sn = sinLerp(half), far = (int)((render_far() < RANGE ? render_far() : RANGE) * 256);
    #define SEEN(dx, dy, dz, r) ({ int _d2 = (dx) * (dx) + (dy) * (dy) + (dz) * (dz), _f = ((dx) * vx + (dy) * vy + (dz) * vz) >> 12, _q = _d2 - _f * _f; ((int)sqrt32(_q > 0 ? _q : 0) * cs - _f * sn) >> 12 <= (r); })
    struct { s16 i; s16 d; } o[32]; int n = 0;                                    // distances in 1/256 m
    for (int i = 0; i < s_np; i++) {
        const Place *p = &s_p[i]; if (p->out) continue;
        int dx = (p->at[0] - g_e.ex) >> 4, dy = (p->at[1] - g_e.ey) >> 4, dz = (p->at[2] - g_e.ez) >> 4, r = p->r8, lim = far + r;
        if (dx > lim || dx < -lim || dz > lim || dz < -lim || dy > lim || dy < -lim) continue;
        int d2 = dx * dx + dy * dy + dz * dz; if (d2 > lim * lim || !SEEN(dx, dy, dz, r)) continue;
        int d = (int)sqrt32(d2) - r; if (r < 51 && d > 14 * 256) continue;        // a key 14 m away is less than a pixel
        if (!shown(p)) continue;
        if (n == 32 && o[31].d <= d) continue;
        int k = n < 32 ? n++ : 31;
        while (k > 0 && o[k - 1].d > d) { o[k] = o[k - 1]; k--; }
        o[k].i = i; o[k].d = d;
    }
    extern int g_lastPolys; static int most = 850;                              // a full frame (2048 polygons) lets the farthest objects go, not walls
    if (g_lastPolys > 2030) { if (most > 300) most -= 50; } else if (g_lastPolys < 1650 && most < 850) most += 5;
    extern int g_lastCut; if (inside && g_lastCut && g_lastPolys > 1690 && most > (g_demoOn ? -1 : 300)) most = most > 25 ? most - (g_demoOn ? 60 : 25) : -1;      // a wall of the room was left out: walls before furniture
    extern bool g_actorTight; extern int s_figPolys;                             // several figures close by have taken their share already: at once, and slowly back
    if (g_actorTight && !g_demoOn && most > 1250 - s_figPolys) most = 1250 - s_figPolys < 300 ? 300 : 1250 - s_figPolys;
    extern int g_starve; if (g_starve && most > 150) most = 150;                 // the walls of the room come before its furniture
    bool loaded = false; int ndet = 0;
    glLight(1, RGB15(31, 31, 31), floattov10(.35), floattov10(-.8), floattov10(-.47));
    for (int k = 0; k < n; k++) {
        Place *p = &s_p[o[k].i]; const Idx *ix = &s_ix[p->model]; if (g_propTris > most) break;
        int m = slot_of(p->model);
        if (m < 0) { if (loaded && !g_demoOn) continue; loaded = true; m = load(p->model, o[k].d < 8 * 256); if (m < 0) continue; }
        s_m[m].used = s_tick;
        fx x = p->at[0], y = p->at[1], z = p->at[2];
        if (p->lum < 0) p->lum = lum_at(x, y, z);
        bool torch = render_torch_at(x, y, z, ix->rad); bool near = g_scriptEyeOn && p->kind == s_spin.kind; int E = near ? 31 : p->lum * 3 / 4, S = near ? 24 : p->lum * 5 / 8;      // (in its close-up the cube is lit: its faces are told apart by the colour of their eyes)
        glLight(1, RGB15(S, S, S), floattov10(.35), floattov10(-.8), floattov10(-.47));
        float r[3] = { p->rot[0], p->rot[1], p->rot[2] };
        for (int q = 0; q < 4; q++) if (s_turn[q].kind == p->kind) for (int a = 0; a < 3; a++) r[a] += s_turn[q].r[a];
        glPushMatrix(); glTranslatef32(x, y, z);
        #define ANG(v) ((int)((v) * 5215.189f) & 32767)
        glRotateZi(ANG(-r[2])); glRotateYi(ANG(-r[1])); glRotateXi(ANG(r[0]));
        if (turned(p->kind)) glRotateYi(16384);
        const u8 *b = s_m[m].b; int sh = b[2]; const Hdr *hd = (const Hdr *)b; fx u = sh & 128 ? p->sc >> (sh & 127) : p->sc << sh;
        const Grp *g = (const Grp *)(hd + 1); const Tex *tx = (const Tex *)(g + hd->ngrp); const Lst *ls = (const Lst *)(tx + hd->ntex);
        int R[9] = { 4096, 0, 0, 0, 4096, 0, 0, 0, 4096 }, sc = p->sc;               // the turn, for the bounds of each piece
        if (hd->ngrp > 1) {
            int ax = ANG(r[0]), ay = ANG(-r[1]), az = ANG(-r[2]), cx = cosLerp(ax), sx = sinLerp(ax), cy = cosLerp(ay), sy = sinLerp(ay), cz = cosLerp(az), sz = sinLerp(az), zs = cz * sy >> 12, ss = sz * sy >> 12;
            R[0] = cz * cy >> 12; R[1] = (zs * sx - sz * cx) >> 12; R[2] = (zs * cx + sz * sx) >> 12; R[3] = sz * cy >> 12; R[4] = (ss * sx + cz * cx) >> 12; R[5] = (ss * cx - cz * sx) >> 12; R[6] = -sy; R[7] = cy * sx >> 12; R[8] = cy * cx >> 12;
            if (turned(p->kind)) for (int a = 0; a < 9; a += 3) { R[a] = -R[a]; R[a + 2] = -R[a + 2]; }
        }
        int sum = 0, ga = 0, gb = hd->ngrp, extra = 0;                                          // a model in two versions: the detailed one close by, while the picture has polygons to spare
        if (hd->plain && hd->plain < hd->ngrp) {
            // the difference is not taken from the other objects' share; it needs room in the picture (counted by the hardware), with a gap between on and off
            int more = 0; for (int q = 0; q < hd->ngrp; q++) more += q < hd->plain ? g[q].tris : -g[q].tris;
            // never at the price of the street: a piece left out makes the fog close in (cc46, the corner with the car)
            extern float render_open(void); extern int g_lastVerts; static fx nx, nz; static u32 off, last; static int calm;       // where it did not fit: not again until he is 4 m away
            int ax = g_e.pl.x - nx, az = g_e.pl.z - nz; bool again = !off || ax > FX(4) || ax < -FX(4) || az > FX(4) || az < -FX(4) || s_tick - off > 1200;
            bool room = p->det ? g_lastPolys < 1990 && g_lastVerts < 6000 && render_open() > .97f : g_lastPolys + more < 1900 && g_lastVerts + more * 5 / 4 < 5700 && render_open() >= 1 && again && !g_room.streaming;
            if (!p->det) { if (!room || s_tick - last > 3) calm = 0; else if (s_tick != last) calm++; last = s_tick; if (calm < 12) room = false; }      // a steady view first
            if (p->det && !room) { off = s_tick; nx = g_e.pl.x; nz = g_e.pl.z; }
            if (o[k].d < (p->det ? DETAIL + 128 : DETAIL) && ndet < 2 && (g_demoOn || room)) { gb = hd->plain; ndet++; p->det = true; extra = more; } else { ga = hd->plain; p->det = false; }
        }
        u32 fmt = POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(4) | POLY_RENDER_FAR_POLYS | POLY_FORMAT_LIGHT1 | (torch ? POLY_FORMAT_LIGHT0 : 0);
        glPolyFmt(fmt); int last = -1;
        // a big one (the last stairs: 8,900 triangles in 67 pieces) goes out piece by piece, the nearest first, until the hardware's own counter says it is enough
        static u8 ord[256]; static int od[256]; int no = hd->nlist < 256 ? hd->nlist : 256; bool big = gb - ga > 12;
        for (int q = 0; q < no; q++) {
            ord[q] = q; if (!big) continue;
            const Grp *gr = &g[ls[q].grp]; int C[3]; for (int e = 0; e < 3; e++) C[e] = (gr->c[e] * sc / 100) >> 4;
            int dx = ((x - g_e.ex) >> 4) + ((R[0] * C[0] + R[1] * C[1] + R[2] * C[2]) >> 12), dy = ((y - g_e.ey) >> 4) + ((R[3] * C[0] + R[4] * C[1] + R[5] * C[2]) >> 12), dz = ((z - g_e.ez) >> 4) + ((R[6] * C[0] + R[7] * C[1] + R[8] * C[2]) >> 12);
            int dd = (int)sqrt32(dx * dx + dy * dy + dz * dz) - ((gr->rad * sc / 100) >> 4), k = q; while (k > 0 && od[k - 1] > dd) { od[k] = od[k - 1]; ord[k] = ord[k - 1]; k--; }
            od[k] = dd; ord[k] = q;
        }
        for (int qi = 0; qi < no; qi++) {
            int q = ord[qi]; if (ls[q].grp < ga || ls[q].grp >= gb) continue;
            const Grp *gr = &g[ls[q].grp]; int d[3] = { 0, 0, 0 }; bool mv = false;
            if (gr->bone >= 0) for (int a = 0; a < 12; a++) if (s_bone[a].kind == p->kind && s_bone[a].bone == gr->bone) { bool tn = turned(p->kind); for (int e = 0; e < 3; e++) d[e] = (int)(s_bone[a].d[e] * (e ? -8.192f : 8.192f)) * (tn && e != 1 ? -1 : 1); mv = true;      /* a half-turned model: its offsets go the other way (sh23ds 40591e5; the lift's gate closed where it opens) */ }
            if (hd->ngrp > 1) {
                int C[3], rr = (gr->rad * sc / 100) >> 4; for (int e = 0; e < 3; e++) C[e] = (gr->c[e] * sc / 100 + d[e]) >> 4;
                int dx = ((x - g_e.ex) >> 4) + ((R[0] * C[0] + R[1] * C[1] + R[2] * C[2]) >> 12), dy = ((y - g_e.ey) >> 4) + ((R[3] * C[0] + R[4] * C[1] + R[5] * C[2]) >> 12), dz = ((z - g_e.ez) >> 4) + ((R[6] * C[0] + R[7] * C[1] + R[8] * C[2]) >> 12), lim = far + rr;
                if (dx > lim || dx < -lim || dz > lim || dz < -lim || dy > lim || dy < -lim || dx * dx + dy * dy + dz * dz > lim * lim || !SEEN(dx, dy, dz, rr)) continue;
            }
            if (big) { if (sum > 5000) break; if (GFX_POLYGON_RAM_USAGE > 1100) { while (GFX_STATUS & (1 << 27)) {} if (GFX_POLYGON_RAM_USAGE + gr->tris / 3 > 1450) break; } }
            else if (sum - extra + g_propTris > 1300) break;
            if (!q || ls[q - 1].tex != ls[q].tex || ls[q - 1].grp != ls[q].grp) sum += gr->tris;
            int tq = ls[q].tex; bool tex = tq < 4 && s_m[m].tex[tq];
            if (tq != last) { glBindTexture(GL_TEXTURE_2D, tex ? s_m[m].tex[tq] : 0); last = tq; }
            int c = tq == 255 ? ls[q].col : tex ? 0x7FFF : tx[tq].avg;
            GFX_SPECULAR_EMISSION = (u32)(((c & 31) * E / 31) | ((c >> 5 & 31) * E / 31) << 5 | ((c >> 10 & 31) * E / 31) << 10) << 16;
            glPushMatrix(); if (mv) glTranslatef32(d[0], d[1], d[2]);
            if (s_spin.kind == p->kind && gr->bone == s_spin.bone) { fx h = (fx)(s_spin.y * sc); glTranslatef32(0, h, 0); glRotateXi(ANG(s_spin.x)); glTranslatef32(0, -h, 0); }
            glScalef32(u, u, u);
            while (DMA_CR(0) & DMA_BUSY) {}
            DMA_SRC(0) = (u32)(b + ls[q].off); DMA_DEST(0) = 0x4000400; DMA_CR(0) = DMA_FIFO | ls[q].words;
            while (DMA_CR(0) & DMA_BUSY) {}
            glPopMatrix(1);
        }
        glPopMatrix(1); sum -= extra; g_propTris += big ? sum / 4 : sum > 0 ? sum : 0; g_propN++;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

// the item screen: an item's model in the middle of the picture, turning (3DS port, itemview.c: far enough back for its size, tilted a little)
// The item screen turns its model close to the eye: the raw texels jumped from one picture to the next (the DS takes the nearest one). Every texture gets a filtered copy with all colours.
int heap_raw(void); static int s_vt[4], s_vmodel = -1, s_vown = -1;      // s_vown: slot that only this screen has filled
static void view_drop(void) { for (int k = 0; k < 4; k++) if (s_vt[k]) { int id = s_vt[k] & 0xffff; glDeleteTextures(1, &id); s_vt[k] = 0; } s_vmodel = -1; }
void stagemdl_view_end(void) { view_drop(); if (s_vown >= 0 && s_m[s_vown].b) drop(s_vown); s_vown = -1; }
static void view_textures(const u8 *b, const Hdr *hd, const Tex *tx) {
    for (int k = 0; k < hd->ntex && k < 4; k++) {
        const Tex *t = &tx[k]; int W = t->w, H = t->h, half = W * H > 128 * 128 || heap_raw() < 420 << 10, w = W >> half, h = H >> half; bool clear = t->flags & 1;
        u16 *o = memalign(32, w * h * 2); if (!o) return;
        const u8 *px = b + t->px; const u16 *pal = (const u16 *)(b + t->pal);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            u32 r = 0, g = 0, l = 0, n = 0; int cx = x << half, cy = y << half, lo = -1, hi = half ? 2 : 1;
            for (int j = lo; j <= hi; j++) for (int i = lo; i <= hi; i++) {
                int X = (cx + i) & (W - 1), Y = (cy + j) & (H - 1), c = px[(Y * W + X) >> 1] >> ((X & 1) * 4) & 15, q = half ? (i == 0 || i == 1 ? 2 : 1) * (j == 0 || j == 1 ? 2 : 1) : (i ? 1 : 2) * (j ? 1 : 2); if (clear && !c) continue;
                c = pal[c]; r += (c & 31) * q; g += (c >> 5 & 31) * q; l += (c >> 10 & 31) * q; n += q;
            }
            int all = half ? 36 : 16; o[y * w + x] = n * 2 < (u32)all ? 0 : 0x8000 | (r + n / 2) / n | (g + n / 2) / n << 5 | (l + n / 2) / n << 10;
        }
        DC_FlushRange(o, w * h * 2); int id = 0;
        if (glGenTextures(1, &id)) { glBindTexture(GL_TEXTURE_2D, id); if (glTexImage2D(0, 0, GL_RGBA, w, h, 0, TEXGEN_OFF | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T, o)) s_vt[k] = id | half << 16; else glDeleteTextures(1, &id); }
        free(o);
    }
}
bool stagemdl_view(int item, int turn) {
    if (!tables()) return false;
    int k = 0; while (k < s_nim && s_im[k].item != item) k++;
    int model = k < s_nim ? s_im[k].model : -1; for (k = 0; k < s_nvw; k++) if (s_vw[k][0] == item) model = s_vw[k][1];
    if (model < 0) return false;
    s_tick += 40;
    if (model != s_vmodel) stagemdl_view_end();                               // one at a time: they filled the memory, and after fifteen nothing was shown
    int m = slot_of(model); if (m < 0) { m = load(model, true); if (m < 0) { stagemdl_unload(); m = load(model, true); } s_vown = m; }           // (room models may make place: nobody sees the room now)
    if (m < 0) return false;
    s_m[m].used = s_tick;
    const u8 *b = s_m[m].b; const Hdr *hd = (const Hdr *)b; const Grp *g = (const Grp *)(hd + 1); const Tex *tx = (const Tex *)(g + hd->ngrp); const Lst *ls = (const Lst *)(tx + hd->ntex);
    if (model != s_vmodel) { view_textures(b, hd, tx); s_vmodel = model; }
    int lo[3] = { 1 << 30, 1 << 30, 1 << 30 }, hi[3] = { -1 << 30, -1 << 30, -1 << 30 }, c[3], r = 0;
    for (int q = 0; q < hd->ngrp; q++) for (int a = 0; a < 3; a++) { int v = g[q].c[a], w = g[q].rad; if (v - w < lo[a]) lo[a] = v - w; if (v + w > hi[a]) hi[a] = v + w; }
    if (hd->ngrp == 1) { for (int a = 0; a < 3; a++) c[a] = g[0].c[a]; r = g[0].rad; } else { for (int a = 0; a < 3; a++) { c[a] = (lo[a] + hi[a]) / 2; int h = (hi[a] - lo[a]) / 2; if (h > r) r = h; } }
    if (r < 1) r = 1;
    int sh = b[2], u = sh & 128 ? 4096 >> (sh & 127) : 4096 << sh, fit = 4096 * 100 / r;               // to a radius of 1 m
    glLight(1, RGB15(26, 26, 25), floattov10(.35), floattov10(-.6), floattov10(-.7));
    glPushMatrix(); glTranslatef32(0, FX(.42), FX(-5.4)); glRotateXi(DEG(20)); glRotateYi(turn & 32767); glScalef32(fit, fit, fit); glTranslatef32(-c[0] * 4096 / 100, -c[1] * 4096 / 100, -c[2] * 4096 / 100);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_ID(4) | POLY_FORMAT_LIGHT1);
    for (int q = 0; q < hd->nlist; q++) {
        if (hd->plain && ls[q].grp >= hd->plain) continue;
        int tq = ls[q].tex, vt = tq < 4 ? s_vt[tq] : 0; bool tex = tq < 4 && (vt || s_m[m].tex[tq]); glBindTexture(GL_TEXTURE_2D, vt ? vt & 0xffff : tex ? s_m[m].tex[tq] : 0);
        if (vt) { glTexParameter(0, (vt >> 16 ? TEXGEN_TEXCOORD : TEXGEN_OFF) | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T); glMatrixMode(GL_TEXTURE); glLoadIdentity(); if (vt >> 16) glScalef32(2048, 2048, 4096); glMatrixMode(GL_MODELVIEW); }
        int k2 = tq == 255 ? ls[q].col : tex ? 0x7FFF : tx[tq].avg, E = 22; GFX_SPECULAR_EMISSION = (u32)(((k2 & 31) * E / 31) | ((k2 >> 5 & 31) * E / 31) << 5 | ((k2 >> 10 & 31) * E / 31) << 10) << 16;
        glPushMatrix(); glScalef32(u, u, u); while (DMA_CR(0) & DMA_BUSY) {}
        DMA_SRC(0) = (u32)(b + ls[q].off); DMA_DEST(0) = 0x4000400; DMA_CR(0) = DMA_FIFO | ls[q].words; while (DMA_CR(0) & DMA_BUSY) {}
        glPopMatrix(1);
    }
    glPopMatrix(1); glBindTexture(GL_TEXTURE_2D, 0); return true;
}
