// HIKARI DEMAKE KIT engine - staged scenes: NAME.hds from converter/hdkscene.py (format there). GPL-3.0-or-later.
// The file is read in order, one block (3 frames of 1/30 s) ahead: camera, places, and delta-packed poses. Rules (from the
// open 3DS port): the figure's rotation is always half a turn, the motion turns the root bone; a cut never blends.
#include "hdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

extern volatile int g_vbl;
#define MAXCH 8
typedef struct __attribute__((packed)) { s16 eye[3], at[3], roll; u16 fov; } CamRec;
typedef struct __attribute__((packed)) { s16 p[3]; u16 flags; } PosRec;
typedef struct { int nb, nt; u8 tr[96]; s16 *pose[2]; u8 noblend[2]; int slot; bool own; } Ch;
static int s_james;
bool g_demoOn; char g_demoName[16];           // name of the running scene
static FILE *s_f; static Ch s_c[MAXCH]; static int s_nch, s_n, s_v0, s_frame, s_block;
static u8 *s_buf[2]; static int s_cur;                 // raw block k and k + 1
static int s_voice, s_vstart; static bool s_full, s_voiceOn, s_done;
static fx s_off[3];                                    // scene origin - room origin
static s16 s_msgStart; static int s_nmsg, s_msgCur; static u16 (*s_msgT)[2];
#define BUFSZ 9000

static bool read_block(int w) {                        // next block into buffer w, poses into pose[w] (from the other one)
    u16 n; Ch *c;
    for (int i = 0; i < s_nch; i++) { c = &s_c[i]; memcpy(c->pose[w], c->pose[w ^ 1], c->nb * 12); c->noblend[w] = 0; }
    if (!s_f || fread(&n, 2, 1, s_f) != 1 || n > BUFSZ || fread(s_buf[w], 1, n, s_f) != n) return false;
    u8 *p = s_buf[w] + 3 * (sizeof(CamRec) + s_nch * sizeof(PosRec));
    for (int i = 0; i < s_nch; i++) {
        c = &s_c[i]; u8 m = *p++; c->noblend[w] = m >> 7;
        if (!(m & 1)) continue;
        u8 *mask = p; p += (c->nb + 7) / 8;
        for (int b = 0; b < c->nb; b++) if (mask[b >> 3] >> (b & 7) & 1) { memcpy(&c->pose[w][b * 6], p, 6); p += 6; }
        for (int k = 0; k < c->nt; k++) { memcpy(&c->pose[w][c->tr[k] * 6 + 3], p, 6); p += 6; }
    }
    return true;
}

