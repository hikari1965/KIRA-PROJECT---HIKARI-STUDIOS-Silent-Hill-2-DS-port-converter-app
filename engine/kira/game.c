// HIKARI DEMAKE KIT - host for the 3DS port's event + program layer (sh23ds events.c / prog*.c, GPL-3.0) on the DS engine.
// The port's code decides what happens (flags, items, doors, puzzles, saves); this file gives it the DS services it asks for:
// messages, panels, stills, fades, places, staged scenes, save screen, items. GPL-3.0-or-later.
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <malloc.h>
#include "hdk.h"
#include "events.h"
#include "prog.h"
#include "prog_int.h"
#include "demoseq.h"
extern volatile int g_vbl;
#define DT (VBL_PER_FRAME / 60.0f)

// ---- places: stage units (500 per metre, y and z turned over) <-> room fixed point -----------------------------
static const Tile *here(void) { const Tile *t = tile_of(g_room.name); static Tile z; return t ? t : &z; }
static float wx(void) { return (here()->ox + g_e.pl.x / 4096.0f) * 500; }
static float wy(void) { return -(here()->oy + g_e.pl.y / 4096.0f) * 500; }
static float wz(void) { return -(here()->oz + g_e.pl.z / 4096.0f) * 500; }
static float yaw_of(int a) { return a * 6.2831853f / 32768.0f; }
static int ang_of(float y) { return (int)lroundf(y * 32768.0f / 6.2831853f) & 32767; }
static const char *alias(const char *m) { return !strcmp(m, "ca10") || !strcmp(m, "ca14") ? "ca11" : m; }

static bool s_on, s_begun;                  // events of this room come from the tables; a stage was entered
static int s_keys;                          // buttons held this frame
static int s_weapon, s_clip[3];             // equipped item; rounds in handgun, shotgun, rifle
static float s_wallAp; static int s_wallW;

static bool goto_place(const char *map, const float p[3], int angle) {
    const Tile *t = map && map[0] ? tile_of(alias(map)) : NULL;
    if (!t) t = tile_at(ev_glb_crd() == 2 ? "cb" : "", p[0] / 500, -p[2] / 500);
    if (t) { const char *st = tile_stack(t->name, -p[1] / 500); if (st) t = tile_of(st); }
    if (!t || !room_exists(t->name)) return false;
    return engine_goto_room(t->name, true, (fx)((p[0] / 500 - t->ox) * 4096), (fx)((-p[1] / 500 - t->oy) * 4096),
                            (fx)((-p[2] / 500 - t->oz) * 4096), angle);
}

// ---- messages: pages split by '\f', lines by '\n' ('|' for the DS text box) ------------------------------------
static bool s_panelDirty; static char s_text[1100]; static char *s_page, *s_next; static const char *s_rest; static bool s_saveAfter;
static void show_page(void) {
    s_next = strchr(s_page, '\f'); if (s_next) *s_next++ = 0;
    for (char *c = s_page; *c; c++) if (*c == '\n') *c = '|';
    s_rest = ui_dialog("", s_page);
}
static void show_message(const char *t) {
    if (!t) return;
    t = ev_msg_expand(t); snprintf(s_text, sizeof s_text, "%s", t); s_page = s_text; show_page();
}
static bool message_tick(int down) {        // true while a message is up
    if (!s_page) return false;
    if (!(down & (KEY_A | KEY_B | KEY_TOUCH))) return true;
    if (s_rest) { s_rest = ui_dialog("", s_rest); return true; }
    if (s_next && *s_next) { s_page = s_next; show_page(); return true; }
    s_page = NULL; ui_dialog_clear(); s_panelDirty = true;       // an event may have changed the map
    return true;                            // this press belongs to the message
}
void game_caption(int msg) {
    const char *t = ev_stage_message(msg); if (!t) { ui_dialog_clear(); return; }
    static char b[400]; snprintf(b, sizeof b, "%s", ev_msg_expand(t));
    for (char *c = b; *c; c++) if (*c == '\n' || *c == '\f') *c = '|';
    ui_caption("", b);
}

// ---- fade: only the 3D layer gets darker, text stays readable ---------------------------------------------------
static volatile int s_fade; static int s_fadeTo;                // 0 clear .. 32 black
extern bool g_sheetOn; extern int g_sheetDbg;
static void fade_apply(void) { }                       // the registers are written in the vertical blank (fogsheet_vbl)
int game_fade(void) { return s_fade; }
// A way into another place: the steps over a black screen while the room comes in, and on until everything there is ready (loading.c).
static int s_wayOut; static bool s_wayDbg; int g_loadShow;                // pictures that are drawn behind the steps at the end: the scene that begins there loads its figures in them
void game_way_begin(const char *to) {
    if (g_loadStay || loading_on()) return;
    int w = s_wayDbg ? 0 : loading_way(g_room.name, to); s_wayDbg = false; if (!w && s_fade < 32) return;      // the opening's own hops inside the forest stay as they are
    s_fade = s_fadeTo = 32; loading_start(w);
}
void game_way_end(void) { if (loading_on()) g_loadStay = 1; else { if (s_fade == 32) s_fadeTo = 0; loading_stop(); } }
static bool way_tick(void) {
    if (g_loadStay) {
        bool eye = g_e.mode == CAM_FLY || g_e.mode == CAM_ROOM, all = room_all_in(eye ? g_e.ex : g_e.pl.x, eye ? g_e.ez : g_e.pl.z) && !room_ready_busy(); s_fade = s_fadeTo = 32;
        if (loading_more(all)) { g_loadStay++; return true; }
        log_add("  steps before %s: %d pictures\n", g_room.name, g_loadStay); g_loadStay = 0; s_wayOut = 4; s_fadeTo = 0; return false;
    }
    if (s_wayOut && !--s_wayOut) loading_stop();
    return false;
}
static void h_fade(int type) {
    if (type == 1 || type == 2) s_fadeTo = 32;
    else if (type == 3) s_fade = s_fadeTo = 32;
    else if (type == 4) s_fadeTo = 0;
    else if (type == 5) s_fade = s_fadeTo = 0;
}
bool game_fading(void) { return s_fade > 0; }
// a puzzle's own close-up: PC units, lens 448 = the usual one; NULL: the room's camera again
void p_eye(const float e[3], const float a[3], float lens) {
    extern int g_scriptFov; g_scriptEyeOn = e != NULL; if (!e) { g_scriptFov = 0; roadcam_reset(); cams_update(true); return; }
    const Tile *t = tile_of(g_room.name); if (!t) { g_scriptEyeOn = false; return; }
    const float o[3] = { t->ox, t->oy, t->oz };
    for (int i = 0; i < 3; i++) { float s = i ? -1 : 1; g_scriptEye[i] = (int)((s * e[i] / 500 - o[i]) * 100); g_scriptEye[3 + i] = (int)((s * (e[i] + (a[i] - e[i]) * 2) / 500 - o[i]) * 100); }
    g_scriptFov = (int)(2 * atanf(224 / lens) * (32768 / 6.2831853f));
}
static bool h_fade_done(void) { return s_fade == s_fadeTo; }

bool h_sheet(const char *); void h_sprite(const float xy[4][2], const float uv[4], float alpha); void sheet_flush(void);
// ---- stills, panels ---------------------------------------------------------------------------------------------
static bool s_pic; static char s_panel[600];
static bool h_picture(const char *name) {
    if (!name) { if (s_pic) { pic_hide(); s_pic = false; g_scriptBlank = false; s_panelDirty = true; } return false; }
    g_scriptBlank = true; render_frame();
    if (!pic_show(name)) { if (!s_pic) g_scriptBlank = false; return false; }
    s_pic = true; s_panelDirty = true; return true;
}
static void h_panel(const char *t) {
    if (!t) t = "";
    if (strncmp(t, s_panel, sizeof s_panel - 1)) { snprintf(s_panel, sizeof s_panel, "%s", t); s_panelDirty = true; }
}

// ---- staged scenes: the port's step strings (demoseq.h) ---------------------------------------------------------
static struct { int id; const char *p; bool scene, skip; int hold, t0; } q;
static struct { bool on, voiced; int voice, msg, n, cur, v0, stage; u16 t[64][2]; } k;     // voice with captions, no script
static bool track_start(const char *key) {
    char path[64]; snprintf(path, sizeof path, "nitro:/demo/%s.voc", key);
    FILE *f = fopen(path, "rb"); if (!f) return false;
    struct { char m[4]; s32 voice, msg; u32 n; } h;
    bool ok = fread(&h, 16, 1, f) == 1 && !memcmp(h.m, "VOC1", 4);
    if (ok) { k.voice = h.voice; k.msg = h.msg; k.n = h.n > 64 ? 64 : h.n; fread(k.t, 4, k.n, f); }
    fclose(f); if (!ok) return false;
    k.on = true; k.cur = -1; k.v0 = g_vbl; k.stage = ev_stage(); k.voiced = false;
    if (k.voice >= 0) { char v[16]; snprintf(v, sizeof v, "v%03d", k.voice); k.voiced = audio_play(v); }
    return true;
}
static void track_stop(void) { if (!k.on) return; k.on = false; if (k.voiced) audio_stop(); ui_dialog_clear(); }
static void track_tick(void) {
    if (!k.on) return;
    if (ev_stage() != k.stage) { track_stop(); return; }
    int f = (g_vbl - k.v0) / 2, cur = -1;
    for (int i = 0; i < k.n; i++) if (f >= k.t[i][0] && f < k.t[i][1]) cur = i;
    if (cur != k.cur) { k.cur = cur; if (cur >= 0) game_caption(k.msg + cur); else ui_dialog_clear(); }
    if ((!k.n || f >= k.t[k.n - 1][1]) && !(k.voiced && audio_playing())) track_stop();
}
bool demo_voice_free(const char *pack, const char *key) { (void)pack; return !g_demoOn && !k.on && track_start(key); }

