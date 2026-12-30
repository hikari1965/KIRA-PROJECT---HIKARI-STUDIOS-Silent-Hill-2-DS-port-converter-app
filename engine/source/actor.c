// HIKARI DEMAKE KIT engine - actor player (.hka files from converter/hdkactor.py). GPL-3.0-or-later.
// Rigid parts on a bone hierarchy, clips of per-bone rotation + offset. No game data in the engine.
#include "hdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct __attribute__((packed)) { s8 parent; u8 pad; s16 pos[3]; } HkaBone;
typedef struct __attribute__((packed)) { u8 bone, kind; u16 nwords; u32 off; } HkaPart;     // kind 0 plain, 1 textured (128x64 16-colour picture + palette behind the list), 2 its plain twin
typedef struct __attribute__((packed)) { char name[12]; u8 fps, loop; u16 nframes; u32 off; } HkaClip;

static u8 *s_buf;
static int s_nb, s_np, s_nc;
static const HkaBone *s_bone;
static const HkaPart *s_part;
static const HkaClip *s_clip;
static int s_cur, s_frame;
static int s_slot, s_tex[ACTOR_SLOTS];             // face texture of each slot (0 = none or no room for it: the plain twin is drawn)
static void tex_drop(int slot) { if (s_tex[slot]) glDeleteTextures(1, &s_tex[slot]); s_tex[slot] = 0; }
static void tex_make(int slot, const u8 *b) {
    tex_drop(slot); if (!b || !g_room.data) return;                    // the room's own textures always go first
    const HkaPart *p = (const HkaPart *)(b + 8 + b[4] * sizeof(HkaBone));
    for (int i = 0; i < b[5]; i++) if (p[i].kind == 1) {
        const u8 *px = b + p[i].off + p[i].nwords * 4; int n = 0;
        if (!glGenTextures(1, &n)) return;
        glBindTexture(GL_TEXTURE_2D, n);
        if (glTexImage2D(0, 0, GL_RGB16, 128, 64, 0, TEXGEN_OFF, px) && glColorTableEXT(0, 0, 16, 0, 0, (const u16 *)(px + 4096))) s_tex[slot] = n;
        else glDeleteTextures(1, &n);
        glBindTexture(GL_TEXTURE_2D, 0); return;
    }
}