int g_demoFog;      // m: a scene that looks farther than its room's fog lets through
static int s_t0, s_last, s_hold, s_lost;               // the clock of a scene waits for its first pictures, and for a long read later on
static bool start(const char *name, bool full) {
    demo_stop(); snprintf(g_demoName, sizeof g_demoName, "%s", name);
    char path[64]; snprintf(path, sizeof path, "nitro:/demo/%s.hds", name);
    s_t0 = g_vbl; s_f = fopen(path, "rb"); if (!s_f) { log_add("  scene %s did not open\n", name); return false; }
    g_demoFog = !strcmp(name, "end_rebirth_d") ? 45 : 0;     // the boat seen from 17 m and more: over the lake's 12 m of fog there would be nothing to see
    setvbuf(s_f, NULL, _IOFBF, 8192);
    struct __attribute__((packed)) { char m[4]; u16 n; u8 nch, z; s16 voice, vstart; s32 org[3]; s16 msg; u16 nmsg; } h;
    if (fread(&h, sizeof h, 1, s_f) != 1 || memcmp(h.m, "HDS2", 4) || h.nch > MAXCH) { demo_stop(); return false; }
    s_nch = h.nch; s_n = h.n; s_voice = h.voice; s_vstart = h.vstart; s_msgStart = h.msg; s_nmsg = h.nmsg; s_msgCur = -1;
    s_msgT = malloc(4 * h.nmsg + 4); fread(s_msgT, 4, h.nmsg, s_f);
    char model[MAXCH][24];
    for (int i = 0; i < s_nch; i++) {
        u8 q[28]; fread(q, 1, 28, s_f); memcpy(model[i], q, 24); model[i][23] = 0;
        s_c[i].nb = q[24]; s_c[i].nt = q[25]; s_c[i].slot = 4 + i;
        for (int k = 0; k < 2; k++) s_c[i].pose[k] = calloc(s_c[i].nb, 12);
    }
    int t = 0; for (int i = 0; i < s_nch; i++) { fread(s_c[i].tr, 1, s_c[i].nt, s_f); t += s_c[i].nt; }
    if (t & 3) fseek(s_f, 4 - (t & 3), SEEK_CUR);
    for (int k = 0; k < 2; k++) s_buf[k] = malloc(BUFSZ);
    s_james = -1; for (int i = 0; i < s_nch; i++) if (s_james < 0 && (strstr(model[i], "jms") || !strncmp(model[i], "player", 6))) s_james = i;
    for (int i = 0; i < s_nch; i++) {
        int same = -1; for (int k = 0; k < i; k++) if (!strcmp(model[k], model[i])) same = k;
        if (same >= 0) { s_c[i].slot = s_c[same].slot; s_c[i].own = s_c[same].own; continue; }
        actor_slot(s_c[i].slot); actor_load(model[i]); s_c[i].own = actor_own(); actor_slot(0);
    }
    const Tile *rt = tile_of(g_room.name);
    float o[3] = { rt ? rt->ox : 0, rt ? rt->oy : 0, rt ? rt->oz : 0 };
    for (int k = 0; k < 3; k++) s_off[k] = (fx)((h.org[k] / 100.0f - o[k]) * 4096);
#ifdef HDK_GAME
    { void figlight_scene(const char *, const fx *); figlight_scene(name, s_off); }
#endif
    s_cur = 0; s_block = 0; s_frame = 0; read_block(0); read_block(1);
    s_full = full; s_voiceOn = s_done = false; s_v0 = s_last = g_vbl; s_hold = 4; g_demoOn = true;
    { int n = 0; for (int i = 0; i < s_nch; i++) { actor_slot(s_c[i].slot); if (!actor_ready()) n++; actor_slot(0); } if (full) log_add("  scene %s: %d figures, %d missing, read in %d ms", name, s_nch, n, (g_vbl - s_t0) * 1000 / 60); }
    demo_tick();
    return true;
}
bool demo_start(const char *name) { return start(name, false); }
bool demo_start_full(const char *name) { return start(name, true); }
int demo_frame(void) { return s_frame; }
bool demo_done(void) { return !g_demoOn || s_done; }

void demo_stop(void) {
    if (g_demoOn && s_full) { if (s_voiceOn) audio_stop(); ui_dialog_clear(); if (s_lost) log_add("  the scene waited %d ms for the card\n", s_lost * 1000 / 60); s_lost = 0; }
    g_demoOn = false;
#ifdef HDK_GAME
    { void figlight_scene(const char *, const fx *); figlight_scene(NULL, NULL); }
#endif
    if (s_f) fclose(s_f);
    s_f = NULL;
    for (int i = 0; i < s_nch; i++) {
        for (int k = 0; k < 2; k++) { free(s_c[i].pose[k]); s_c[i].pose[k] = NULL; }
        actor_slot(4 + i); actor_free(); actor_slot(0);
    }
    for (int k = 0; k < 2; k++) { free(s_buf[k]); s_buf[k] = NULL; }
    free(s_msgT); s_msgT = NULL; s_nch = 0;
}
void demo_pause(int vbls) { s_v0 += vbls; }