static bool next_token(char *out, int n) {
    while (*q.p == ' ') q.p++;
    if (!*q.p) return false;
    int i = 0; while (*q.p && *q.p != ' ') { if (i < n - 1) out[i++] = *q.p; q.p++; }
    out[i] = 0; return true;
}
// A scene can play in the room next door (the PC keeps both loaded): go there for it, and back when it is over.
static char s_backRoom[24]; static Pose s_backPose;
static void scene_back(void) {
    if (!s_backRoom[0]) return;
    engine_goto_room(s_backRoom, true, s_backPose.x, s_backPose.y, s_backPose.z, s_backPose.angle); s_backRoom[0] = 0;
}
static void scene_room(const char *key) {
    char path[48]; snprintf(path, sizeof path, "nitro:/demo/%s.hds", key); FILE *f = fopen(path, "rb"); if (!f) return;
    u8 h[24]; bool ok = fread(h, 1, 24, f) == 24; fclose(f); if (!ok) return;
    s32 o[3]; memcpy(o, h + 12, 12); float x = o[0] / 100.0f, z = o[2] / 100.0f; const Tile *t = tile_of(g_room.name);
    // In the streets the camera decides, not the scene's zero point (tools/mksceneroom.py). First scene in the town: zero point in cb04, all of the picture in cb05,
    // where the story has just put James and the monster; the change of room threw the monster away (seen on a DSi, 2026-12-25).
    if (g_room.name[0] == 'c' && (f = fopen("nitro:/events/sceneroom.txt", "r"))) {
        char l[64], k_[24]; float a, b; while (fgets(l, sizeof l, f)) if (sscanf(l, "%23s %f %f", k_, &a, &b) == 3 && !strcmp(k_, key)) { x = a; z = b; break; }
        fclose(f);
    }
    if (!t || (x > t->x0 - 3 && x < t->x1 + 3 && z > t->z0 - 3 && z < t->z1 + 3)) return;
    char pre[3] = { g_room.name[0], g_room.name[1], 0 }; const Tile *n = tile_at(pre, x, z);
    if (!n || n == t || !room_exists(n->name)) return;
    if (!s_backRoom[0]) { strcpy(s_backRoom, g_room.name); s_backPose = g_e.pl; }
    log_add("  scene %s: from %s to %s\n", key, g_room.name, n->name);
    engine_goto_room(n->name, true, (fx)((x - n->ox) * 4096), 0, (fx)((z - n->oz) * 4096), g_e.pl.angle);
}
static bool seq_next(void) {                // starts the next step; false = the sequence is over
    char tok[96];
    while (!q.skip && next_token(tok, sizeof tok)) {
        if (tok[0] == '@') {
            h_picture(NULL); g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame();
            int v = g_vbl; movie_play(tok + 1); k.v0 += g_vbl - v; g_scriptBlank = false; s_panelDirty = true; fade_apply(); continue;
        }
        if (tok[0] == '!') {
            char *c = strchr(tok, ':'); q.hold = c ? atoi(c + 1) : 0; if (c) *c = 0;
            q.t0 = g_vbl; if (track_start(tok + 1)) return true;
            q.hold = 0; continue;
        }
        char *p = tok; const char *key = NULL;
        while (p) {                         // "f15:a|b"
            char *bar = strchr(p, '|'); if (bar) *bar = 0;
            char *c = strchr(p, ':'); int v = atoi(p + 1); bool ok = !c || (p[0] == 'f' ? ev_flag(v) : ev_stage() == v);
            key = c ? c + 1 : p; if (ok) break;
            p = bar ? bar + 1 : NULL;
        }
        h_picture(NULL);
        if (key) scene_room(key);
        if (key && demo_start_full(key)) { q.scene = true; s_fade = s_fadeTo = 0; fade_apply(); return true; }
    }
    return false;
}
static int s_down;
#ifdef HDK_EVLOG
static char s_dbgSeq[64];            // test builds: play this sequence instead ("seq KEY": one scene file by name)
#endif
static bool h_demo(int id) {
    if (id <= 0 || id >= DEMO_COUNT) return true;
    if (q.id != id) { memset(&q, 0, sizeof q); q.p = s_seq[id] ? s_seq[id] : ""; q.id = id;
#ifdef HDK_EVLOG
        if (s_dbgSeq[0]) q.p = s_dbgSeq;
#endif
        if (seq_next()) return false; }
    else {
        if (s_down & KEY_START) q.skip = true;
        if (q.scene) { if (!demo_done() && !q.skip) return false; demo_stop(); q.scene = false; }
        else if (q.hold) { if ((g_vbl - q.t0) / 2 < q.hold && k.on && !q.skip) return false; q.hold = 0; }
        if (seq_next()) return false;
    }
    if (q.skip) track_stop();
    scene_back();
    memset(&q, 0, sizeof q); cams_update(true); s_fade = 32; s_fadeTo = 0; s_panelDirty = true;   // back to the game out of black
    return true;
}

// ---- the rest of the services -----------------------------------------------------------------------------------
static bool h_message_open(void) { return s_page != NULL; }
static void h_se(int id) { sfx_ds(id, 127); }
static void h_player_get(float p[3], float *yaw) { p[0] = wx(); p[1] = wy(); p[2] = wz(); if (yaw) *yaw = yaw_of(g_e.pl.angle); }
static void h_player_set(const float p[3], float yaw) {
    const Tile *t = here(); float x = p[0] / 500, z = -p[2] / 500;
    if (x < t->x0 || x > t->x1 || z < t->z0 || z > t->z1) {
        char pre[3] = { g_room.name[0], g_room.name[1], 0 };
        const Tile *n = tile_at(pre, x, z);
        if (n && n != t && goto_place(n->name, p, ang_of(yaw))) return;
    }
    g_e.pl.x = (fx)((x - t->ox) * 4096); g_e.pl.z = (fx)((z - t->oz) * 4096); g_e.pl.y = (fx)((-p[1] / 500 - t->oy) * 4096);
    g_e.pl.angle = ang_of(yaw); fx fy;
    if (walk_floor(g_e.pl.x, g_e.pl.z, g_e.pl.y + FX(1), &fy)) g_e.pl.y = fy;
    roadcam_reset(); cams_update(true);
}
static bool s_walking;
static bool h_walk_to(float x, float z) {
    if (!s_walking) {
        g_walkQ[0][0] = (int)((x / 500 - here()->ox) * 100); g_walkQ[0][1] = (int)((-z / 500 - here()->oz) * 100);
        g_walkN = 1; g_scriptWalk = true; g_walkPct = 100; s_walking = true; return false;
    }
    if (g_scriptWalk) return false;
    s_walking = false; return true;
}
static bool s_wantSave; static int s_end = -1;
static void h_save_menu(void) { s_wantSave = true; }
static void h_flashlight(bool on) { g_e.light = on; }
static void h_game_end(int e) { s_end = e; }
static void h_damage(float f) { g_jamesHp -= (int)(f * 100); g_enemyHitFlash = 8; }
static bool h_map_mark(int m) { (void)m; return true; }
static void h_figure(int st, float x, float y, float z, float yaw, float delay) {
    enemy_figure(st, x / 500 - here()->ox, -y / 500 - here()->oy, -z / 500 - here()->oz, yaw, delay);
}

// functions of the port's other modules that the programs call
u64 svcGetSystemTick(void) { return (u64)g_vbl * (268111856 / 60); }
int sfx_play_at(int id, float vol, const float pos[3]) {
    float d = hypotf(pos[0] - wx(), pos[2] - wz()); int v = (int)(127 * vol * (d < 1500 ? 1 : 1500 / d)); if (v > 6) sfx_ds(id, v); return 0;
}
void sfx_stop(int id) { sfx_ds_stop(id); }
float combat_hp_max(void) { return 100; }
float combat_wall_hit(int *w) { float a = s_wallAp; *w = s_wallW; s_wallAp = 0; return a; }
void game_attack(float p, int w) { s_wallAp = p; s_wallW = w; }
void enemy_spawn_list(void) { enemy_room(g_room.name); }
void game_kill(int kind) { (void)kind; prog_score_kill(); prog_stat_kill(s_weapon == 4 || s_weapon == 6 || s_weapon == 8 ? 0x10 : 1); }

// the boat: James rows over the water of the lake, no walls (events of the piers go by his place)
bool g_boat; static fx s_boatY;
void boat_embark(void) { g_boat = true; }
void boat_embark_at(float x, float z, float yaw) { float p[3] = { x, wy(), z }; g_boat = true; h_player_set(p, yaw); }
void boat_disembark(void) { g_boat = false; }