// ---- detailed twin of a figure (converter/hdkchar_hi.py): same skeleton, the model's own shape and textures. NAME_x.hka is the close-up
// figure of staged scenes, NAME_m.hka the one for play. The plain figure stays: far away, in a tight frame, or when VRAM is full.
#define DTEX 4
static struct { u8 *b; int np; const HkaPart *part; bool nrm; int again; } s_dt[ACTOR_SLOTS];
static bool s_mid;                                 // ... with the lighter mesh of that file (kind 7), same textures
static bool s_fine;                                // the next figure is drawn with its detailed twin
// Texture memory for two detailed figures at a time, whoever needs it: the clothes page (256 x 256 in the 4x4 block format, 24 KB) has its place
// reserved once at the start, because the format needs two matching free places in banks A/C and B; the face and the rest come and go.
// Filled in the vertical blank (actor_vblank): a bank is out of the picture while it is written.
#define PAGE 256
#define PAGE_COL 512
static struct { int who, want, body, tex[DTEX], used; bool ok; u32 born; } s_seat[2] = { { -1, -1 }, { -1, -1 } }; static u32 s_bornSeen[2];
static void seat_empty(int k) { for (int i = 0; i < DTEX; i++) { if (s_seat[k].tex[i] && s_seat[k].tex[i] != s_seat[k].body) glDeleteTextures(1, &s_seat[k].tex[i]); s_seat[k].tex[i] = 0; } s_seat[k].ok = false; s_seat[k].who = -1; }
void actor_seats_init(void) {
    for (int k = 0; k < 2; k++) {
        if (!glGenTextures(1, &s_seat[k].body)) continue;
        glBindTexture(GL_TEXTURE_2D, s_seat[k].body);
        if (!glTexImage2D(0, 0, GL_COMPRESSED, PAGE, PAGE, 0, TEXGEN_OFF | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T, NULL) || !glColorTableEXT(0, 0, PAGE_COL, 0, 0, NULL)) { glDeleteTextures(1, &s_seat[k].body); s_seat[k].body = 0; }
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}
#ifdef HDK_OVER
int g_seatFail[4]; static int s_last;      // tests: how often a figure's textures found no room, slot, picture (w | h << 8 .. / 1000: palette)
#endif
static void seat_fill(int k, int n) {
    seat_empty(k); if (!s_dt[n].b || !g_room.data) return;
    bool ok = true;
    for (int p = 0; p < s_dt[n].np && ok; p++) if (s_dt[n].part[p].kind == 4 && s_dt[n].part[p].bone < DTEX) {
        const u8 *h = s_dt[n].b + s_dt[n].part[p].off; int w = h[0] | h[1] << 8, hh = h[2] | h[3] << 8, fmt = h[4], nc = h[6] | h[7] << 8, t = 0, size = fmt == GL_RGB16 ? w * hh / 2 : w * hh;
        if (fmt == GL_COMPRESSED) {
            t = s_seat[k].body; if (!t || w != PAGE || hh != PAGE || nc > PAGE_COL) { ok = false; break; }
            u32 cr = VRAM_CR; u8 e = VRAM_E_CR; void *px = (glBindTexture(GL_TEXTURE_2D, t), glGetTexturePointer(t)), *ix = glGetTextureExtPointer(t), *pal = glGetColorTablePointer(t);
            vramSetBankA(VRAM_A_LCD); vramSetBankB(VRAM_B_LCD); vramSetBankC(VRAM_C_LCD); vramSetBankE(VRAM_E_LCD);
            dmaCopyWords(3, h + 8, px, PAGE * PAGE / 4); dmaCopyWords(3, h + 8 + PAGE * PAGE / 4, ix, PAGE * PAGE / 8); bright_put(pal, h + 8 + PAGE * PAGE * 3 / 8, nc * 2);
            vramRestorePrimaryBanks(cr); VRAM_E_CR = e; s_seat[k].tex[s_dt[n].part[p].bone] = t; continue;
        }
        if (!glGenTextures(1, &t)) { ok = false; break; }
        glBindTexture(GL_TEXTURE_2D, t); s_seat[k].tex[s_dt[n].part[p].bone] = t;
        ok = glTexImage2D(0, 0, (GL_TEXTURE_TYPE_ENUM)fmt, w, hh, 0, TEXGEN_OFF | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T | (h[5] ? GL_TEXTURE_COLOR0_TRANSPARENT : 0), h + 8);
#ifdef HDK_OVER
        s_last = w << 16 | nc | (ok ? 1 << 15 : 0);
#endif
        ok = ok && glColorTableEXT(0, 0, nc, 0, 0, (const u16 *)(h + 8 + size));
    }
    glBindTexture(GL_TEXTURE_2D, 0);
#ifdef HDK_OVER
    if (!ok) { g_seatFail[0]++; g_seatFail[1] = n; g_seatFail[2] = s_last; g_seatFail[3] = 0;
        int q[64], m = 0, id0 = 0; while (m < 64) { glGenTextures(1, &q[m]); if (!m) id0 = q[0]; glBindTexture(GL_TEXTURE_2D, q[m]); if (!glTexImage2D(0, 0, GL_RGB256, 64, 64, 0, TEXGEN_OFF, NULL)) { glDeleteTextures(1, &q[m]); break; } m++; }
        g_seatFail[2] = m * 4; g_seatFail[3] = id0; while (m > 0) glDeleteTextures(1, &q[--m]); }
#endif
    if (!ok) seat_empty(k); else { s_seat[k].ok = true; s_seat[k].who = n; s_seat[k].born++; }
}
extern volatile int g_vbl;
// The pictures of the figures are looked at again about once a second (a few words of each): if anything wrote over them, the log says what and they are put back.
static struct { u32 pix, pal, ram; int level; } s_sum[2];
static u32 mix(u32 h, const vu32 *p, u32 words) { u32 st = words / 48 | 1; for (u32 i = 0; i < words; i += st) h = (h ^ p[i]) * 16777619u; return h; }
static void seat_sum(int k, u32 *pix, u32 *pal, u32 *ram) {
    int n = s_seat[k].who; *pix = *pal = *ram = 2166136261u; u32 cr = VRAM_CR; u8 e = VRAM_E_CR;
    struct { const vu32 *p; u32 w; bool c; } a[DTEX * 3]; int m = 0;
    for (int p = 0; p < s_dt[n].np; p++) if (s_dt[n].part[p].kind == 4 && s_dt[n].part[p].bone < DTEX && m + 3 <= DTEX * 3) {
        const u8 *h = s_dt[n].b + s_dt[n].part[p].off; int w = h[0] | h[1] << 8, hh = h[2] | h[3] << 8, fmt = h[4], nc = h[6] | h[7] << 8, t = s_seat[k].tex[s_dt[n].part[p].bone]; if (!t) continue;
        glBindTexture(GL_TEXTURE_2D, t); a[m].p = (const vu32 *)glGetTexturePointer(t); a[m].w = (fmt == GL_COMPRESSED ? w * hh / 4 : fmt == GL_RGB16 ? w * hh / 2 : w * hh) / 4; a[m++].c = false;
        if (fmt == GL_COMPRESSED) { a[m].p = (const vu32 *)glGetTextureExtPointer(t); a[m].w = w * hh / 32; a[m++].c = false; }
        a[m].p = (const vu32 *)glGetColorTablePointer(t); a[m].w = nc / 2; a[m++].c = true;
        *ram = mix(*ram, (const vu32 *)h, (w * hh / 4) / 4);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    vramSetBankA(VRAM_A_LCD); vramSetBankB(VRAM_B_LCD); vramSetBankC(VRAM_C_LCD); vramSetBankD(VRAM_D_LCD); vramSetBankE(VRAM_E_LCD);
    for (int i = 0; i < m; i++) if (a[i].p) { if (a[i].c) *pal = mix(*pal, a[i].p, a[i].w); else *pix = mix(*pix, a[i].p, a[i].w); }
    vramRestorePrimaryBanks(cr); VRAM_E_CR = e;
}
static void seat_check(void) {
    extern bool g_still; static u32 tick; static int who[2] = { -1, -1 }, said; int k = ++tick & 1; if ((tick >> 1) % 10 || g_still || !g_room.data) return;
    if (!s_seat[k].ok || s_seat[k].who < 0 || !s_dt[s_seat[k].who].b || !s_dt[s_seat[k].who].part) { who[k] = -1; return; }
    u32 x, y, r; seat_sum(k, &x, &y, &r); int n = s_seat[k].who;
    if (who[k] != n || s_seat[k].born != s_bornSeen[k] || s_sum[k].level != bright_level()) { who[k] = n; s_bornSeen[k] = s_seat[k].born; s_sum[k].pix = x; s_sum[k].pal = y; s_sum[k].ram = r; s_sum[k].level = bright_level(); return; }
    if (x == s_sum[k].pix && y == s_sum[k].pal && r == s_sum[k].ram) return;
    if (said < 20) { said++; log_add("  %s: figure %d:%s%s%s damaged, put back\n", g_room.name, n, x != s_sum[k].pix ? " pictures" : "", y != s_sum[k].pal ? " colours" : "", r != s_sum[k].ram ? " file in memory" : ""); log_write(); }
    s_seat[k].want = n; who[k] = -1;
}
// right after the vertical blank began (main.c): one figure a frame (about 40 KB)
void actor_vblank(void) { for (int k = 0; k < 2; k++) if (s_seat[k].want >= 0) { int n = s_seat[k].want; s_seat[k].want = -1; seat_fill(k, n); if (!s_seat[k].ok) { s_dt[n].part = NULL; s_dt[n].again = g_vbl + 400; static int said; if (said < 20) { said++; log_add("  %s: figure %d is plain, no room for its pictures\n", g_room.name, n); } } return; } seat_check(); }
void actor_first(void) { if (s_dt[0].b && s_dt[0].part && !s_dt[0].b[6]) { seat_fill(0, 0); if (!s_seat[0].ok) { s_dt[0].part = NULL; s_dt[0].again = g_vbl + 400; } else s_seat[0].used = g_vbl; } }      // James before the new room's pictures: he keeps his own skin in its first picture, and stays out of bank D
static struct { int tex[DTEX]; bool ok; } s_own[ACTOR_SLOTS];               // scene objects (header byte 6): small textures of their own, no seat
static int seat_of(int n) { for (int k = 0; k < 2; k++) if (s_seat[k].ok && s_seat[k].who == n) return k; return -1; }
static const HkaPart *det_parts(int n);
static bool seat_ask(int n) {                      // true: its textures are there; false: on their way (or no room for them)
    if (s_dt[n].b && !s_dt[n].part && !s_dt[n].b[6] && g_vbl - s_dt[n].again > 0) s_dt[n].part = det_parts(n);       // its textures found no room some seconds ago: try again
    if (!s_dt[n].b || !s_dt[n].part) return false;
    if (s_dt[n].b[6]) return s_own[n].ok;
    int k = seat_of(n); if (k >= 0 && s_seat[k].want < 0) { s_seat[k].used = g_vbl; return true; }
    for (k = 0; k < 2; k++) if (s_seat[k].want == n) return false;
    k = -1; for (int i = 0; i < 2; i++) if (s_seat[i].want < 0 && s_seat[i].body && (!s_seat[i].ok || g_vbl - s_seat[i].used > 4) && (k < 0 || s_seat[i].used < s_seat[k].used)) k = i;
    if (k >= 0) { s_seat[k].want = n; s_seat[k].used = g_vbl; }
    return false;
}
static void own_drop(int n) { for (int i = 0; i < DTEX; i++) { if (s_own[n].tex[i]) glDeleteTextures(1, &s_own[n].tex[i]); s_own[n].tex[i] = 0; } s_own[n].ok = false; }
static void det_tex_drop(int n) { own_drop(n); int k = seat_of(n); if (k >= 0) seat_empty(k); for (k = 0; k < 2; k++) if (s_seat[k].want == n) s_seat[k].want = -1; }
static const HkaPart *det_parts(int n) { return (const HkaPart *)(s_dt[n].b + 8 + s_dt[n].b[4] * sizeof(HkaBone)); }
static void det_tex_make(int n) {
    det_tex_drop(n); if (!s_dt[n].b) return;
    s_dt[n].part = det_parts(n); if (!s_dt[n].b[6] || !g_room.data) return;
    bool ok = true;
    for (int p = 0; p < s_dt[n].np && ok; p++) if (s_dt[n].part[p].kind == 4 && s_dt[n].part[p].bone < DTEX) {
        const u8 *h = s_dt[n].b + s_dt[n].part[p].off; int w = h[0] | h[1] << 8, hh = h[2] | h[3] << 8, nc = h[6] | h[7] << 8, t = 0;
        if (!glGenTextures(1, &t)) { ok = false; break; }
        glBindTexture(GL_TEXTURE_2D, t); s_own[n].tex[s_dt[n].part[p].bone] = t;
        ok = glTexImage2D(0, 0, GL_RGB16, w, hh, 0, TEXGEN_OFF | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T | (h[5] ? GL_TEXTURE_COLOR0_TRANSPARENT : 0), h + 8) && glColorTableEXT(0, 0, nc, 0, 0, (const u16 *)(h + 8 + w * hh / 2));
    }
    glBindTexture(GL_TEXTURE_2D, 0); if (ok) s_own[n].ok = true; else own_drop(n);
}
int actor_in_d(void) { int n = 0, k = seat_of(0); if (k < 0) return 0; for (int i = 0; i < DTEX; i++) if (s_seat[k].tex[i] && (u8 *)glGetTexturePointer(s_seat[k].tex[i]) >= (u8 *)VRAM_D) n++; return n; }      // James' pictures in bank D (room.c, veil)
bool actor_own(void) { return s_own[s_slot].ok; }        // a new room: another try, on demand
static void det_free(int n) { det_tex_drop(n); free(s_dt[n].b); s_dt[n].b = NULL; }
static void det_load(const char *name) {
    int n = s_slot; det_free(n);
    char path[64]; snprintf(path, sizeof path, "nitro:/actor/%s_%c.hka", !strcmp(name, "player") ? "jms_hhh_jms" : !strcmp(name, "player_mar") ? "mar_lll_mar" : name, n >= 4 ? 'x' : 'm');
    FILE *f = fopen(path, "rb");
    if (!f && n >= 4) { path[strlen(path) - 5] = 'm'; f = fopen(path, "rb"); }      // the monsters have one detailed file, for play and scenes
    if (!f) return;
    fseek(f, 0, SEEK_END); long z = ftell(f); fseek(f, 0, SEEK_SET); u8 *b = mem_need(4, z);
    if (!b || fread(b, 1, z, f) != (size_t)z || memcmp(b, "HKA1", 4) || b[4] != s_nb) { fclose(f); free(b); return; }      // another skeleton: no use
    fclose(f); DC_FlushRange(b, z); s_dt[n].b = b; s_dt[n].np = b[5]; s_dt[n].nrm = b[7] & 2; det_tex_make(n);
}
#ifdef HDK_OVER
int actor_why(void) { int n = s_slot; return !s_buf ? 1 : !s_dt[n].b ? 2 : !s_dt[n].part ? 3 : s_fine ? 0 : 4; }     // tests: why the current figure is the simple one (2 no file/memory, 3 no texture room, 4 not asked for or on its way)
#endif
bool actor_has_mid(void) { if (s_dt[s_slot].b && s_dt[s_slot].part) for (int p = 0; p < s_dt[s_slot].np; p++) if (s_dt[s_slot].part[p].kind == 7) return true; return false; }
bool actor_has_fine(int n) { return s_dt[n].b != NULL; }
void actor_mid(bool on) { s_mid = on; }              // after actor_fine: middle distance, or a crowded picture
bool actor_fine(bool on) { s_mid = false; return s_fine = on && s_buf && seat_ask(s_slot); }
// Figures carry normals: the DS lights them. Call it for the current slot after actor_fine, with the view alone in the matrix (before the
// figure's turn); the bits go into the figure's glPolyFmt. Header byte 7 & 2: lists with normals; the plain figures have their colours as material.
#ifdef HDK_GAME
u32 fig_light(fx x, fx y, fx z, bool james, bool plain);        // kira/figlight.c
#else
static u32 fig_light(fx x, fx y, fx z, bool james, bool plain) {
    if (plain) { glLight(0, RGB15(31, 31, 31), 0, 0, 0); GFX_SPECULAR_EMISSION = 0; return POLY_FORMAT_LIGHT0; }
    glLight(0, RGB15(8, 8, 8), 0, -400, -300); GFX_DIFFUSE_AMBIENT = RGB15(31, 31, 31); GFX_SPECULAR_EMISSION = (u32)RGB15(21, 21, 21) << 16; return POLY_FORMAT_LIGHT0;
}
#endif
u32 actor_lit(fx x, fx y, fx z, bool james) {
    if (!s_buf) return 0;
    return (s_fine ? s_dt[s_slot].nrm : (s_buf[7] & 2) != 0) ? fig_light(x, y, z, james, !s_fine) : 0;
}

void *arena_give(u32 n); bool arena_back(void *p), arena_has(const void *p);      // room.c
static void buf_free(void *p) { if (!arena_back(p)) free(p); }
bool actor_in_arena(void) { return arena_has(s_buf); }
bool actor_load(const char *name) {
    char path[64];
    snprintf(path, sizeof path, "nitro:/actor/%s.hka", name);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    u8 *b = (s_slot == 2 || s_slot == 3) && n > 64 << 10 ? arena_give(n) : NULL; if (!b) b = mem_need(4, n);
    if (n < 8 || !b || fread(b, 1, n, f) != (size_t)n || memcmp(b, "HKA1", 4)) { fclose(f); buf_free(b); return false; }
    fclose(f);
    buf_free(s_buf); s_buf = b;
    s_nb = b[4]; s_np = b[5]; s_nc = b[6];
    s_bone = (const HkaBone *)(b + 8);
    s_part = (const HkaPart *)(b + 8 + s_nb * sizeof(HkaBone));
    s_clip = (const HkaClip *)(b + 8 + s_nb * sizeof(HkaBone) + s_np * sizeof(HkaPart));
    DC_FlushRange(b, n);
    s_cur = 0; s_frame = 0; tex_make(s_slot, b); det_load(name);
    return true;
}

// Two actor slots (0 = James, 1 = an NPC): actor_slot(n) makes slot n the current one for load/draw.
static struct { u8 *b; int nb, np, nc; const HkaBone *bone; const HkaPart *part; const HkaClip *clip; } s_sv[ACTOR_SLOTS];
void actor_tex_drop(void) { for (int i = 0; i < ACTOR_SLOTS; i++) { tex_drop(i); det_tex_drop(i); } }                 // before a room loads its textures
void actor_tex_all(void) { for (int i = 0; i < ACTOR_SLOTS; i++) { tex_make(i, i == s_slot ? s_buf : s_sv[i].b); det_tex_make(i); } }      // ... and after
void actor_slot(int n) {
    if (n == s_slot || n < 0 || n >= ACTOR_SLOTS) return;
    s_sv[s_slot].b = s_buf; s_sv[s_slot].nb = s_nb; s_sv[s_slot].np = s_np; s_sv[s_slot].nc = s_nc;
    s_sv[s_slot].bone = s_bone; s_sv[s_slot].part = s_part; s_sv[s_slot].clip = s_clip;
    s_slot = n;
    s_buf = s_sv[n].b; s_nb = s_sv[n].nb; s_np = s_sv[n].np; s_nc = s_sv[n].nc;
    s_bone = s_sv[n].bone; s_part = s_sv[n].part; s_clip = s_sv[n].clip;
}

// Figures are nearly closed skins. Two-sided drawing hides the thin cracks at the joints, front faces only costs half the
// hardware polygons: the second is used only while the frame is near the 2048 limit. Header byte 7 = 1: always two-sided.
bool g_actorTight;                                  // set by render.c from the hardware counters of the last frame
u32 actor_cull(void) {
#ifdef FIG_NOCULL
    return POLY_CULL_NONE;
#endif
    return s_fine ? POLY_CULL_BACK : s_buf && !(s_buf[7] & 1) && g_actorTight ? POLY_CULL_BACK : POLY_CULL_NONE; }
bool actor_ready(void) { return s_buf != NULL; }

// Rooms with a mirror on the wall are built twice, the second time behind the glass (as in the original); the people have to be drawn there a second time too.
// Between mirror_push and glPopMatrix everything is flipped: call it with the camera's matrix, for a figure at X Y Z. False: no mirror here, or not in the picture.
static int s_mirAx;                                 // 0 none, 1 x, 3 z; the glass is at 0 in all three rooms
void mirror_room(const char *n) { s_mirAx = !strcmp(n, "er01") ? 1 : !strcmp(n, "th09") || !strcmp(n, "ap84") ? 3 : 0; }
bool mirror_push(fx X, fx Y, fx Z) {
    if (!s_mirAx) return false;
    if (s_mirAx == 1) X = -X; else Z = -Z;
    s64 fx_ = g_e.tx - g_e.ex, fy = g_e.ty - g_e.ey, fz = g_e.tz - g_e.ez; s64 vx = X - g_e.ex, vy = Y + FX(1) - g_e.ey, vz = Z - g_e.ez;
    float f2 = (float)(fx_ * fx_ + fy * fy + fz * fz), v2 = (float)(vx * vx + vy * vy + vz * vz), dt = (float)(fx_ * vx + fy * vy + fz * vz);
    if (dt <= 0 || dt * dt < f2 * v2 * .35f) return false;          // more than 54 degrees off the middle
    static const m4x3 M[2] = { { { -4096, 0, 0, 0, 4096, 0, 0, 0, 4096, 0, 0, 0 } }, { { 4096, 0, 0, 0, 4096, 0, 0, 0, -4096, 0, 0, 0 } } };
    glPushMatrix(); glMultMatrix4x3(&M[s_mirAx >> 1]); return true;
}
u32 mirror_cull(void) { u32 c = actor_cull(); return c == POLY_CULL_BACK ? POLY_CULL_FRONT : c; }

// 0 = idle, 1 = walk (clips are picked by name: "idle", "walk"; falls back to clip 0)
int actor_clip_by_name(const char *name) {
    int n = strlen(name);
    for (int i = 0; i < s_nc; i++) if (!strncmp(s_clip[i].name, name, 11)) return i;      // exact
    for (int i = 0; i < s_nc; i++) if (!strncmp(s_clip[i].name, name, n)) return i;       // prefix (walkA for "walk")
    return 0;
}

// a thing held in the hand (weapon): its root shares the bind pose of the hand bone, so it is drawn rigidly there, in slot 0 only
static u8 *s_held; static int s_hand = 35; static bool s_holdOn;
void actor_hold(const char *name) {
    free(s_held); s_held = NULL; if (!name) return;
    char path[64]; snprintf(path, sizeof path, "nitro:/actor/%s.hka", name); FILE *f = fopen(path, "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); s_held = mem_need(4, n);
    if (!s_held || fread(s_held, 1, n, f) != (size_t)n || memcmp(s_held, "HKA1", 4)) { free(s_held); s_held = NULL; } else DC_FlushRange(s_held, n);
    fclose(f);
}
static void fig_list(const u32 *l);
static void draw_held(void) {
    int nb = s_held[4], np = s_held[5]; const HkaBone *b = (const HkaBone *)(s_held + 8); const HkaPart *p = (const HkaPart *)(b + nb);
    const HkaClip *c = (const HkaClip *)(p + np); const s16 *fr = s_held[6] ? (const s16 *)(s_held + c->off) : NULL;
    for (int k = 0; k < np; k++) {
        glPushMatrix(); int i = p[k].bone;
        if (i > 0 && fr) { const s16 *t = fr + i * 6; glTranslatef32(b[i].pos[0] + t[3], b[i].pos[1] + t[4], b[i].pos[2] + t[5]); glRotateZi(t[2]); glRotateYi(t[1]); glRotateXi(t[0]); }
        if (p[k].kind != 1) fig_list((const u32 *)(s_held + p[k].off)); glPopMatrix(1);
    }
}
// One figure. Bones that move skin have their matrix in the top stack levels (30 down to 11, see hdkactor.py SLOTS) and the list picks them per vertex
// (MTX_RESTORE), so joints stay closed. The place of every bone in the figure's own space is worked out once per pose (parents come before their children in
// every file); each skin list then gets just the up to 20 matrices it uses. Before, the 3D hardware walked the whole skeleton again for each of the 6 or 7 lists.
#define BASE 10                                     // stack level that keeps the figure's own matrix meanwhile
static m4x3 s_ab[128];
u32 g_actUs;                                        // time spent on figures since the last frame (debug)
ARM_CODE ITCM_CODE __attribute__((noinline)) static void pose_prepare(const s16 *t) {
    const HkaBone *bn = s_bone;
    for (int i = 0; i < s_nb; i++, t += 6, bn++) {        // translate, then turn Z, Y, X
        int l[12], sx = sinLerp(t[0]), cx = cosLerp(t[0]), sy = sinLerp(t[1]), cy = cosLerp(t[1]), sz = sinLerp(t[2]), cz = cosLerp(t[2]);
        int a = (sx * sy) >> 12, b = (cx * sy) >> 12;
        l[0] = (cy * cz) >> 12; l[1] = (cy * sz) >> 12; l[2] = -sy;
        l[3] = (a * cz - cx * sz) >> 12; l[4] = (a * sz + cx * cz) >> 12; l[5] = (sx * cy) >> 12;
        l[6] = (b * cz + sx * sz) >> 12; l[7] = (b * sz - sx * cz) >> 12; l[8] = (cx * cy) >> 12;
        l[9] = bn->pos[0] + t[3]; l[10] = bn->pos[1] + t[4]; l[11] = bn->pos[2] + t[5];
        int *o = s_ab[i].m; if (bn->parent < 0) { for (int k = 0; k < 12; k++) o[k] = l[k]; continue; }
        const int *p = s_ab[bn->parent].m;
        for (int k = 0; k < 3; k++) {
            const int p0 = p[k], p1 = p[3 + k], p2 = p[6 + k];
            o[k] = (l[0] * p0 + l[1] * p1 + l[2] * p2) >> 12; o[3 + k] = (l[3] * p0 + l[4] * p1 + l[5] * p2) >> 12; o[6 + k] = (l[6] * p0 + l[7] * p1 + l[8] * p2) >> 12;
            o[9 + k] = (int)(((s64)l[9] * p0 + (s64)l[10] * p1 + (s64)l[11] * p2) >> 12) + p[9 + k];
        }
    }
}
// James' flashlight hangs on bone 3 of his skeleton (place and aim in the bone's space: 3DS port, flash_from_bone). After actor_draw*: where the pose
// just drawn holds it, in the figure's own space (fx12 metres; direction 4096 = 1).
bool actor_lamp(fx *pos, int *dir) {
    if (!s_buf || s_nb < 4) return false;
    int v[3] = { 500, 642, -778 }, d[3] = { -280, -178, -4084 };
    const int *m = s_ab[3].m;
    for (int k = 0; k < 3; k++) { pos[k] = ((v[0] * m[k] + v[1] * m[3 + k] + v[2] * m[6 + k]) >> 12) + m[9 + k]; dir[k] = (d[0] * m[k] + d[1] * m[3 + k] + d[2] * m[6 + k]) >> 12; }
    return true;
}
bool actor_lamp_matrix(m4x3 *out) {                  // bone 3 of the pose just drawn, in the figure's space (James only)
    if (!s_buf || s_nb != 71) return false;
    *out = s_ab[3]; return true;
}
static inline void at_bone(int i) { MATRIX_RESTORE = BASE; glMultMatrix4x3(&s_ab[i]); }
ARM_CODE ITCM_CODE __attribute__((noinline)) static void slots_set(const u8 *map) {      // the matrices one skin list asks for
    for (int i = 0; i < s_nb; i++) if (map[i] != 255) {
        const int *m = s_ab[i].m; MATRIX_RESTORE = BASE; for (int k = 0; k < 12; k++) MATRIX_MULT4x3 = m[k];
        MATRIX_STORE = map[i];
    }
    MATRIX_RESTORE = BASE;
}
static void fig_list(const u32 *l) {                 // (the files are flushed from the cache once, when they are loaded)
    while (dmaBusy(0) || dmaBusy(1) || dmaBusy(2) || dmaBusy(3)) {}
    DMA_SRC(0) = (u32)(l + 1); DMA_DEST(0) = 0x4000400; DMA_CR(0) = DMA_FIFO | l[0]; while (DMA_CR(0) & DMA_BUSY) {}
}
static void draw_fine(void) {                       // textured lists
    const u8 *b = s_dt[s_slot].b; bool first = true; const int *tex = s_own[s_slot].ok ? s_own[s_slot].tex : NULL; if (!tex) { int k = seat_of(s_slot); if (k < 0) return; tex = s_seat[k].tex; }
    int kind = 5; if (s_mid) for (int p = 0; p < s_dt[s_slot].np; p++) if (s_dt[s_slot].part[p].kind == 7) kind = 7;
    for (int p = 0; p < s_dt[s_slot].np; p++) {
        const HkaPart *q = &s_dt[s_slot].part[p]; if (q->kind != kind) continue;
        const u32 *l = (const u32 *)(b + q->off); const u8 *map = (const u8 *)(l + q->nwords); u32 t = *(const u32 *)(map + ((s_nb + 3) & ~3));
        if (first && s_holdOn) { at_bone(s_hand); draw_held(); }
        first = false; slots_set(map);
        glBindTexture(GL_TEXTURE_2D, t < DTEX ? tex[t] : 0); fig_list(l); MATRIX_RESTORE = BASE;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}
static void draw_plain(void);
static void draw_pose(const s16 *fr) {
    if (s_nb > 128) return;
    cpuStartTiming(2); pose_prepare(fr); MATRIX_STORE = BASE;
    if (s_fine) { draw_fine(); s_fine = false; } else draw_plain();
    g_actUs += timerTicks2usec(cpuEndTiming());
}
static void draw_plain(void) {
    for (int p = 0; p < s_np; p++) {                 // rigid pieces: heads, things
        int k = s_part[p].kind, x = s_tex[s_slot]; if (k == 3 || k == (x ? 2 : 1)) continue;
        at_bone(s_part[p].bone); if (k == 1) glBindTexture(GL_TEXTURE_2D, x);
        fig_list((const u32 *)(s_buf + s_part[p].off)); if (k == 1) glBindTexture(GL_TEXTURE_2D, 0);
    }
    if (s_holdOn) { at_bone(s_hand); draw_held(); }
    MATRIX_RESTORE = BASE;
    for (int p = 0; p < s_np; p++) if (s_part[p].kind == 3) { const u32 *l = (const u32 *)(s_buf + s_part[p].off); slots_set((const u8 *)(l + s_part[p].nwords)); fig_list(l); MATRIX_RESTORE = BASE; }
}

ARM_CODE ITCM_CODE __attribute__((noinline)) static void pose_mix(s16 *o, const s16 *a, const s16 *b, int mix) {
    for (int i = s_nb; i > 0; i--) {
        for (int k = 0; k < 3; k++) { int d = (*b++ - *a) << 17 >> 17; *o++ = (s16)(*a++ + ((d * mix) >> 8)); }      // angles: 32768 = 360 deg, shortest way round
        for (int k = 0; k < 3; k++) { int d = *b++ - *a; *o++ = (s16)(*a++ + ((d * mix) >> 8)); }
    }
}
// A clip with bit 1 in its loop byte is packed (tools/mkgameactors.py): u8 number of turning bones, u8 number of moving bones, their numbers, (even), one whole
// pose, then per picture only the bones that change. A figure moves about half of its bones; the fingers and the clothes stand still.
static void clip_pose(const HkaClip *c, int t256, s16 *o) {
    int fi = t256 >> 8, mix = t256 & 255, fj = fi + 1;
    if (c->loop & 1) { fi %= c->nframes; fj %= c->nframes; }
    else { if (fi >= c->nframes) fi = fj = c->nframes - 1; else if (fj >= c->nframes) fj = c->nframes - 1; }
    if (fi == fj) mix = 0;
    const u8 *q = s_buf + c->off;
    if (!(c->loop & 2)) {
        const s16 *a = (const s16 *)q + fi * s_nb * 6;
        if (mix) pose_mix(o, a, (const s16 *)q + fj * s_nb * 6, mix); else memcpy(o, a, s_nb * 12);
        return;
    }
    int nr = q[0], nt = q[1]; const u8 *ix = q + 2; const s16 *base = (const s16 *)(q + ((2 + nr + nt + 1) & ~1));
    memcpy(o, base, s_nb * 12);
    const s16 *fr = base + s_nb * 6, *a = fr + fi * (nr + nt) * 3, *b = fr + fj * (nr + nt) * 3;
    for (int i = 0; i < nr; i++) { s16 *d = o + ix[i] * 6; for (int k = 0; k < 3; k++, a++, b++) { int e = (*b - *a) << 17 >> 17; d[k] = (s16)(*a + ((e * mix) >> 8)); } }
    ix += nr;
    for (int i = 0; i < nt; i++) { s16 *d = o + ix[i] * 6 + 3; for (int k = 0; k < 3; k++, a++, b++) d[k] = (s16)(*a + (((*b - *a) * mix) >> 8)); }
}
// From one movement to the next the figure goes over softly (the original mixes 8 of its 30 pictures a second): the old clip's pose is kept and fades out.
// g_actorWho: who is drawn (several monsters share a slot); walk and run fade step for step.
int g_actorWho; extern volatile int g_vbl;
static struct { const u8 *buf; int t, oldT, start, seen; u8 clip, old, len; } s_go[4 + 16];
static bool gait(const HkaClip *c) { return !strncmp(c->name, "walk", 4) || !strncmp(c->name, "run", 3); }
// call with the matrix at the figure's feet; clip index and place in the clip in 1/256 pictures
void actor_draw_at(int clip, int t256) {
    if (!s_buf || s_nb > 96) return;
    s_hand = s_nb == 71 ? 35 : 32; s_holdOn = s_held && s_slot == 0 && (s_nb == 71 || s_nb == 36);   // James, Maria
    if (clip < 0 || clip >= s_nc) clip = 0;
    static s16 now[96 * 6], was[96 * 6]; const HkaClip *c = &s_clip[clip];
    clip_pose(c, t256, now); const s16 *fr = now;
    int w = g_actorWho ? g_actorWho : s_slot; g_actorWho = 0;
    if (w < 20) {
        __typeof__(s_go[0]) *g = &s_go[w];
        if (g->buf != s_buf || (unsigned)(g_vbl - g->seen) > 12) { g->buf = s_buf; g->clip = clip; g->len = 0; }
        else if (g->clip != clip) {
            const HkaClip *o = &s_clip[g->clip]; bool soft = (o->loop & 1) && (c->loop & 1);
            g->old = g->clip; g->oldT = g->t; g->clip = clip; g->start = g_vbl; g->len = soft ? 16 : 8;
        }
        g->t = t256; g->seen = g_vbl; int d = g_vbl - g->start + VBL_PER_FRAME;
        if (g->len && d < g->len) {
            const HkaClip *o = &s_clip[g->old]; if (gait(o) && gait(c) && o->nframes == c->nframes) g->oldT = t256;
            clip_pose(o, g->oldT, was); pose_mix(now, was, now, d * 256 / g->len);
        } else g->len = 0;
    }
    draw_pose(fr);
    s_holdOn = false;
}
// the same with a running time in 1/60 s
void actor_draw(int clip, int time60) {
    if (!s_buf) return;
    const HkaClip *c = &s_clip[clip >= 0 && clip < s_nc ? clip : 0];
    actor_draw_at(clip, c->nframes > 1 ? (int)((long)time60 * c->fps * 256 / 60) : 0);   // the clips have 10-30 poses a second, those between are mixed
}

// draw a pose given as nb x { s16 rot[3], s16 offset[3] } (staged scenes, demo.c)
int actor_bones(void) { return s_buf ? s_nb : 0; }
void actor_draw_pose(const s16 *fr) {
    if (!s_buf) return;
    draw_pose(fr);
}
void actor_free(void) { tex_drop(s_slot); det_free(s_slot); buf_free(s_buf); s_buf = NULL; s_nb = s_np = s_nc = 0; }
// exact clip name or -1; length in 1/60 s
int actor_clip_find(const char *name) {
    for (int i = 0; i < s_nc; i++) if (!strncmp(s_clip[i].name, name, 11)) return i;
    return -1;
}
int actor_clip_poses(int c) { return c >= 0 && c < s_nc ? s_clip[c].nframes : 1; }
int actor_clip_len(int c) { return c >= 0 && c < s_nc && s_clip[c].fps ? s_clip[c].nframes * 60 / s_clip[c].fps : 0; }

bool actor_is_maria(void) { int s = s_slot; actor_slot(0); bool m = s_nb == 36; actor_slot(s); return m; }