extern fx g_lampPos[3]; extern int g_lampDir[3]; void lamp_body(void);
void demo_tick(void) {
    if (!g_demoOn) return;
    // Its figures and the pieces of the room come from the card after the start: the clock ran on meanwhile, and a slow card swallowed the first shots.
#ifdef DEMO_SLOW                                     // tests: a card that needs four seconds more
    if (s_hold == 3) { for (int i = 0; i < 240; i++) swiWaitForVBlank(); }
#endif
#ifdef DEMO_OLDCLOCK
    if (s_hold > 0) s_hold--;
#else
    if (s_hold > 0) { s_v0 = g_vbl; if (!--s_hold && s_full) log_add(", first picture after %d ms\n", (g_vbl - s_t0) * 1000 / 60); s_lost = 0; }
    else if (g_vbl - s_last > 20 && !s_voiceOn) { s_v0 += g_vbl - s_last - 3; s_lost += g_vbl - s_last - 3; }
#endif
    s_last = g_vbl;
    int f = (g_vbl - s_v0) / 2;
    if (f < 0) f = 0;
    if (s_full) {
        if (s_voice >= 0 && !s_voiceOn && f >= s_vstart) {
            char v[16]; snprintf(v, sizeof v, "v%03d", s_voice); s_voiceOn = true; audio_play(v);
        }
        if (f >= s_n && !(s_voiceOn && audio_playing())) s_done = true;
#ifdef HDK_GAME
        int cur = -1; for (int i = 0; i < s_nmsg; i++) if (f >= s_msgT[i][0] && f < s_msgT[i][1]) cur = i;
        if (cur != s_msgCur) { s_msgCur = cur; if (cur >= 0) game_caption(s_msgStart + cur); else ui_dialog_clear(); }
#endif
    }
    if (f >= s_n) f = s_n - 1;
    s_frame = f;
#ifdef HDK_EVLOG
    { extern u32 g_actUs; extern int g_stage[4], g_dbgMost; static u32 au, am; static int fn, fv; au += g_actUs; if (g_actUs > am) am = g_actUs; g_actUs = 0;      // speed of the scene, for the tests
      if (++fn == 20) { char l[40]; snprintf(l, sizeof l, "f%d %dfps a%lu M%d F%d O%d  ", f, 1200 / (g_vbl - fv > 0 ? g_vbl - fv : 1), au / 20, g_dbgMost, g_stage[0], g_stage[1]); ui_touch_text(6, 0, l); snprintf(l, sizeof l, "lamp %d %d %d  %d %d %d  ", (int)g_lampPos[0] / 41, (int)g_lampPos[1] / 41, (int)g_lampPos[2] / 41, g_lampDir[0], g_lampDir[1], g_lampDir[2]); ui_touch_text(8, 0, l); fn = 0; fv = g_vbl; au = am = 0; } }
#endif
    for (int guard = 0; s_block < f / 3 && guard < 40; guard++) { s_cur ^= 1; s_block++; read_block(s_cur ^ 1); }
}