bool game_enemy_ok(int cond) {              // story conditions of the enemy list (sh23ds enemy.c, condition_ok)
    int d = prog_action_level();
    if ((d <= 1 && (cond & 1)) || (d == 2 && (cond & 2)) || (d == 3 && (cond & 4))) return false;
    #define F ev_flag
    switch (cond & 0xffc0) {
    case 0x080: return F(67);  case 0x100: return F(91);  case 0x140: return F(146);  case 0x180: return F(68) && !F(70);
    case 0x1c0: return !F(68) || F(70);  case 0x200: return !(F(68) && !F(70));  case 0x380: return F(251) && !F(619);
    case 0x3c0: return !F(482);  case 0x040: return F(43) && !F(251);  case 0x0c0: return F(483);  case 0x240: return F(335);
    case 0x280: return F(365);  case 0x2c0: return !F(329) || F(330);  case 0x300: return F(154) && !F(251);
    case 0x340: return !ev_have_item(55);  case 0x400: return F(154) && (!F(156) || F(157)) && !F(162);
    case 0x440: return F(154) && !F(162);  case 0x480: return !F(99) && !F(101);  case 0x4c0: return F(395);
    case 0x500: return F(413);  case 0x540: return F(446);  case 0x5c0: return F(711);  case 0x600: return F(720);
    default: return true;
    }
    #undef F
}

// ---- items on the touch screen (X opens; up/down, A use, Y mark to combine, R look, B back) ----------------------
static bool s_inv, s_invDirty, s_invNew; static int s_sel, s_mark[2], s_use;
static int inv_list(int *out, int max) { int n = 0; for (int i = 1; i < 86 && n < max; i++) if (ev_item_count(i) > 0 && ev_item_name(i)) out[n++] = i; return n; }
static void first_line(char *b, int n, const char *t) { int i = 0; while (t && t[i] && t[i] != '\n' && t[i] != '\f' && i < n - 1) { b[i] = t[i]; i++; } b[i] = 0; }
int game_opening_items(int row) {                  // the hand-built opening's plain list (before the event tables take over)
    ev_item_text(); int it[80], n = inv_list(it, 80); char nm[28];
    for (int i = 0; i < n && row < 20; i++) { first_line(nm, 27, ev_item_name(it[i])); printf("\x1b[%d;2H%s", row++, nm); }
    return row;
}
static bool is_weapon(int i) { return i == 4 || i == 6 || i == 8 || i == 10 || (i >= 12 && i <= 17); }
static const char *s_itext;                           // what is left of the examined item's text
static void inv_draw(void) {
    int it[80], n = inv_list(it, 80); static ItemRow r[80]; static int sm[2]; static bool open;
    if (s_invNew || !open) open = true;
    if (s_sel >= n) s_sel = n ? n - 1 : 0;
    for (int i = 0; i < n; i++) {
        int c = ev_item_count(it[i]); bool m = s_mark[0] == it[i] || s_mark[1] == it[i];
        r[i] = (ItemRow){ .id = it[i], .count = c > 1 || (it[i] <= 11 && !is_weapon(it[i])) ? (c > 255 ? 255 : c) : 0, .mark = m, .held = it[i] == s_weapon, .dirty = m || it[i] == sm[0] || it[i] == sm[1] };
    }
    int w = n ? it[s_sel] : 0; items_draw(r, n, s_sel, g_jamesHp, s_mark[0] != 0, !is_weapon(w) ? "Use" : w == s_weapon ? "Unequip" : "Equip"); sm[0] = s_mark[0]; sm[1] = s_mark[1];
}
static void inv_examine(int i, bool look) {          // the text below the model, three lines at a time: at once when an item is chosen, on with "Examine" (only that counts as looking at it)
    static char t[420]; const char *d = ev_item_desc(i); if (look) prog_score_examine(i);
    if (!s_itext || !*s_itext) { if (!d) return; snprintf(t, sizeof t, "%s", d); for (char *c = t; *c; c++) if (*c == '\n' || *c == '\f') *c = ' '; s_itext = t; }
    int ui_caption_rest(const char *, const char **); ui_caption_rest(s_itext, &s_itext);
}
static void notes_last(void);
bool game_has_light(void) { return ev_have_item(18); }
bool game_open_items(void) {
    if (!s_on) ev_item_text();                       // the hand-built opening: the same screen, his photo and the letter
    if (g_scriptLock || s_inv) return true;
    notes_last(); if (!items_open(s_on)) return true;
    ui_se(SE_OK); s_inv = s_invDirty = s_invNew = true; s_mark[0] = s_mark[1] = 0; s_itext = NULL; return true;
}
static void heal(int item) {
    const int h[4] = { 0, 25, 50, 100 };
    if (g_jamesHp >= 100) return;
    ui_se(SE_OK);
    ev_give_item(item, -1); g_jamesHp += h[item];
    if (g_jamesHp > 100) { prog_score_overheal((g_jamesHp - 100) / 100.0f); g_jamesHp = 100; }
}
void ui_pause_end(void); static void options_page(void); static void memos(void); static bool pause_map(void);
static int s_reopen;                               // pictures until the item screen comes back after a page opened from it
static void inv_update(int down) {
    int it[80], n = inv_list(it, 80); items_tick(g_jamesHp); if (s_sel >= n) s_sel = n ? n - 1 : 0;
    int was = s_sel; if (down & KEY_TOUCH) { touchPosition t; touchRead(&t); down |= items_touch(t.px, t.py, n, &s_sel); }
    if (down) s_invDirty = true;
    if (n) {
        if (down & KEY_LEFT) s_sel = (s_sel + n - 1) % n;
        if (down & KEY_RIGHT) s_sel = (s_sel + 1) % n;
        if (down & KEY_UP) s_sel = s_sel >= 5 ? s_sel - 5 : s_sel;
        if (down & KEY_DOWN) s_sel = s_sel + 5 < n ? s_sel + 5 : s_sel / 5 < (n - 1) / 5 ? n - 1 : s_sel;
        int i = it[s_sel < n ? s_sel : n - 1]; static int text; if (s_sel != was) ui_se(SE_MOVE);
        if (s_sel != was || !s_itext || text != i) { text = i; s_itext = NULL; ui_dialog_clear(); inv_examine(i, false); if (!s_itext) s_itext = ""; }
        if (down & KEY_R) { ui_se(SE_OK); ui_dialog_clear(); inv_examine(i, true); }
        if (down & KEY_Y) {
            ui_se(SE_MOVE);
            if (s_mark[0] == i) { s_mark[0] = s_mark[1]; s_mark[1] = 0; } else if (s_mark[1] == i) s_mark[1] = 0;
            else if (!s_mark[0]) s_mark[0] = i; else s_mark[1] = i;
        }
        if (down & KEY_A) {
            s_inv = false;
            if (s_mark[0]) { int c = ev_combine(i, s_mark[0], s_mark[1]); if (c) s_use = c; else show_message(ev_item_message(17)); }
            else if (i <= 3) heal(i);
            else if (is_weapon(i)) { ui_se(SE_OK); s_weapon = s_weapon == i ? 0 : i; }
            else if (i == 18) g_e.light = !g_e.light;
            else s_use = i;
        }
    }
    if (s_inv && (down & (ITEMS_MEMO | ITEMS_MAP | ITEMS_OPTION))) {      // the lower three of the original's screen
        ui_se(SE_OK); s_inv = false; items_close(); game_touch_refresh();
        if (down & ITEMS_OPTION) { options_page(); ui_pause_end(); s_panelDirty = true; s_reopen = 4; } else if (down & ITEMS_MEMO) { memos(); s_panelDirty = true; s_reopen = 4; } else if (pause_map()) s_reopen = 4; else show_message(ev_system_message(3));      // and back to the items
        return;
    }
    if (s_inv && (down & (KEY_B | KEY_X))) { ui_se(SE_BACK); s_inv = false; }
    if (!s_inv) { items_close(); game_touch_refresh(); return; }
    if (s_invDirty) { s_invDirty = false; inv_draw(); }
}
static bool s_map, s_reader;
extern bool g_pads;                                     // pads.c: buttons fill the touch screen
void game_touch_refresh(void) {
    if (s_pic || g_pads) return;
    ui_touch_clear();
    if (s_panel[0]) { extern bool g_uiPad; g_uiPad = g_progPad; ui_panel(s_panel); g_uiPad = false; return; }
    s_map = map_touch(wx(), wy(), wz(), yaw_of(g_e.pl.angle), true); if (s_reader) { ui_touch_fine(8, 22, "Back"); return; } ui_touch_fine(8, 22, "Items"); if (s_map) ui_touch_fine(222, 22, "Map");      // tap, or X and START (hud_tap)
}
static bool s_warping;
void game_pads(bool on) { if (on) { ui_touch_clear(); s_map = false; } else s_panelDirty = true; }
// a puzzle over a still: its five moves and "back" stand below its text to tap (drawn by ui_panel); a still without a panel goes on with any tap
static int pad_key(int x, int y) {
    if (y < 132) return 0;
    int r = (y - 133) / 17, c = x < 100 ? 0 : x < 156 ? 1 : 2;
    return r == 0 ? c == 1 ? KEY_UP : 0 : r == 1 ? c == 0 ? KEY_LEFT : c == 1 ? KEY_A : KEY_RIGHT : c == 0 ? KEY_B : c == 1 ? KEY_DOWN : 0;
}
static bool s_tapMap;                                   // the START of this frame is a tap on the small map
// a tap while James walks: "Items" below left = X, the map (or "Map") = START
const char *g_backWord = "Back";      // the word on a puzzle's still that leaves it
bool pic_low(void); void still_text(int x, int y, const char *t);
int game_hud_tap(int down) {
    if (g_pads) return down;
    if ((down & KEY_TOUCH) && !s_on && !s_inv && !g_scriptLock && !g_demoOn && !s_pic) { touchPosition t; touchRead(&t); if (t.py >= 172 && t.px < 72) return down | KEY_X; return down; }
    if ((down & KEY_TOUCH) && prog_choice_waiting()) {                   // a tap on an answer
        const char *const *lab; int *ans; const char *title; int n = prog_choice(&lab, &ans, &title); touchPosition t; touchRead(&t);
        int k = s_pic ? (n == 2 ? t.px >= 128 : -1) : t.py >= 40 && (t.py - 40) / 32 < n ? (t.py - 40) / 32 : -1;
        if (k >= 0) { *ans = k; return down | KEY_A; }
        return down;
    }
    if ((down & KEY_TOUCH) && s_on && s_pic && !s_inv && !g_demoOn) {
        touchPosition t; touchRead(&t);
        if (s_panel[0] && !s_page && pic_low()) return t.py >= 170 && t.px < 64 ? (down & ~KEY_TOUCH) | KEY_B : down;      // the program looks at the stylus itself (g_ptouch)
        return down | (s_panel[0] && !s_page ? pad_key(t.px, t.py) : KEY_A);
    }
    if ((down & KEY_TOUCH) && s_on && s_panel[0] && !s_pic && !s_page && !s_inv && !g_demoOn && g_progPad) { touchPosition t; touchRead(&t); return down | pad_key(t.px, t.py); }
    if (!(down & KEY_TOUCH) || !s_on || s_inv || s_pic || s_panel[0] || s_page || g_scriptLock || g_demoOn || s_warping) return down;
    touchPosition t; touchRead(&t); if (t.py >= 172 && t.px < 72) return down | KEY_X;
    if (s_map) { s_tapMap = true; return down | KEY_START; } return down;
}
// under half health a red cross pulses below right (PC 0x476730, as in the 3DS port: 208, 24, 24; pulse .1 to 1 by .03 a frame)
void game_low_health(void) {
    static float pulse = 1, sp = -.03f; if (!s_on || g_jamesHp >= 50) { pulse = 1; return; }
    float a = (100 - g_jamesHp) / 100.f * pulse; pulse += sp; if (pulse < .1f) { pulse = .1f; sp = -sp; } else if (pulse > 1) { pulse = 1; sp = -sp; }
    if (g_demoOn || s_pic || s_inv || g_jamesHp <= 0 || g_scriptLock || g_scriptBlank) return;
    int al = a * 31; if (al < 1) return; if (al > 30) al = 30;
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrthof32(0, 256, 192, 0, -4096, 4096); glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glBindTexture(GL_TEXTURE_2D, 0);
    glPolyFmt(POLY_ALPHA(al) | POLY_CULL_NONE | POLY_ID(61)); glColor(RGB15(26, 3, 3)); glBegin(GL_QUADS);
    static const u8 r[3][4] = { { 226, 156, 234, 180 }, { 218, 164, 226, 172 }, { 234, 164, 242, 172 } };
    for (int i = 0; i < 3; i++) { const u8 *q = r[i]; glVertex3v16(q[0], q[1], 0); glVertex3v16(q[0], q[3], 0); glVertex3v16(q[2], q[3], 0); glVertex3v16(q[2], q[1], 0); }
    glEnd();
}
int game_weapon(void) { return s_on && s_weapon && ev_have_item(s_weapon) ? s_weapon : 0; }
bool game_ammo_use(void) {
    int g = s_weapon == 4 || s_weapon == 10 ? 0 : s_weapon == 6 ? 1 : s_weapon == 8 ? 2 : -1; if (g < 0) return true;
    static const int cap[3] = { 10, 6, 4 }; int am = s_weapon + 1;
    if (s_clip[g] > 0) { s_clip[g]--; return true; }
    int n = ev_item_count(am); if (n > cap[g]) n = cap[g];
    if (n > 0) { ev_give_item(am, -n); s_clip[g] = n; }
    return false;
}

// ---- one frame --------------------------------------------------------------------------------------------------
static EvAction s_warp; static bool s_warping;
static void fill_player(EvPlayer *p, int down) {
    memset(p, 0, sizeof *p); p->x = wx(); p->y = wy(); p->z = wz(); p->yaw = yaw_of(g_e.pl.angle);
    p->action = (down & KEY_A) && !((s_keys & KEY_L) && game_weapon());   // L + A strikes, even where there is something to examine (the well's wall)
    p->use_item = s_use; p->can_see = true;
}
// The A button as a small round sign on the thing James faces (a door, something to look at, a pickup): the DS screen is
// small and dark, and these are easy to miss. Asked for every few pictures (the tests are floats), drawn in each.
void game_action_sign(void) {
    static int wait, kind, age; static float at[3]; static char room[24]; extern bool script_action_near(void);
    if (g_demoOn || s_pic || s_inv || s_page || g_scriptLock || g_scriptBlank || g_scriptWalk || s_warping || g_jamesHp <= 0 || prog_running() || s_panel[0]) { kind = wait = age = 0; return; }
    if (strncmp(room, g_room.name, 23)) { strncpy(room, g_room.name, 23); kind = wait = 0; }
    if (--wait <= 0) {
        wait = 4; int was = kind;
        if (s_on) { EvPlayer p; fill_player(&p, KEY_A); kind = ev_action_near(&p, at); } else { kind = script_action_near() ? 3 : 0; }
        if (!kind || !was) age = 0;
    }
    if (!kind) return;
    fx x, y, z; int sx, sy;
    if (kind == 3) { x = g_e.pl.x; y = g_e.pl.y + FX(2.05); z = g_e.pl.z; }
    else { x = (fx)((at[0] / 500 - here()->ox) * 4096); z = (fx)((-at[2] / 500 - here()->oz) * 4096); y = kind == 2 ? (fx)((-at[1] / 500 - here()->oy) * 4096) + FX(.45) : g_e.pl.y + FX(1.35); }
    if (!render_project(x, y, z, &sx, &sy)) { if (!render_project(g_e.pl.x, g_e.pl.y + FX(2.05), g_e.pl.z, &sx, &sy)) return; }
    if (sx < 14) sx = 14; if (sx > 241) sx = 241; if (sy < 14) sy = 14; if (sy > 177) sy = 177;
    if (age < 4) age++; int r = 5 + age;                        // it opens in four pictures
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrthof32(0, 256, 192, 0, -4096, 4096); glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glBindTexture(GL_TEXTURE_2D, 0);
    // letter, disc and rim at three depths (the DS sorts solid polygons itself, the order of drawing means nothing)
    int dz = 1200;
    #define V(a, b) glVertex3v16(sx + (a), sy + (b), dz)
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(62)); glBegin(GL_QUADS);
    if (age >= 4) { glColor(RGB15(31, 31, 31)); V(-1, -5); V(-4, 5); V(-2, 5); V(0, -2); V(1, -5); V(-1, -5); V(2, 5); V(4, 5); V(-2, 1); V(-2, 3); V(2, 3); V(2, 1); }
    for (int l = 0; l < 2; l++) {
        dz = l ? 0 : 600; int R = r - (l ? 0 : 1), h = R * 5 / 12 + 1; glColor(l ? RGB15(27, 27, 25) : RGB15(20, 3, 3));
        V(-h, -R); V(-R, -h); V(R, -h); V(h, -R); V(-R, -h); V(-R, h); V(R, h); V(R, -h); V(-R, h); V(-h, R); V(h, R); V(R, h);
    }
    glEnd();
    #undef V
}
int game_clip_left(void) { return s_clip[0] + s_clip[1] + s_clip[2]; }
bool game_action_free(void) { if (!s_on) return true; EvPlayer p; fill_player(&p, KEY_A); return ev_look_line(&p) < 0; }
// The room a warp really leads to: the stage's own copy of the streets, joined rooms, stacked rooms (the rules of apply_warp and goto_place).
static const char *const s_area[18] = { [1] = "ca", [2] = "cb", [3] = "cc", [4] = "cd", [14] = "qp", [15] = "qt", [17] = "cd" };
static const char *exit_room(const char *map, const float p[3], bool same) {
    int g = ev_glb_crd(); const char *pre = same && g >= 0 && g < 18 ? s_area[g] : NULL;
    if (pre && strncmp(map, pre, 2) && (g >= 14 && g != 17 ? true : map[0] == 'c')) { const Tile *t = tile_at(pre, p[0] / 500, -p[2] / 500); if (t) map = t->name; }
    const Tile *t = tile_of(alias(map)); if (t) { const char *st = tile_stack(t->name, -p[1] / 500); return st ? st : t->name; }
    return alias(map);
}
// The ways out of here, nearest first, so that the rooms behind them are ready in time. In the streets the pieces lie over each other: a gate can be listed for the piece
// next door (cemetery gate: listed for ca13, James stands in ca11), so there the place counts, not the name, just as it does when he goes through it.
int game_doors_near(char (*out)[8], float *metres, int max) {
    static const char *const chain[][2] = { { "er01", "ob01" }, { "ob01", "ca04" }, { "ca04", "ca12" } };      // the beginning runs by the hand-made script: one way on
    int n = 0; for (int i = 0; i < 3; i++) if (!strcmp(g_room.name, chain[i][0])) { strcpy(out[0], chain[i][1]); metres[0] = 4; return 1; }
    if (!s_on) return 0;
    if (s_warping) { snprintf(out[0], 8, "%s", exit_room(s_warp.map, s_warp.pos, s_warp.stage == ev_stage())); metres[0] = 0; return strcmp(out[0], g_room.name) && room_exists(out[0]) ? 1 : 0; }      // on the way already: nothing else counts
    EvExit e[12]; int m = ev_exits_near(g_room.name, g_room.name[0] == 'c', wx(), wy(), wz(), e, 12);
    for (int i = 0; i < m && n < max; i++) {
        const char *r = exit_room(e[i].map, e[i].pos, e[i].stage == ev_stage()); int k = 0; if (!strcmp(r, g_room.name) || !room_exists(r)) continue;
        while (k < n && strcmp(out[k], r)) k++;
        if (k == n) { snprintf(out[n], 8, "%s", r); metres[n++] = e[i].dist / 500; }
    }
    return n;
}
static void apply_warp(void) {
    s_warping = false;
    int old = ev_stage();
    if (s_warp.stage != old) ev_load_stage(s_warp.stage);
    const char *map = s_warp.map; char m[8]; const char *const *area = s_area;
    int g = ev_glb_crd(); const char *pre = g >= 0 && g < 18 ? area[g] : NULL;
    if (pre && strncmp(map, pre, 2) && (g >= 14 && g != 17 ? true : map[0] == 'c')) {       // the stage's own copy of the streets
        const Tile *t = tile_at(pre, s_warp.pos[0] / 500, -s_warp.pos[2] / 500); if (t) map = t->name;
    }
    if (!map[0] && ev_map_of_stage(s_warp.stage, m)) {
        char p2[3] = { m[0], m[1], 0 }; const Tile *t = tile_at(p2, s_warp.pos[0] / 500, -s_warp.pos[2] / 500); map = t ? t->name : m;
    }
    game_way_begin(alias(map));
    bool ok = goto_place(map, s_warp.pos, s_warp.keep_facing ? g_e.pl.angle : ang_of(s_warp.facing));
    if (!ok) { ev_load_stage(old); prog_abort(); char b[64]; snprintf(b, sizeof b, "This way is not converted yet|(%.8s, stage %d)", map, s_warp.stage); show_message(b); }
    s_fade = 32; s_fadeTo = 0; bgm_warped(); game_way_end();
}
#ifdef HDK_PT
static bool s_ptTitle;
#endif
// the game's own end: a second of black, its words for three seconds with its sound, then the title (sh23ds gameover.h)
bool audio_music(const char *name);
static void game_over(void) {
    track_stop(); audio_music(NULL); audio_stop(); g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame(); ui_touch_clear(); audio_play("v143");
    for (int i = 0; i < 240; i++) { if (i == 60) pic_show("gameover"); audio_update(); swiWaitForVBlank(); scanKeys(); if (i > 90 && keysDown()) break; }
    pic_hide(); g_scriptBlank = false; audio_stop();
}
static void title_again(void) {
#ifdef HDK_PT
    prog_abort(); track_stop(); demo_stop(); h_picture(NULL); s_page = NULL; s_inv = s_warping = false; s_on = false; g_boat = false; memset(&q, 0, sizeof q); s_fade = s_fadeTo = 0; g_jamesHp = 100; s_ptTitle = true; return;
#endif
    prog_abort(); track_stop(); demo_stop(); h_picture(NULL); s_page = NULL; s_inv = s_warping = false; s_on = false; g_boat = false; s_backRoom[0] = 0;
    memset(&q, 0, sizeof q); s_fade = s_fadeTo = 0; fade_apply(); g_jamesHp = 100;
    g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame(); g_scriptBlank = false; ui_touch_clear(); script_begin();
}
static void results(void) {
#ifdef HDK_PT
    return;
#endif
    ProgResults r; prog_results(&r); char l[40]; int sec = (int)r.time;
    g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame(); s_fade = s_fadeTo = 0; fade_apply();
    ui_menu_clear(); ui_touch_clear();
    void ui_page(const char *t); void ui_panel_end(void); char b[300]; snprintf(l, sizeof l, "%d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
    snprintf(b, sizeof b, "\n             Game result\n\n    Play time           %s\n    Saves               %d\n    Items               %d\n    Shot                %d\n    Beaten              %d\n\n    Rank                %d / 100", l, r.saves, r.items, r.shot, r.beaten, r.rank);
    ui_page(b);
    do { swiWaitForVBlank(); scanKeys(); } while (!(keysDown() & (KEY_A | KEY_START)));
    ui_se(SE_OK);
    ui_panel_end(); ui_menu_clear(); g_scriptBlank = false;
}
static void draw_choice(void) {
    static int last = -1; const char *const *lab; int *ans; const char *title; int n = prog_choice(&lab, &ans, &title);
    if (!n) { if (last >= 0) { last = -1; ui_dialog_clear(); if (!s_pic) game_touch_refresh(); } return; }
    if (last == *ans) return;
    if (last < 0 && !s_pic) { ui_touch_clear(); for (int i = 0; i < n; i++) ui_touch_fine(-1, 6 + i * 4, lab[i]); }       // the answers, to tap
    last = *ans; char b[300]; int len = 0; for (int i = 0; i < n; i++) len += strlen(lab[i]) + 3;
    int p = snprintf(b, sizeof b, "%.150s|", title);
    if (len <= 34) for (int i = 0; i < n; i++) p += snprintf(b + p, sizeof b - p, i == last ? "[%s]  " : " %s   ", lab[i]);
    else snprintf(b + p, sizeof b - p, "< %s >  %d/%d", lab[last], last + 1, n);
    if (ui_dialog("", b)) ui_dialog("", strchr(b, '|') + 1);       // a long question: only the answers
}

// ---- START: the pause menu of the 3DS port (pausemenu.c): Resume, Save Game, Load Game, Quit, then its own Map and Memos. The touch screen lists the
// rows, the 3D picture stands still on the other screen (the last picture stays while nothing new is sent). Options: brightness, music, sounds.
void ui_pause_draw(const char *title, const char *const *lab, int n, int cur); void ui_pause_mark(int cur); void ui_pause_end(void); int ui_list_touch(int x, int y);
int script_list(const char *title, const char *const *lab, int n, int *cur, const char *left, const char *right); extern bool g_loadNow; int script_seconds(void);
static const char *pause_text(int n) {
    static const char *const en[9] = { "PAUSED", "Resume", "Save Game", "Load Game", "Options", "Quit", "Exit to Main Menu?", "Yes", "No" };
    const char *m = ev_pause_message(n); return m && *m ? m : en[n];
}
static int pause_list(const char *title, const char *const *lab, int n, int *cur, int off) {      // the row, -1 = back; off = a row that cannot be used
    ui_pause_draw(title, lab, n, *cur);
    for (;;) {
        audio_update(); swiWaitForVBlank(); scanKeys(); int k = keysDown(), was = *cur;
        if (k & KEY_TOUCH) { touchPosition t; touchRead(&t); int r = t.py < 160 ? ui_list_touch(t.px, t.py) : -9; if (r >= 0 && r != off) { *cur = r; k |= KEY_A; } }
        if (k & (KEY_UP | KEY_DOWN)) { int d = k & KEY_DOWN ? 1 : n - 1; do *cur = (*cur + d) % n; while (*cur == off); }
        if (*cur != was) { ui_pause_mark(*cur); if (!(k & KEY_A)) ui_se(SE_MOVE); }
        if (k & KEY_A) { ui_se(SE_OK); for (int i = 0; i < 6; i++) { audio_update(); swiWaitForVBlank(); } return *cur; }
        if (k & (KEY_B | KEY_START)) { ui_se(SE_BACK); return -1; }
    }
}
static bool pause_map(void) {
    s_reader = true; game_touch_refresh(); bool ok = s_map && map_big(wx(), wy(), wz(), yaw_of(g_e.pl.angle)); s_reader = false; s_panelDirty = true; return ok;
}
typedef struct { s16 flag, kind, title, text; char pic[2][24]; } MemoRec;      // map.dat of the 3DS port's pack (map.c): kind 0 picture, 1 text on the memo paper, 2 picture, then text
static MemoRec *s_memo; static int s_memoN;
static void memos_load(void) {
    if (s_memo) return;
    FILE *f = fopen("nitro:/map/map.dat", "rb"); if (!f) return;
    s32 n = 0; u8 b[4]; fseek(f, 8, SEEK_SET); fread(&n, 4, 1, f); fseek(f, 12 * n, SEEK_CUR); fread(&n, 4, 1, f);
    for (int m = 0; m < n && m < 64; m++) { fseek(f, 36, SEEK_CUR); fread(b, 1, 1, f); for (int t = b[0]; t > 0 && t < 3; t--) { u16 h[2] = { 0, 0 }; fread(h, 2, 2, f); fseek(f, 12 * h[1], SEEK_CUR); } }
    if (fread(&n, 4, 1, f) == 1 && n > 0 && n <= 64 && (s_memo = malloc(n * sizeof *s_memo))) s_memoN = fread(s_memo, sizeof *s_memo, n, f);
    fclose(f);
}
static void memo_wait(void) { do { audio_update(); swiWaitForVBlank(); scanKeys(); } while (!(keysDown() & (KEY_A | KEY_B | KEY_START | KEY_TOUCH))); }
static void notes_last(void) {                      // the titles beside the item screen's Notes
    extern const char *g_itemNote[3]; static char t[3][24]; int n = 0; memos_load(); g_itemNote[0] = g_itemNote[1] = g_itemNote[2] = NULL;
    for (int i = s_memoN - 1; i >= 0 && n < 3; i--) if (ev_flag(s_memo[i].flag)) { first_line(t[n], 24, ev_memo_message(s_memo[i].title)); g_itemNote[n] = t[n]; n++; }
}
static void memos(void) {
    void ui_page(const char *t); void ui_panel_end(void); memos_load();
    int own[64], n = 0, cur = 0; for (int i = 0; i < s_memoN; i++) if (ev_flag(s_memo[i].flag)) own[n++] = i;
    h_picture("etc_p_memo");
    for (;;) {
        static char l[7][44]; const char *lab[7]; int pages = (n + 6) / 7, pg = cur / 7, m = n - pg * 7 > 7 ? 7 : n - pg * 7, c = cur % 7;
        if (!n) { static const char *const none[1] = { "No notes yet." }; script_list("Notes", none, 1, &c, "Back", NULL); break; }
        for (int i = 0; i < m; i++) { const char *t = ev_memo_message(s_memo[own[pg * 7 + i]].title); snprintf(l[i], sizeof l[i], "%s", t ? t : "?"); l[i][strcspn(l[i], "\n\f")] = 0; lab[i] = l[i]; }
        char h[32]; if (pages > 1) snprintf(h, sizeof h, "Notes  %d / %d", pg + 1, pages); else strcpy(h, "Notes");
        int r = script_list(h, lab, m, &c, "Back", pages > 1 ? "Next" : NULL);
        if (r == -1) break;
        if (r == -2) { cur = (pg + 1) % pages * 7; continue; }
        cur = pg * 7 + r; MemoRec *e = &s_memo[own[cur]]; ui_menu_clear();
        if (e->kind != 1 && e->pic[0][0]) { h_picture(e->pic[0]); memo_wait(); }
        if (e->kind) {
            const char *t = prog_memo_text(own[cur], ev_memo_message(e->text)); static char b[1100]; snprintf(b, sizeof b, "%s", t ? ev_msg_expand(t) : "");
            for (char *p = b, *q_; p && *p; p = q_) { q_ = strchr(p, '\f'); if (q_) *q_++ = 0; ui_menu_clear(); ui_page(p); memo_wait(); }
        }
        ui_menu_clear(); h_picture("etc_p_memo");
    }
    ui_menu_clear(); h_picture(NULL); ui_panel_end();
}
static void save_screen(int st) {
    const char *nm = ev_mcard_message(157 + st); if (!nm || !*nm) nm = ev_stage_name(); char a[20]; snprintf(a, sizeof a, "%.18s", nm && !strncmp(nm, "Stg_", 4) ? nm + 4 : nm ? nm : "Save"); a[strcspn(a, "\n")] = 0;
    if (a[0] == '?') strcpy(a, "Born From a Wish");      // its stages have no name in the tables
    for (char *c = a; *c; c++) if (*c == '_') *c = ' ';
    if (a[0] >= 'a') a[0] -= 32;
    prog_stat_save(); h_picture(NULL); g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame(); script_save_menu(a); g_scriptBlank = false; s_panelDirty = true;
}
static void options_page(void) {                    // the game's own words; left / right or a tap changes a row
    int cur = 0; char a[4][40]; const char *row[5] = { a[0], a[1], a[2], a[3], "Back" };
    for (bool draw = true;;) {
        int v[3] = { bright_level() + 1, g_optMusic, g_optSound }, d = 0; static const int id[3] = { 2, 40, 42 }; static const char *const en[3] = { "Brightness Level", "BGM Volume", "SE Volume" };
        if (draw) { for (int i = 0; i < 3; i++) { const char *t = ev_option_message(id[i]); snprintf(a[i], sizeof a[i], "%.24s   < %d >", t && *t ? t : en[i], v[i]); } snprintf(a[3], sizeof a[3], "Frame Rate   < %d >", g_optFast ? 30 : 20); ui_pause_draw(pause_text(4), row, 5, cur); draw = false; }
        audio_update(); swiWaitForVBlank(); scanKeys(); int k = keysDown(), was = cur;
        if (k & KEY_TOUCH) { touchPosition t; touchRead(&t); int r = t.py < 160 ? ui_list_touch(t.px, t.py) : -9; if (r >= 0) { cur = r; k |= KEY_A; } }
        if (k & (KEY_UP | KEY_DOWN)) cur = (cur + (k & KEY_DOWN ? 1 : 4)) % 5;
        if (cur != was) { ui_pause_mark(cur); if (!(k & KEY_A)) ui_se(SE_MOVE); }
        if ((k & (KEY_B | KEY_START)) || (cur == 4 && (k & KEY_A))) { ui_se(SE_BACK); break; }
        if (cur < 4) d = k & KEY_LEFT ? -1 : k & (KEY_RIGHT | KEY_A) ? 1 : 0;
        if (!d) continue;
        if (cur == 3) { g_optFast = !g_optFast; ui_se(SE_MOVE); draw = true; continue; }
        int top = cur ? 8 : BRIGHT_LEVELS, low = cur ? 0 : 1, n = v[cur] + d; if (n > top) n = k & KEY_A ? low : top; if (n < low) n = low;      // A and a tap go round
        if (cur == 0) bright_set(n - 1); else if (cur == 1) g_optMusic = n; else g_optSound = n;
        ui_se(SE_MOVE); draw = true;
    }
    options_store();
}
static bool pause_menu(void) {                      // true: the game went back to the title
    int st = s_on ? ev_stage() : !strcmp(g_room.name, "er01") ? 2 : !strcmp(g_room.name, "ob01") ? 3 : 4, cur = 0, n = s_on ? 7 : 5;      // the hand-built opening: no map, no memos yet
    bool save = !(st == 27 || st == 37 || (st >= 48 && st <= 52)) && !prog_running();
    const char *row[7] = { pause_text(1), pause_text(2), pause_text(3), pause_text(4), pause_text(5), "Map", "Memos" }; int r;
    ui_se(SE_OK); static char ttl[24]; snprintf(ttl, sizeof ttl, "%s", pause_text(0));
    for (;;) {
        ProgResults z; prog_results(&z); int s = s_on ? (int)z.time : script_seconds(); const char *pl = ev_mcard_message(157 + st); char b[120];
        snprintf(b, sizeof b, "%s|%.40s|%d:%02d:%02d", ttl, pl ? pl : "", s / 3600, s / 60 % 60, s % 60); for (char *c = b; *c; c++) if (*c == '\n') *c = ' ';
        ui_caption("", b); r = pause_list("", row, n, &cur, save ? -1 : 1); ui_dialog_clear();
        if (r == 3) { options_page(); continue; }
        if (r > 3) r--;
        if (r == 3) { const char *yn[2] = { pause_text(7), pause_text(8) }; int c = 1; if (pause_list(pause_text(6), yn, 2, &c, -1) == 0) break; continue; }
        if (r == 4) { ui_pause_end(); if (!pause_map()) { show_message(ev_system_message(3)); return false; } render_frame(); continue; }
        if (r == 5) { ui_pause_end(); memos(); render_frame(); continue; }
        break;
    }
    ui_pause_end(); s_panelDirty = true;
    if (r == 1) { if (s_on) s_wantSave = true; else { save_screen(st); ui_game_refresh(); } }
    if (r == 2 || r == 3) { g_loadNow = r == 2; title_again(); return true; }
    return false;
}

#ifdef HDK_EVLOG
// test builds: SELECT runs the next block of nitro:/debug.txt ("warp stage map x y z yaw", "flag n v", "item n c", "demo id", "prog n", "--")
static int s_dbgDemo, s_dbgUse; static bool hand_room(const char *n);
// read and written by the test runner (tools/check/evfarm.py) through the emulator: next block's file offset; what happened since
int g_dbgFps, g_stopWhy[5]; long g_dbgAt; struct { u32 magic, tick; int n, ev[4], kind[4], stage, x, y, z, hp, polys, prog, demo, flags; char room[8]; int angle; } g_evt = { 0x54564548 };
static void debug_next(void) {
#define at g_dbgAt
    FILE *f = fopen("nitro:/debug.txt", "r"); if (!f) return; fseek(f, at, SEEK_SET); char l[96], m[12]; int a, b, c; float x, y, z, w;
    prog_abort(); if (g_demoOn) { demo_stop(); scene_back(); } memset(&q, 0, sizeof q); s_page = NULL; ui_dialog_clear();
    while (fgets(l, sizeof l, f) && l[0] != '-') {
        if (sscanf(l, "warp %d %11s %f %f %f %f", &a, m, &x, &y, &z, &w) == 6) { s_begun = true; s_on = true; memset(&s_warp, 0, sizeof s_warp); s_warp.stage = a; if (m[0] != '-') snprintf(s_warp.map, 8, "%s", m); s_warp.pos[0] = x; s_warp.pos[1] = y; s_warp.pos[2] = z; s_warp.facing = w; s_wayDbg = !g_loadShow; apply_warp(); }
        else if (sscanf(l, "flag %d %d", &a, &b) == 2) ev_flag_set(a, b);
        else if (sscanf(l, "item %d %d", &a, &b) == 2) ev_give_item(a, b);
        else if (sscanf(l, "demo %d", &a) == 1) { s_dbgDemo = a; s_dbgSeq[0] = 0; }
        else if (sscanf(l, "seq %d %63s", &a, s_dbgSeq) == 2) s_dbgDemo = a;
        else if (!strncmp(l, "movie ", 6)) { char m[24]; if (sscanf(l + 6, "%23s", m) == 1) movie_play(m); }
        else if (sscanf(l, "end %d", &a) == 1) s_end = a;
        else if (!strncmp(l, "save", 4)) s_wantSave = true;
        else if (sscanf(l, "steps %d", &a) == 1) g_loadShow = a;
        else if (sscanf(l, "prog %d", &a) == 1) prog_start(ev_stage(), a, 0);
        else if (sscanf(l, "hp %d", &a) == 1) g_jamesHp = a;
        else if (sscanf(l, "boat %d", &a) == 1) g_boat = a;
        else if (sscanf(l, "cull %d", &a) == 1) g_e.cull = a;
        else if (sscanf(l, "fog %d", &a) == 1) g_e.fog = a;
        else if (sscanf(l, "weapon %d", &a) == 1) s_weapon = a;
        else if (sscanf(l, "foe %x %d %d", (unsigned *)&a, &b, &c) == 3) { extern void enemy_foe(int, int, int); enemy_foe(a, b, c); }
        else if (sscanf(l, "road %11s", m) == 1) { extern void road_go(const char *); road_go(m); }
        else if (sscanf(l, "level %d", &a) == 1) prog_new_game(1, a);
        else if (!strncmp(l, "reset", 5) || !strncmp(l, "wish", 4)) { ev_reset(); if (l[0] == 'w') prog_new_game_wish(1, 1); else prog_new_game(1, 1); ev_flag_set(5, true); s_wantSave = s_saveAfter = false; s_end = -1; s_inv = false; s_use = 0; h_picture(NULL); s_panel[0] = 0; }
        else if (sscanf(l, "use %d", &a) == 1) s_dbgUse = a;
    }
    at = ftell(f); fclose(f); g_evt.n = 0;
#undef at
}
#endif
#ifdef HDK_PT
static void pt_hook(int *down, int *held);
#endif
#ifdef HDK_EVLOG
static void evt_rec(void) {
    g_evt.tick++; g_evt.stage = ev_stage(); g_evt.x = wx(); g_evt.y = wy(); g_evt.z = wz(); g_evt.hp = g_jamesHp; if (g_rs.hwPolys) g_evt.polys = g_rs.hwPolys; g_evt.prog = prog_running(); g_evt.demo = g_demoOn; memcpy(g_evt.room, g_room.name, 8);
    g_evt.angle = g_e.pl.angle; g_evt.flags = (s_page ? 1 : 0) | (s_pic ? 2 : 0) | (s_warping ? 4 : 0) | (prog_choice_waiting() ? 8 : 0) | (g_scriptLock ? 16 : 0);
}
#endif
void game_update(int down, int held) {
#ifdef HDK_PT
    pt_hook(&down, &held);
#endif
    s_keys = held;
    s_down = down;
#ifdef HDK_EVLOG
    if ((down & KEY_SELECT) && !(held & KEY_START)) debug_next();
#ifdef HDK_AUTODBG
    { static int n; if (++n == 60 || (n > 60 && n % 450 == 60)) debug_next(); }      // test ROM that tours by itself (emulators without scripted keys)
#endif
    if (s_dbgDemo) { if (h_demo(s_dbgDemo)) s_dbgDemo = 0; }
#endif
    if (way_tick()) { track_tick(); bgm_tick(); g_scriptLock = true;
#ifdef HDK_EVLOG
        evt_rec();
#endif
        return; }
    if (s_fade != s_fadeTo && !s_wayOut) s_fade += s_fade < s_fadeTo ? 2 : -2;
    fade_apply();                                  // always: a scene can set the level to 0 in the middle of a fade
    track_tick(); bgm_tick();
#ifdef HDK_EVLOG
    if (s_dbgSeq[0] && s_dbgDemo) { prog_stage_tick(ev_stage(), DT); g_scriptLock = true; return; }       // a scene played by name: the story's own events stay quiet
#endif
#ifdef HDK_EVLOG
    if (!s_on) evt_rec();
#endif
    if (s_reopen && !--s_reopen) game_open_items();
    // the way out of the cemetery is a gate of the game's own tables: they take over 10 m before it, not first behind it (no sign and no A there, AKIRA 2026-12-27)
    if (!s_on && !s_begun && !s_inv && !g_scriptLock && !g_demoOn && !strcmp(g_room.name, "ca11") && wx() < -15000) { game_room("ca15"); s_panelDirty = true; log_add("  the story begins at the cemetery gate\n"); }
    if (!s_on) { if (s_inv) { inv_update(s_invNew ? 0 : down); s_invNew = false; s_use = 0; g_scriptLock = s_inv; } else if ((down & KEY_START) && !(held & KEY_SELECT) && !g_scriptLock && !g_demoOn) pause_menu(); return; }
    { static int shown = 100; if (g_jamesHp != shown) { shown = g_jamesHp; if (g_jamesHp >= 0) s_panelDirty = true; } }   // the panel's health follows every hit
    if (g_jamesHp <= 0 && !enemy_james_falls()) { g_jamesHp = 0; game_over(); title_again(); return; }
    prog_score_frame(DT, g_jamesHp / 100.0f, -1);
    static fx ox, oz; prog_stat_move(hypotf(g_e.pl.x - ox, g_e.pl.z - oz) / 4096 < 1 ? hypotf(g_e.pl.x - ox, g_e.pl.z - oz) / 4096 * 500 : 0, g_e.running); ox = g_e.pl.x; oz = g_e.pl.z;
    { static int held = 0; int w = game_weapon(); if (w != held) { held = w; char nm[12]; snprintf(nm, sizeof nm, "hand%d", w); actor_hold(w ? nm : NULL); } }
    static bool had18; bool h18 = ev_have_item(18); if (h18 && !had18) g_e.light = true;
    had18 = h18;
    if (s_inv) { inv_update(s_invNew ? 0 : down); s_invNew = false; g_scriptLock = true; return; }
    if (s_warping) { g_scriptLock = true; if (s_fade == 32) { apply_warp(); } return; }
    bool msg = message_tick(down); if (msg) down = 0;
    if (s_saveAfter && !s_page) { s_saveAfter = false; s_wantSave = true; }
    if (s_wantSave) {
        s_wantSave = false;
#ifdef HDK_PT
        return;
#endif
        save_screen(ev_stage());
    }
    if (prog_running()) {                                   // the stylus, for the puzzles: only while a panel is open and no message stands over it
        bool on = g_pads || (s_panel[0] && !s_page && (!s_pic || pic_low())), h = on && (held & KEY_TOUCH), was = g_ptouch.held;
        g_ptouch.press = h && !was && (down & KEY_TOUCH); g_ptouch.held = h && (was || g_ptouch.press); g_ptouch.release = was && !h;
        if (g_ptouch.held) { touchPosition t; touchRead(&t); if (t.px || t.py) { g_ptouch.x = t.px; g_ptouch.y = t.py; } }
        prog_update(down, held, DT); down = 0;
    } else g_ptouch.held = g_ptouch.press = g_ptouch.release = false;      // the button that ends a program must not start the next event
    { static bool lab; bool on = s_pic && pic_low() && s_panel[0]; if (on && !lab) still_text(8, 172, g_backWord); lab = on; if (!s_pic) g_backWord = "Back"; }
    sheet_flush();
    prog_stage_tick(ev_stage(), DT);
    draw_choice();
    if (s_end >= 0) { s_end = -1; results(); title_again(); return; }
    if (!prog_running() && !s_page && !msg) {
        EvPlayer p; fill_player(&p, down); EvAction a; int used = s_use; s_use = 0;
#ifdef HDK_EVLOG
        if ((down & KEY_A) && s_dbgUse) { used = p.use_item = s_dbgUse; s_dbgUse = 0; }
#endif
        if (ev_update(&p, &a)) {
#ifdef HDK_EVLOG
            if (g_evt.n < 4) { g_evt.ev[g_evt.n] = a.event; g_evt.kind[g_evt.n] = a.kind; } g_evt.n++;
#endif
            if (a.kind == EV_WARP) { s_warp = a; s_warping = true; s_fadeTo = 32; sfx_door(a.door_sound, 0); }
            else if (a.kind == EV_MESSAGE) { show_message(a.text); if (a.door_sound) sfx_door(a.door_sound, a.door_slot); else if (a.event < 0) sfx_ds(SE_ITEM, 127); }
            else if (a.kind == EV_SAVE) { ui_se(SE_SAVE); show_message(a.text); s_saveAfter = true; }
        } else if (used) show_message(ev_item_message(16));
    }
    if (s_panelDirty) { s_panelDirty = false; if (s_pic) { extern bool g_uiPad; g_uiPad = s_panel[0] != 0 && !pic_low(); ui_panel(s_panel); g_uiPad = false; } else game_touch_refresh(); }
    if (s_page || g_demoOn || s_warping || s_pic || prog_player_locked() || prog_choice_waiting()) g_scriptLock = true;
    if (s_map && !s_pic && !s_panel[0]) map_touch(wx(), wy(), wz(), yaw_of(g_e.pl.angle), false);
#ifdef HDK_PT
    down &= ~KEY_START;                            // the big map waits for a real button
#endif
    if ((down & KEY_START) && !(held & KEY_SELECT) && !g_scriptLock && !s_page) { int m = s_tapMap ? 1 : 0; s_tapMap = false; if (m) { if (!pause_map()) show_message(ev_system_message(3)); } else if (pause_menu()) return; }
    s_tapMap = false;
#ifdef HDK_EVLOG
    evt_rec();
#endif
    if (g_boat) { if (!s_boatY) s_boatY = g_e.pl.y; g_e.pl.y = s_boatY; } else s_boatY = 0;
#if defined HDK_EVLOG && !defined HDK_QUIET      // (these lines cost 60 of a picture's 789: not in tests of the time)
    { extern u32 g_actUs; char l[48]; snprintf(l, sizeof l, "%s s%d %.0f %.0f p%d u%lu a%lu %s   ", g_room.name, ev_stage(), wx(), wz(), prog_running(), g_gcamUs, g_actUs, prog_debug_status()); g_actUs = 0; l[31] = 0; if (!s_pic) { ui_touch_text(0, 0, l); static int fn, fv; extern int g_dbgFps;
#define fr g_dbgFps
 if (++fn == 30) { fr = 1800 / (g_vbl - fv > 0 ? g_vbl - fv : 1); fv = g_vbl; fn = 0; } int bgm_room_id(int, float, float); extern u16 g_partMask[256]; snprintf(l, sizeof l, "R%x M%x %dfps C%d %.1f %.1f %.1f ", bgm_room_id(ev_glb_crd(), wx(), wz()), g_partMask[0x37], fr, g_e.camFree ? 99 : g_e.road, (g_e.ex - g_e.pl.x) / 4096.0f, (g_e.ey - g_e.pl.y) / 4096.0f, (g_e.ez - g_e.pl.z) / 4096.0f); ui_touch_text(0, 5, l); snprintf(l, sizeof l, "p%d v%d d%d c%d b%d s%d L%d  ", g_rs.hwPolys, g_rs.hwVerts, g_rs.drawTris, g_rs.budgetCut, g_rs.budget, g_room.streaming, g_rs.lightLines); ui_touch_text(1, 0, l); struct mallinfo mi = mallinfo(); snprintf(l, sizeof l, "t%d %luK F%dK r%luK u%lu ", g_room.ntex, (unsigned long)g_room.texBytes / 1024, (int)((getHeapLimit() - getHeapEnd() + mi.fordblks) >> 10), (unsigned long)g_room.resident >> 10, g_gcamUs); ui_touch_text(2, 0, l); void enemy_debug(char *, int); memset(l, 0, sizeof l); enemy_debug(l, 32); { extern int g_stopWhy[5]; snprintf(l, 32, "S%d p%d v%d t%d a%d", g_stopWhy[4], g_stopWhy[0], g_stopWhy[1], g_stopWhy[2], g_stopWhy[3]); } for (int i = strlen(l); i < 31; i++) l[i] = 32; ui_touch_text(3, 0, l); } }
#endif
}

// ---- rooms, new game, save --------------------------------------------------------------------------------------
static bool hand_room(const char *n) { static const char *const h[] = { "er01", "ob01", "ca04", "ca12", "ca11" }; for (int i = 0; i < 5; i++) if (!strcmp(n, h[i])) return true; return false; }
bool game_on(void) { return s_on; }
void game_room(const char *name) {
    s_on = s_begun || !hand_room(name); if (!s_on) return;     // the hand-built opening owns its rooms only until the story leaves it (the Maria ending returns to ob01)
    if (!s_begun) {                          // James leaves the hand-built opening: the story so far
        static const short f[] = { 5, 24, 32, 33, 34, 36, 517, 1504, 1553 }; s_begun = true;
        for (unsigned i = 0; i < sizeof f / 2; i++) ev_flag_set(f[i], true);
        int st = ev_stage_for_map(name); ev_load_stage(st ? st : 4);
    }
    s_walking = false;
}
// James, or Maria in Born From a Wish: the figure in slot 0 follows the chapter
static void player_figure(void) {
    static bool maria; bool m = prog_chapter() == 1; if (m == maria) return;
    maria = m; actor_slot(0); if (!actor_load(m ? "player_mar" : "player")) actor_load("player");
}
const char *game_option_text(int n) { return ev_option_message(n); }
static int s_riddle = 1, s_action = 1;
void game_levels(int riddle, int action) { s_riddle = riddle; s_action = action; }
void game_new(void) {
    prog_abort(); ev_reset(); ev_set_language(1); prog_new_game(s_riddle, s_action); ev_give_item(20, 1); ev_give_item(21, 1);      // James arrives with the photo and the letter
    s_begun = false; s_weapon = 0; memset(s_clip, 0, sizeof s_clip);
    g_jamesHp = 100; g_boat = false; g_e.light = false; void prog_stage_reset(void); prog_stage_reset(); u8 z[64] = { 0 }; enemy_dead_set(z); player_figure();
}
bool game_new_wish(void) {                      // Born From a Wish: Maria above Heaven's Night, her revolver drawn with one round (as the 3DS port starts it)
    game_new(); ev_reset(); prog_new_game_wish(s_riddle, s_action); player_figure();
    s_begun = s_on = true; ev_give_item(10, 1); s_weapon = 10; s_clip[0] = 1;
    memset(&s_warp, 0, sizeof s_warp); s_warp.kind = EV_WARP; s_warp.stage = 53; strcpy(s_warp.map, "th09"); s_warp.pos[0] = 59622.3f; s_warp.pos[2] = 20308.75f; s_warp.facing = -1.5707964f;
    ev_load_stage(53); apply_warp(); s_panelDirty = true; return true;
}
typedef struct { u8 ev[EV_STATE_SIZE], prog[PROG_STATE_SIZE], dead[64]; u8 begun, stage, weapon, clip[3], hp, light; } Blob;
_Static_assert(sizeof(Blob) <= GAME_BLOB, "blob");
void game_state_get(void *b) {
    Blob *x = b; ev_state_get(x->ev); prog_state_get(x->prog); enemy_dead_get(x->dead); x->begun = s_begun; x->stage = ev_stage(); x->weapon = s_weapon;
    memcpy(x->clip, (u8[3]){ s_clip[0], s_clip[1], s_clip[2] }, 3); x->hp = g_jamesHp; x->light = g_e.light;
}
void game_state_set(const void *b) {
    const Blob *x = b; game_new(); ev_state_set(x->ev); prog_state_set(x->prog); enemy_dead_set(x->dead); s_begun = x->begun; s_weapon = x->weapon;
    for (int i = 0; i < 3; i++) s_clip[i] = x->clip[i];
    g_jamesHp = x->hp ? x->hp : 100; g_e.light = x->light; player_figure(); if (s_begun) ev_load_stage(x->stage);
}
void game_loaded(void) { s_fade = 32; s_fadeTo = 0; s_panelDirty = true; game_way_end(); }
void game_init(void) {
    static const ProgHost h = { .message = show_message, .message_open = h_message_open, .panel = h_panel, .picture = h_picture, .fade = h_fade,
        .fade_done = h_fade_done, .se = h_se, .player_get = h_player_get, .player_set = h_player_set, .walk_to = h_walk_to, .demo = h_demo,
        .save_menu = h_save_menu, .flashlight = h_flashlight, .game_end = h_game_end, .damage = h_damage, .map_mark = h_map_mark, .figure = h_figure, .sheet = h_sheet, .sprite = h_sprite };
    prog_init(&h); sfx_init(); game_new();
}

#ifdef HDK_PT
#include "../pt/game_pt.inc"
#endif