fx g_lampPos[3]; int g_lampDir[3], g_lampAt;          // James' flashlight in a scene: place in the room, direction, when (g_vbl)
static const CamRec *cam_rec(void) {
    int k = s_frame - s_block * 3; if (k < 0) k = 0; if (k > 2) k = 2;
    return (const CamRec *)(s_buf[s_cur] + k * (sizeof(CamRec) + s_nch * sizeof(PosRec)));
}
#ifdef HDK_OVER
int g_plain[16][8], g_plainPx[16];      // tests: pictures with this person on the screen, [1 + why] simple for what reason
int g_figAt[8];                    // tests: polygons after each figure
#endif
int g_dbgMost; extern bool g_actorTight; extern int g_lastPolys; int g_demoRoll;                      // tilt of the scene camera, 32768 = 360 degrees
bool g_demoClear;                  // walls 1 to 2 m before the camera (the gap at the fire escape): the drifting fog, a flat layer over the whole picture, made them look transparent
void demo_camera(void) {
    const CamRec *c = cam_rec();
    g_demoClear = !strncmp(g_demoName, "tobira", 6) && !(g_demoName[7] == 'a' && s_frame > s_n - 12);      // the last look of the first part goes into the open: there it stays
    g_e.ex = CM2FX(c->eye[0]) + s_off[0]; g_e.ey = CM2FX(c->eye[1]) + s_off[1]; g_e.ez = CM2FX(c->eye[2]) + s_off[2];
    g_e.tx = CM2FX(c->at[0]) + s_off[0]; g_e.ty = CM2FX(c->at[1]) + s_off[1]; g_e.tz = CM2FX(c->at[2]) + s_off[2];
    g_demoRoll = c->roll;
    int f = c->fov & 0x7fff; g_e.fovy = f < DEG(8) ? DEG(8) : f > DEG(100) ? DEG(100) : f;
}
void demo_draw(void) {
    const PosRec *pr = (const PosRec *)(cam_rec() + 1);
    int mix = (s_frame - s_block * 3) * 256 / 3;
    static s16 tmp[96 * 6];
    // Who gets the close-up figure (the way Super Mario 64 swaps Mario's model): the biggest on the screen first, two at most; a figure that
    // is small in the picture keeps the plain one. Screen height = 1.75 m seen through the scene's lens.
    int big[2] = { -1, -1 }, bpx[2] = { 0, 0 }; static u8 was; u8 now = 0; int hz = isin(g_e.fovy / 2), hc = icos(g_e.fovy / 2);
    for (int i = 0; i < s_nch; i++) if ((pr[i].flags & 1) && !s_c[i].own && actor_has_fine(s_c[i].slot)) {      // (a teddy bear without such a file took the place of James: lau_damasu, 2026-12-28)
        fx dx = CM2FX(pr[i].p[0]) + s_off[0] - g_e.ex, dy = CM2FX(pr[i].p[1]) + s_off[1] + FX(1.2) - g_e.ey, dz = CM2FX(pr[i].p[2]) + s_off[2] - g_e.ez;
        float d = sqrtf((float)dx * dx + (float)dy * dy + (float)dz * dz) / 4096.0f; if (d < .3f) d = .3f;
        int px = (int)(168.0f * hc / (d * hz)); 
#ifdef HDK_OVER
        { extern int g_plainPx[16]; if (i < 16) g_plainPx[i] = px; }
#endif
        if (px < (was >> i & 1 ? 42 : 50)) continue;
        if (px > bpx[0]) { big[1] = big[0]; bpx[1] = bpx[0]; big[0] = i; bpx[0] = px; } else if (px > bpx[1]) { big[1] = i; bpx[1] = px; }
    }
    // the frame hit the 2048 polygons (part of a figure would be missing): one detailed figure less until the next cut
    static int most = 4, full;      // 4 both in full, 3 the second with its lighter mesh, 2 both lighter, 1 one lighter and one plain, 0 plain
    static u8 wasFull; u8 nowFull = 0; extern int g_dbgMost; g_dbgMost = most * 10 + g_actorTight; static fx le[3]; fx far1 = abs(g_e.ex - le[0]) + abs(g_e.ey - le[1]) + abs(g_e.ez - le[2]); le[0] = g_e.ex; le[1] = g_e.ey; le[2] = g_e.ez;
    static bool glass, glassPlain; if (s_frame < 3 || far1 > FX(.8)) { most = 4; full = 0; glassPlain = false; }         // a new shot: start again with both
    extern int g_lastCut, s_figPolys; bool starved = g_lastCut && g_actorTight && g_lastPolys > 1850 && s_figPolys > 1150 && g_lastPolys - s_figPolys < 600;      // the figures leave no room for the walls behind them
    // (the figures are drawn first: a full picture only costs far pieces of the room, unless the figures themselves fill it)
    if ((g_lastPolys > 2036 && s_figPolys > (most > 2 ? 700 : 1500)) || starved || (most > 2 && g_lastCut && g_lastPolys > 1850 && s_figPolys > 800)) { full += most > 2 ? 31 : starved ? 8 : 1; if (full > 30 && most > 0) { if (most == 2 && glass && !glassPlain) glassPlain = true; else most--; full = 0; } }      // to the lighter meshes at once (hardly seen), to the simple figures only when it lasts
    else if (full) full--;
#ifdef HDK_SIMPLE
    most = 0;      // tests: every figure with its simple model
#endif
    const bool glassWas = glass; glass = false;                                         // (somebody stands before a mirror: the pictures in it become simple before the people do)
    if (most < 2) big[1] = -1;
    if (most < 1) big[0] = -1;
    for (int i = 0; i < s_nch; i++) {
        Ch *c = &s_c[i];
        if (!(pr[i].flags & 1)) continue;
        actor_slot(c->slot);
        if (actor_bones() == c->nb && c->nb <= 96) {
            const s16 *a = c->pose[s_cur], *b = c->pose[s_cur ^ 1], *fr = a;
            if (mix > 0 && !c->noblend[s_cur ^ 1]) {
                for (int k = 0; k < c->nb * 6; k++) {
                    int d = b[k] - a[k];
                    if (k % 6 < 3) { d &= 32767; if (d > 16383) d -= 32768; }
                    tmp[k] = (s16)(a[k] + ((d * mix) >> 8));
                }
                fr = tmp;
            }
            fx X = CM2FX(pr[i].p[0]) + s_off[0], Y = CM2FX(pr[i].p[1]) + s_off[1], Z = CM2FX(pr[i].p[2]) + s_off[2]; bool det = i == big[0] || i == big[1] || (c->own && (most > 1 || c->nb < 8 || actor_has_mid()));      // (a monster keeps its skin only while there is room; keys and doors always)
            bool fine = actor_fine(det); if (fine && !c->own) now |= 1 << i;
            if (c->own && most < 3) actor_mid(true);
            if (det && !c->own) { int px = bpx[i != big[0]]; bool f = px >= (wasFull >> i & 1 ? 104 : 120) && most >= (i == big[0] ? 3 : 4); if (f) nowFull |= 1 << i; actor_mid(!f); }
            u32 lit = actor_lit(X, Y, Z, false);
            glPushMatrix(); glTranslatef32(X, Y, Z);
            glRotateYi(16384);
            glBindTexture(GL_TEXTURE_2D, 0); 
            glPolyFmt(POLY_ALPHA(31) | actor_cull() | POLY_FOG | POLY_ID(3) | lit);
            actor_draw_pose(fr); if (i == s_james) lamp_body();
#ifdef HDK_OVER
            { extern int g_plain[16][8], g_plainPx[16]; int actor_why(void); static int pv; while (GFX_STATUS & (1 << 27)) {} int q = GFX_POLYGON_RAM_USAGE, w = fine ? 0 : actor_why() == 4 && det ? 5 - 1 : actor_why() == 4 ? 1 : actor_why() == 2 ? 2 : 3; if (!i) pv = 0; if (q > pv + 8 && i < 16 && c->nb > 20 && !c->own && g_plainPx[i] >= 50) { g_plain[i][0]++; g_plain[i][1 + w]++; g_plain[i][6] = c->nb; g_plain[i][7] = c->slot; } pv = q; }
            { extern int g_figAt[8]; int actor_why(void); while (GFX_STATUS & (1 << 27)) {} if (i < 8) g_figAt[i] = GFX_POLYGON_RAM_USAGE | most << 16 | det << 20 | actor_why() << 24; extern int g_camDbg[4]; if (det && !c->own && actor_why() == 3) g_camDbg[3]++; }
#endif
            glPopMatrix(1);
            u32 lg = lit; if (glassWas && glassPlain && !c->own) lg = actor_lit(X, Y, Z, false);      // (the simple figure has its colours as material: other light)
            if (!c->own && mirror_push(X, Y, Z)) {                // the picture in the glass, with the lighter mesh
                glass = true; actor_fine(det && !glassPlain); actor_mid(true); glTranslatef32(X, Y, Z); glRotateYi(16384);
                glBindTexture(GL_TEXTURE_2D, 0); glPolyFmt(POLY_ALPHA(31) | mirror_cull() | POLY_FOG | POLY_ID(3) | lg);
                actor_draw_pose(fr); glPopMatrix(1);
            }
            fx q[3]; int d[3];
            if (i == s_james && actor_lamp(q, d)) {               // the figure stands half turned
                g_lampPos[0] = X - q[0]; g_lampPos[1] = Y + q[1]; g_lampPos[2] = Z - q[2]; g_lampDir[0] = -d[0]; g_lampDir[1] = d[1]; g_lampDir[2] = -d[2]; g_lampAt = g_vbl;
            }
        }
        actor_slot(0);
    }
    was = now; wasFull = nowFull;
}
