// HIKARI DEMAKE KIT engine - enemies, bosses, a companion and James' weapons. GPL-3.0-or-later. No game data in the engine.
// Placements: nitro:/rooms/enemies.txt "room x y z(cm) kind id status stage angle(0..32767) cond" (tools/kira_worldgen.py, from the
// open 3DS port's event data); figures: nitro:/actor/<model>.hka with the clips idle walk attack hurt down lie (tools/mkgameactors.py).
// The common monsters behave as in the game (kira/enemyai.h); bosses are a simple state machine (see James, walk up, strike, flinch, fall). The story flags that start a
// boss and that his end raises are the ones of the 3DS port (sh23ds enemy.c, SCRIPTS).
#include "hdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef HDK_GAME
#include "events.h"
#endif

#define MAXE 8
enum { S_IDLE, S_WALK, S_ATTACK, S_HURT, S_STAY, S_FALL, S_FLOOR, S_RISE, S_CRAWL, S_DOWN, S_LIE };      // from S_DOWN on: dead
enum { M_WANDER, M_CHASE, M_FLEE };
typedef struct { bool used, struck, alt, see; float x, z, y, homeX, homeZ; int angle, hp, id, kind, slot, st, t, life, fam, mood, hpMax, end, endMax, wait, noise, lost, homeA, type, phase, cnt, clock; float ft, vel, rise; const char *clip; bool hit; const char *hc; float px, pz; } Enemy;      // cm in the room, t in 1/60 s
static Enemy s_e[MAXE];
static u8 s_dead[64];                          // killed enemies by list id (goes into the save)
static char s_slotModel[4][16];                // models in actor slots 1..3
int g_jamesHp = 100, g_enemyHitFlash;
static int s_atk, s_atkT, s_atkHit;            // James' blow: weapon + 1, time, already landed
static int s_side, s_again, s_back, s_turnT, s_combo, s_weaponId;   // the shoulder the weapon rests on, A pressed again, the blow springs back, the weapon goes to the other shoulder
static int s_hold;
static int s_stomp, s_hurtT, s_safe, s_dieT;   // his foot coming down, his flinch, the second in which nothing more hits him, his fall (1/60 s)

typedef struct { const char *model; int hp, dmg, reach, sight; float speed; } Kind;
static const Kind *kind_of(int k) {
    static const Kind t[] = {
        [0] = { "scu_scu", 450, 8, 160, 900, 65 },     [1] = { "mkn_mkn", 500, 9, 130, 700, 85 },   [2] = { "tyu_tyu", 60, 3, 60, 450, 120 },
        [3] = { "ike_ike", 600, 9, 180, 900, 40 },     [4] = { "pap_pap", 1500, 14, 170, 1200, 70 }, [5] = { "edi_lll_edi", 900, 12, 900, 3000, 100 },
        [6] = { "bos_bos", 2500, 12, 220, 3000, 70 },  [7] = { "nse_nse", 550, 10, 130, 900, 75 },  [8] = { "red_red", 2400, 22, 230, 3000, 55 },
        [9] = { "oni_oni", 5000, 20, 260, 3000, 60 },  [10] = { "arm_arm", 900, 12, 200, 900, 45 }, [11] = { "xoo_xoo", 600, 10, 130, 900, 75 },
        [12] = { "tyu_tyu", 60, 3, 60, 450, 120 },     [13] = { "tyu_tyu", 60, 3, 60, 450, 120 },
    };
    k -= 0x200; return k >= 0 && k < (int)(sizeof t / sizeof *t) ? &t[k] : NULL;
}
static int slot_for(const char *m) {
    for (int s = 1; s < 4; s++) if (!strcmp(s_slotModel[s], m)) return s;
    for (int s = 2; s < 4; s++) if (!s_slotModel[s][0]) {
        actor_slot(s); bool ok = actor_load(m); actor_slot(0);
        if (!ok) { static char no[16]; if (strncmp(no, m, 15)) { strncpy(no, m, 15); log_add("  %s: figure %s did not come, %d KB free, block %d KB\n", g_room.name, m, heap_free() >> 10, heap_block() >> 10); } return -1; }      // (tried again in every picture)
        strncpy(s_slotModel[s], m, 15); return s;
    }
    return -1;
}
static Enemy *add(int kind, float x, float y, float z, int angle, int id) {
    const Kind *k = kind_of(kind); if (!k) return NULL;
    Enemy *e = NULL; for (int i = 0; i < MAXE; i++) if (!s_e[i].used) { e = &s_e[i]; break; }
    int sl = e ? slot_for(k->model) : -1; if (sl < 0) return NULL;
    memset(e, 0, sizeof *e); e->used = true; e->x = x; e->z = z; e->angle = angle & 32767; e->hp = k->hp; e->id = id; e->kind = kind; e->slot = sl;
    fx fy; e->y = walk_floor(CM2FX((int)x), CM2FX((int)z), CM2FX((int)y) + FX(1), &fy) ? fy * 100 / 4096 : y;
    return e;
}
#ifdef HDK_GAME
static void ai_init(Enemy *e, int status);
#endif
void enemy_dead_get(void *b) { memcpy(b, s_dead, 64); }
void enemy_dead_set(const void *b) { memcpy(s_dead, b, 64); }

#ifdef HDK_GAME
// bosses the programs bring in: stage, flag on, flag off, kind, status, place (stage units), yaw, flag their end raises
static const struct { s16 stage, on, off, kind, status; float x, y, z, yaw; s16 done; s16 row; } S[] = {
    { 5, 518, 43, 0x200, 16, 47239, 0, 51215, -2.749f, 41, 4 },       { 12, 143, 146, 0x208, 6, 99846, -2202, -100532, -1.374f, 146, 0 },
    { 21, 201, 203, 0x208, 15, 18800, 0, -23600, -1.571f, 202, 0 },   { 22, 521, 210, 0x203, 0, -140000, -1650, -19450, 3.142f, 210, 0 },
    { 22, 521, 210, 0x203, 0, -140500, -1600, -21400, 0, 210, 0 },    { 22, 521, 210, 0x203, 0, -139600, -3200, -20400, 0, 210, 0 },
    { 27, 243, 248, 0x209, 15, 19600, 0, -260400, -1.571f, 0, 0 },    { 35, 333, 334, 0x204, 6, 20191, 0, 61010, -.785f, 334, 0 },
    { 44, 2241, 483, 0x209, 6, -21323, -25, 22700, 2.749f, 483, 0 },  { 44, 2241, 483, 0x209, 6, -18626, -25, 22746, -2.749f, 483, 0 },
    { 37, 375, 373, 0x205, 0, 99969, 0, -99538, 1.676f, 373, 0 },     { 37, 377, 378, 0x205, 6, 140025, 0, -101196, 2.742f, 374, 0 },
    { 48, 505, 506, 0x206, 0, 57099, -16921, 57826, 0, 506, 0 },      { 48, 507, 508, 0x206, 13, 57099, -16005, 57826, 0, 508, 0 },
};
static int s_skip;                                  // list row replaced by a scripted enemy
// James's own way through the room, a mark every 40 cm: who follows him (Maria, the hunter in the hospital corridor) goes along it, and so round the corners;
// straight at him they stood at the first bend of hp230 for good
#define TRAIL 128
static struct { float x, z; } s_trail[TRAIL]; static int s_trN;
static void trail_tick(void) {
    float x = g_e.pl.x * 100.0f / 4096, z = g_e.pl.z * 100.0f / 4096;
    if (s_trN) { float dx = x - s_trail[(s_trN - 1) % TRAIL].x, dz = z - s_trail[(s_trN - 1) % TRAIL].z; if (dx * dx + dz * dz < 1600) return; }
    s_trail[s_trN % TRAIL].x = x; s_trail[s_trN % TRAIL].z = z; s_trN++;
}
// the next mark for somebody at (x, z) who has passed *at marks; false: none left, go to James himself
static bool trail_next(float x, float z, int *at, float *tx, float *tz) {
    if (*at < s_trN - TRAIL) *at = s_trN - TRAIL;
    if (*at < 0) *at = 0;
    for (; *at < s_trN; (*at)++) { *tx = s_trail[*at % TRAIL].x; *tz = s_trail[*at % TRAIL].z; float dx = *tx - x, dz = *tz - z; if (dx * dx + dz * dz > 3600) return true; }
    return false;
}
static bool done_now(int i) { return S[i].done && ev_flag(S[i].done); }
static void scripts_tick(void) {
    int st = ev_stage(); if (st >= 49 && st <= 51) st = 48;
    const Tile *t = tile_of(g_room.name); if (!t) return;
    for (int i = 0; i < (int)(sizeof S / sizeof *S); i++) {
        int id = 1000 + i; Enemy *have = NULL;
        for (int k = 0; k < MAXE; k++) if (s_e[k].used && s_e[k].id == id) have = &s_e[k];
        bool want = st == S[i].stage && ev_flag(S[i].on) && !ev_flag(S[i].off) && !(S[i].row && (s_dead[S[i].row >> 3] >> (S[i].row & 7) & 1));
        if (have && !want && have->st < S_DOWN) { have->used = false; continue; }
        if (have || !want || done_now(i)) continue;
        if (S[i].row) for (int k = 0; k < MAXE; k++) if (s_e[k].id == S[i].row) s_e[k].used = false;
        Enemy *e = add(S[i].kind, (S[i].x / 500 - t->ox) * 100, (-S[i].y / 500 - t->oy) * 100, (-S[i].z / 500 - t->oz) * 100, (int)(S[i].yaw * 32768 / 6.2831853f), id);
        if (!e) continue;
        if (S[i].kind == 0x203 || S[i].kind == 0x206) e->y = (-S[i].y / 500 - t->oy) * 100;       // they hang or hover
        ai_init(e, S[i].status);
        if (S[i].status == 13) { e->st = S_LIE; e->hp = 1; }
    }
}
static void script_end(Enemy *e) {                   // the end of a scripted enemy raises its story flag (the last of a group)
    int i = e->id - 1000; if (i < 0) return;
    for (int k = 0; k < MAXE; k++) if (&s_e[k] != e && s_e[k].used && s_e[k].id >= 1000 && S[s_e[k].id - 1000].done == S[i].done && s_e[k].st < S_DOWN) return;
    if (S[i].done == 146) ev_flag_set(144, true);
    if (S[i].done == 508) g_jamesHp = 100;
    if (S[i].done == 506) e->used = false;                        // the scene of her fall shows her now
    if (S[i].row) s_dead[S[i].row >> 3] |= 1 << (S[i].row & 7);
    if (S[i].done) ev_flag_set(S[i].done, true);
}
static bool s_maria; static float s_mx, s_mz, s_my; static int s_ma, s_mt; static bool s_mwalk, s_mrun; static int s_mat;
#endif

// the room goes, and with it the place some monster's figure lies in (room.c, arena_give)
void enemy_arena_drop(void) {
    bool actor_in_arena(void);
    for (int s = 2; s < 4; s++) { actor_slot(s); if (actor_in_arena()) { actor_free(); s_slotModel[s][0] = 0; for (int i = 0; i < MAXE; i++) if (s_e[i].slot == s) s_e[i].used = false; } }
    actor_slot(0);
}
static struct { bool on; float x, y, z, yaw; int wait; } s_own;      // see enemy_figure
void enemy_room(const char *room) {
    memset(s_e, 0, sizeof s_e); s_own.on = false; s_atk = s_stomp = s_hurtT = s_safe = 0;
#ifdef HDK_GAME
    s_hold = 0;
#endif
    for (int s = 2; s < 4; s++) { actor_slot(s); actor_free(); s_slotModel[s][0] = 0; }
    actor_slot(0);
#ifdef HDK_GAME
    if (!game_on()) return;
    s_skip = 0; s_maria = false; s_trN = 0; scripts_tick();
#endif
    // the table is read once: going through the text took 0.27 s at every change of place (measured 2026-12-24)
    typedef struct { char r[8]; int x, y, z, id, rot; unsigned kind, cond; short st, stage; } Row; static Row *s_t; static int s_nt;
    if (!s_t) {
        FILE *f = fopen("nitro:/rooms/enemies.txt", "r"); if (!f) return;
        s_t = malloc(700 * sizeof(Row)); if (!s_t) { fclose(f); return; }
        char line[96], r[24]; int st, stage; Row t; memset(&t, 0, sizeof t);
        while (s_nt < 700 && fgets(line, sizeof line, f)) if (sscanf(line, "%23s %d %d %d %x %d %d %d %d %x", r, &t.x, &t.y, &t.z, &t.kind, &t.id, &st, &stage, &t.rot, &t.cond) == 10) { r[7] = 0; strcpy(t.r, r); t.st = st; t.stage = stage; s_t[s_nt++] = t; }
        fclose(f); s_t = realloc(s_t, (s_nt + 1) * sizeof(Row));
    }
#ifdef HDK_CALM                                          // test: nobody there
    return;
#endif
    for (int i = 0; i < s_nt; i++) {
        if (strcmp(s_t[i].r, room)) continue;
        int x = s_t[i].x, y = s_t[i].y, z = s_t[i].z, id = s_t[i].id, st = s_t[i].st, rot = s_t[i].rot; unsigned kind = s_t[i].kind, cond = s_t[i].cond;
#ifdef HDK_GAME
        int stage = s_t[i].stage;
#endif
        if (id >= 0 && id < 512 && (s_dead[id >> 3] >> (id & 7) & 1)) continue;
#ifdef HDK_GAME
        if (stage != ev_stage() || !game_enemy_ok(cond)) continue;
        bool rep = false; for (int k = 0; k < MAXE; k++) if (s_e[k].used && s_e[k].id >= 1000 && S[s_e[k].id - 1000].row == id) rep = true;
        if (rep) continue;
#endif
        Enemy *e = add(kind, x, y, z, rot, id); if (!e) continue;
#ifdef HDK_GAME
        ai_init(e, st);
#endif
        if (st == 5 || st == 13 || (cond & 0xffc0) == 0xc0) e->st = S_LIE, e->hp = 0;      // a body
        if (st == 12) e->hp = 1000000, e->life = -1;                           // stands and watches
    }
}

// A program's own figure (metres in the room): the one that walks off into the fog in the first scene of the town. It comes `delay` seconds after the program asks and
// walks on through the staged scene, in which all other monsters stand still (3DS port, enemy_event_create / enemy_event_tick). -2: only read its model, -1: gone.
void enemy_figure(int status, float x, float y, float z, float yaw, float delay) {
    for (int k = 0; k < MAXE; k++) if (s_e[k].id == 999) s_e[k].used = false;
    s_own.on = false; if (status == -2) slot_for(kind_of(0x200)->model);
    if (status >= 0) { s_own.on = true; s_own.x = x; s_own.y = y; s_own.z = z; s_own.yaw = yaw; s_own.wait = (int)(delay * 60); }
}
static void own_tick(void) {
    if (s_own.on && (s_own.wait -= VBL_PER_FRAME) <= 0) { s_own.on = false; Enemy *e = add(0x200, s_own.x * 100, s_own.y * 100, s_own.z * 100, (int)(s_own.yaw * 32768 / 6.2831853f), 999); if (e) e->st = S_WALK; }
    for (int k = 0; k < MAXE; k++) { Enemy *e = &s_e[k]; if (!e->used || e->id != 999) continue; float a = e->angle * 6.2831853f / 32768, v = 80.0f * VBL_PER_FRAME / 60; fx fy;      // 0.8 m a second, the step of its walk
        e->t += VBL_PER_FRAME; e->x += sinf(a) * v; e->z -= cosf(a) * v; if (walk_floor(CM2FX((int)e->x), CM2FX((int)e->z), CM2FX((int)e->y) + FX(.5), &fy)) e->y = fy * 100.0f / 4096; }
}

static float dist_to(const Enemy *e, float *dx, float *dz) { *dx = g_e.pl.x * 100.0f / 4096 - e->x; *dz = g_e.pl.z * 100.0f / 4096 - e->z; return sqrtf(*dx * *dx + *dz * *dz) + .01f; }
#ifdef HDK_GAME
static bool clear_line(const Enemy *e) {             // no wall between him and James (chest height)
    return !col_on() || col_ray_fx(CM2FX((int)e->x), CM2FX((int)e->y), CM2FX((int)e->z), g_e.pl.x, g_e.pl.z, 400, 600) >= 1;
}
#ifdef HDK_EVLOG
void enemy_foe(int kind, int cm, int status) {       // tests: one monster `cm` in front of James, looking at him, nobody else
    memset(s_e, 0, sizeof s_e); float a = g_e.pl.angle * 6.2831853f / 32768;
    Enemy *e = add(kind, g_e.pl.x * 100.0f / 4096 + sinf(a) * cm, g_e.pl.y * 100.0f / 4096, g_e.pl.z * 100.0f / 4096 - cosf(a) * cm, g_e.pl.angle + 16384, 511); if (e) ai_init(e, status);
}
#endif
void enemy_debug(char *b, int n) {
    int c = 0; Enemy *q = NULL; float dx, dz, bd = 1e9f; for (int i = 0; i < MAXE; i++) if (s_e[i].used) { c++; float d = dist_to(&s_e[i], &dx, &dz); if (d < bd) bd = d, q = &s_e[i]; }
    if (q) snprintf(b, n, "E%d %x %d.%d hp%d d%d y%d J%d h%d", c, q->kind, q->st, q->phase, q->hp, (int)bd, (int)(q->y - g_e.pl.y * 100 / 4096), g_jamesHp, s_hold); else snprintf(b, n, "E0");
}
#else
#define clear_line(e) true
#endif
static void die(Enemy *e, bool lying);
static void set_st(Enemy *e, int st) { e->st = st; e->t = 0; }
static void clip_of(int slot, const char *n, int *c, int *len) { actor_slot(slot); *c = actor_clip_find(n); *len = *c >= 0 ? actor_clip_len(*c) : 40; actor_slot(0); }
#ifdef HDK_GAME
// a blow reaches James: he flinches (not from the acid while he strikes), then nothing hits him for a second
static void james_hit(int dmg, bool acid) {
    if (s_dieT || s_safe > 0 || g_jamesHp <= 0) return;
    bool her = ev_glb_crd() >= 0 && actor_is_maria(); g_jamesHp -= dmg; g_enemyHitFlash = 8; s_safe = 105;
    if (g_jamesHp <= 0) { g_jamesHp = 0; s_dieT = 1; s_atk = s_stomp = s_hurtT = 0; sfx_ds(her ? 19041 : 11024, 127); return; }
    sfx_ds(her ? 17029 + g_jamesHp % 5 : 11020 + g_jamesHp % 4, 127);
    if (acid && s_atk) return;
    s_hurtT = 1; s_atk = s_stomp = 0;
}
bool enemy_james_falls(void) { return s_dieT > 0 && s_dieT < 130; }        // the end waits for his fall
#include "../kira/enemyai.h"
#endif
static void hurt(Enemy *e, int dmg, float dx, float dz, float d) {
    if (e->st >= S_DOWN && e->id < 1000) return;
#ifdef HDK_GAME
    if (e->kind == 0x206 && e->st == S_LIE) { if (e->id >= 1000) { script_end(e); e->id = 998; } return; }      // the last blow
    if (e->st != S_RISE && e->type != 12) cry(e);
    int before = e->st, hp0 = e->hp; bool kept = ai_hurt(e, dmg, d > 180 ? -1 : 0);
    if (kept && hp0 == e->hp) return;
    if (e->fam < F_NONE) e->hp = hp0;
    if (e->fam < F_RED)
#endif
    e->hp -= dmg;
#ifdef HDK_GAME
    float hy = e->kind == 0x203 || e->kind == 0x206 ? g_e.pl.y / 4096.0f + .5f : e->y / 100;
    fx_hit(e->x / 100 - dx / d * .15f, hy + (e->fam == F_TYU || before == S_FLOOR || before == S_CRAWL || before == S_FALL ? .15f : 1.05f), e->z / 100 - dz / d * .15f, e->kind == 0x203 || e->kind == 0x206 ? g_e.pl.y / 4096.0f : e->y / 100, -dx / d, -dz / d, d > 180);
#endif
#ifdef HDK_GAME
    if (e->fam < F_TYU) {                              // the blow drives him back, half of the rest every 1/60 s; a swung weapon also to the side it goes to
        int w = s_weaponId, cm = w == 13 ? 32 : w == 14 ? 40 : w == 4 || w == 10 ? 24 : w == 6 ? 48 : w == 8 ? 60 : 0; float k = w == 13 || w == 14 ? s_side ? .45f : -.45f : 0, x = -dx / d, z = -dz / d;
        e->px = (x - z * k) * cm; e->pz = (z + x * k) * cm;
    } else
#endif
    if (e->kind != 0x208 && e->kind != 0x209 && e->kind != 0x206 && e->kind != 0x203) { e->x -= dx / d * 12; e->z -= dz / d * 12; }
#ifdef HDK_GAME
    if (kept) return;
    if (e->fam != F_NONE) { ai_die(e, before == S_FLOOR || before == S_FALL || before == S_CRAWL); return; }
#endif
    if (e->hp > 0) { if (e->st != S_ATTACK || dmg > 150) set_st(e, S_HURT); return; }
    die(e, false);
}
static void die(Enemy *e, bool lying) {
    set_st(e, S_DOWN); if (lying) e->t = 100000;                                // already on the floor: no second fall
#ifdef HDK_GAME
    static const float BACK[4] = { .1f, .1f, .2f, .4f }; bool back = e->fam != F_NONE && rnd01() < BACK[lvl()];      // some are there again the next time
#else
    bool back = false;
#endif
    if (e->id >= 0 && e->id < 512 && !back) s_dead[e->id >> 3] |= 1 << (e->id & 7);
#ifdef HDK_GAME
    game_kill(e->kind); fx_pool(e->x / 100, e->y / 100, e->z / 100);
#endif
}

#ifdef HDK_GAME
static void ai_die(Enemy *e, bool fell) { die(e, fell); }
#endif

// weapons: item, power, reach cm, time before it lands and until the next (1/60 s), sound
#ifdef HDK_GAME
// powers and sounds as in the 3DS port's tables; `hit` is the moment the weapon comes down in the clip (frames 12..15 of 22), `all` its end
static const struct { u8 item; s16 power, reach; u8 hit, all; const char *clip; int se, hitSe; } W[] = {
    { 13, 100, 190, 31, 58, "swing", 11027, 11032 }, { 14, 120, 220, 31, 58, "swing", 11027, 11040 }, { 15, 400, 230, 31, 80, "swing", 11039, 11038 }, { 16, 160, 180, 31, 46, "swing", 11046, 0 },
    { 4, 120, 1500, 2, 34, "shot", 11048, 0 }, { 6, 600, 1000, 2, 70, "shot", 11051, 0 }, { 8, 500, 1800, 2, 90, "shot", 11048, 0 }, { 12, 60, 220, 4, 20, "shot", 11047, 0 },
    { 17, 60, 180, 31, 58, "swing", 17034, 17035 }, { 10, 150, 1500, 2, 34, "shot", 11028, 0 } };         // Maria: cleaver, revolver
static bool on_floor(const Enemy *e) { return e->st == S_FLOOR || e->st == S_FALL || (e->st == S_CRAWL); }
static void james_attack(int down) {
    if (s_stomp) {                                    // the foot comes down on the one at his feet: the end of him
        int c = actor_clip_find("stomp"), len = c >= 0 ? actor_clip_len(c) : 60, was = s_stomp; s_stomp += VBL_PER_FRAME; g_scriptLock = true;
        if (was < len * 3 / 10 && s_stomp >= len * 3 / 10) {
            Enemy *b = NULL; float dx, dz, bd = 150; for (int i = 0; i < MAXE; i++) if (s_e[i].used && on_floor(&s_e[i])) { float d = dist_to(&s_e[i], &dx, &dz); if (d < bd) bd = d, b = &s_e[i]; }
            if (b) { b->st = S_FLOOR; s_weaponId = 0; float d = dist_to(b, &dx, &dz); sfx_ds(11032, 110); sfx_ds(11021, 100); hurt(b, 20000, dx, dz, d); }
        }
        if (s_stomp >= len) s_stomp = 0;
        return;
    }
    if (!(keysHeld() & KEY_L)) down &= ~KEY_A;          // A alone is for looking and taking: he strikes, shoots and kicks only while L is held (AKIRA, 2026-12-26)
    if (!s_atk && s_combo) { if (keysHeld() & KEY_L) down |= KEY_A; else s_combo = 0; }
    if (!s_atk && (down & KEY_A)) {
        Enemy *b = NULL; float dx, dz, bd = 130; float fa = g_e.pl.angle * 6.2831853f / 32768;
        for (int i = 0; i < MAXE; i++) if (s_e[i].used && on_floor(&s_e[i])) { float d = dist_to(&s_e[i], &dx, &dz); if (d < bd && (d < 60 || (-dx * sinf(fa) + dz * cosf(fa)) / d > .3f)) bd = d, b = &s_e[i]; }
        if (b) { dist_to(b, &dx, &dz); g_e.pl.angle = (int)(atan2f(-dx, dz) * (32768 / 6.2831853f)) & 32767; s_stomp = 1; s_combo = 0; return; }
    }
    int w = game_weapon(), k = -1; for (int i = 0; i < (int)(sizeof W / sizeof *W); i++) if (W[i].item == w) k = i;
    if (!s_atk) {
        if (k < 0 || !(down & KEY_A)) return;
        bool near_ = false; float dx, dz; Enemy *b = NULL; float bd = W[k].reach * 1.6f + 200;
        for (int i = 0; i < MAXE; i++) { Enemy *e = &s_e[i]; if (!e->used || (e->st >= S_DOWN && e->id < 1000) || e->life < 0) continue; float d = dist_to(e, &dx, &dz) + (on_floor(e) ? 100 : 0); if (d < bd && clear_line(e)) { bd = d; b = e; near_ = true; } }
        if (near_) { dist_to(b, &dx, &dz); g_e.pl.angle = (int)(atan2f(-dx, dz) * (32768 / 6.2831853f)) & 32767; }      // turn to the nearest
        bool gun = w == 4 || w == 6 || w == 8 || w == 10;
        if (gun && !game_ammo_use()) { sfx_ds(0x2ee5, 100); return; }
        s_atk = k + 1; s_atkT = s_combo ? 10 : w == 16 ? 22 : 0; s_atkHit = s_again = s_back = s_turnT = 0; if (W[k].se) sfx_ds(W[k].se, W[k].reach > 250 ? 127 : 100);
    }
    k = s_atk - 1; w = W[k].item; g_scriptLock = true; bool swung = w == 13 || w == 14 || w == 17;
    if ((down & KEY_A) && swung && s_atkT > 16) s_again = 1;                       // pressed again during the blow: the short one follows
    if (s_back) {                                                                  // it met somebody: the weapon springs back (normal and hard, as in the game)
        int q = s_back - 3 + VBL_PER_FRAME * 2; s_atkT -= q / 3; s_back = q % 3 + 3; if (s_atkT > 10) return;
        s_atk = s_combo = 0; if (s_again && (keysHeld() & KEY_L)) { s_combo = 1; james_attack(0); }
        return;
    }
    s_atkT += VBL_PER_FRAME;
    if (!s_atkHit && s_atkT >= W[k].hit) {
        s_atkHit = 1; int power = s_combo ? W[k].power * 4 / 5 : W[k].power; game_attack(power, w);
        float fa = g_e.pl.angle * 6.2831853f / 32768, fxv = sinf(fa), fzv = -cosf(fa); Enemy *b = NULL; float bd = W[k].reach;
        bool gun = w == 4 || w == 6 || w == 8 || w == 10;
        for (int i = 0; i < MAXE; i++) {
            Enemy *e = &s_e[i]; float dx, dz; if (!e->used || (e->st >= S_DOWN && e->id < 1000) || e->life < 0) continue;
            float d = dist_to(e, &dx, &dz), front = (-dx * fxv - dz * fzv) / d; if (d < 60) front = 1;
            if (d < bd && front > (gun ? .94f : .5f) && clear_line(e)) { bd = d; b = e; }
        }
        if (b) {
            float dx, dz, d = dist_to(b, &dx, &dz); bool low = on_floor(b); if (W[k].hitSe) sfx_ds(W[k].hitSe, 110);
            s_weaponId = w; hurt(b, w == 6 ? (int)(power * (1.1f - d / 1000)) : power, dx, dz, d);
            if ((w == 13 || w == 14) && lvl() >= 2 && !low) s_back = 3;
        }
    }
    if (s_atkT >= W[k].all) {
        s_atk = s_combo = 0;
        if (swung) { s_side ^= 1; if (s_again && (keysHeld() & KEY_L)) { s_combo = 1; james_attack(0); } else s_turnT = 1; }      // it rests on the other shoulder now
    }
}
bool game_player_clip(int *t60, int *clip) {
    if ((s_hold && !s_dieT) || (s_dieT && s_lift.on)) { int c = actor_clip_find("hurt"); if (c >= 0) { *clip = c; *t60 = 14 + (g_vbl >> 3 & 3); return true; } }
    if (s_dieT || s_hurtT || s_stomp) {
        int c = actor_clip_find(s_dieT ? "die" : s_hurtT ? "hurt" : "stomp"); if (c >= 0) { *clip = c; *t60 = s_dieT ? s_dieT : s_hurtT ? s_hurtT : s_stomp; return true; }
    }
    if (!s_atk && s_turnT && !g_scriptLock && !(keysHeld() & (KEY_UP | KEY_DOWN))) { int c = actor_clip_find(s_side ? "turn" : "turn2"); if (c >= 0) { *clip = c; *t60 = s_turnT; return true; } }
    if (!s_atk && g_e.ready && !g_scriptLock && !(keysHeld() & (KEY_UP | KEY_DOWN))) {      // the weapon held ready
        int w = game_weapon(); bool gun = w == 4 || w == 6 || w == 8 || w == 10; int c = actor_clip_find(gun ? "aim" : s_side ? "ready2" : "ready"); if (c >= 0) { *clip = c; *t60 = gun ? 0 : g_vbl; return true; }
    }
    if (!s_atk) return false;
    int c = actor_clip_find(s_side && W[s_atk - 1].clip[1] == 'w' ? "swing2" : W[s_atk - 1].clip); if (c < 0) c = actor_clip_find(W[s_atk - 1].clip); if (c < 0) return false;
    *clip = c; *t60 = s_atkT; return true;
}
static void maria_tick(void) {                       // she walks behind James while flag 15 is set
    bool want = ev_flag(15); if (!want) { s_maria = false; return; }
    if (!s_slotModel[1][0]) { actor_slot(1); bool ok = actor_load("mar_lll_mar"); actor_slot(0); strcpy(s_slotModel[1], ok ? "mar_lll_mar" : "-"); }
    float px = g_e.pl.x * 100.0f / 4096, pz = g_e.pl.z * 100.0f / 4096; fx fy;
    if (!s_maria) { s_maria = true; s_mat = s_trN; float a = g_e.pl.angle * 6.2831853f / 32768; s_mx = px - sinf(a) * 90; s_mz = pz + cosf(a) * 90; if (!walk_floor(CM2FX((int)s_mx), CM2FX((int)s_mz), g_e.pl.y + FX(.5), &fy)) s_mx = px, s_mz = pz; s_my = g_e.pl.y * 100.0f / 4096; }
    float dx = px - s_mx, dz = pz - s_mz, d = sqrtf(dx * dx + dz * dz) + .01f; s_mwalk = d > (s_mwalk ? 110 : 160); if (!s_mwalk) s_mrun = false; else if (d > 320) s_mrun = true; else if (d < 200) s_mrun = false;
    if (d > 900) { s_maria = false; return; }
    if (!s_mwalk) return;
    float gap = d; { float tx, tz; if (trail_next(s_mx, s_mz, &s_mat, &tx, &tz)) { dx = tx - s_mx; dz = tz - s_mz; d = sqrtf(dx * dx + dz * dz) + .01f; } }
    float v = (s_mrun ? 270.0f : 140.0f) * VBL_PER_FRAME / 60; (void)gap;
    { int w = (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)), t = ((w - s_ma) << 17) >> 17, m = DEG(6) * VBL_PER_FRAME; s_ma = (s_ma + (t > m ? m : t < -m ? -m : t)) & 32767; }      // she turns, she does not jump round
    float nx = s_mx + dx / d * v, nz = s_mz + dz / d * v;
    if (walk_floor(CM2FX((int)nx), CM2FX((int)nz), CM2FX((int)s_my) + FX(.4), &fy)) { s_mx = nx; s_mz = nz; s_my = fy * 100.0f / 4096; s_mt = (s_mt + (int)(v * 65536 / (s_mrun ? 255 : 125))) & 65535; }      // her steps follow the way she goes (metres a loop: tools/check/strides.py)
    else { s_mat++; if (gap > 400) s_maria = false; }
}
#endif

void enemy_update(bool locked, int down) {
    if (g_enemyHitFlash > 0) g_enemyHitFlash--;
#ifdef HDK_GAME
    own_tick();
    if (!game_on() || g_demoOn || locked) { sfx_radio(0); if (!game_on() || g_demoOn) return; }
    if (g_jamesHp > 0) s_dieT = 0, s_lift.on = 0;
    if (s_dieT) { if (lip_lifts()) { g_scriptLock = true; return; } s_dieT += VBL_PER_FRAME; g_scriptLock = true; return; }
    if (s_turnT) { s_turnT += VBL_PER_FRAME; if (s_atk || s_turnT > (s_side ? 40 : 27) || (keysHeld() & (KEY_UP | KEY_DOWN))) s_turnT = 0; }
    trail_tick(); scripts_tick(); maria_tick(); if (s_safe > 0) s_safe -= VBL_PER_FRAME;
    james_held(down);
    if (s_hold) ; else if (s_hurtT) { s_hurtT += VBL_PER_FRAME; g_scriptLock = true; if (s_hurtT > 68) s_hurtT = 0; }
    else if (!locked || s_atk || s_stomp) { james_attack(down); if (!locked && !s_atk && !s_stomp) g_scriptLock = false; }      // (the last picture of a blow already shows the pose after it, not James standing)
#endif
#ifdef HDK_GAME
    if (!locked) {                                    // the radio (item 19): static for anything alive and moving near James, louder as it comes closer
        float bd = 1100, dx, dz; if (ev_have_item(19)) for (int i = 0; i < MAXE; i++) { const Enemy *e = &s_e[i]; if (!e->used || e->st >= S_DOWN || e->st == S_STAY || e->life < 0 || e->kind == 0x208) continue; float d = dist_to(e, &dx, &dz); if (d < bd) bd = d; }
        int v = bd < 1100 ? (int)((1 - bd / 1100) * 90) + 6 : 0; if (v) v = v * (85 + (int)(rnd01() * 15)) / 100; sfx_radio(v);
    }
#endif
    for (int i = 0; i < MAXE; i++) {
        Enemy *e = &s_e[i]; if (!e->used || e->id == 999) continue;
        const Kind *k = kind_of(e->kind); int c, len; e->t += VBL_PER_FRAME;
#ifdef HDK_GAME
        if (e->px || e->pz) {                         // driven back by a blow
            float m = VBL_PER_FRAME > 2 ? .875f : .75f, x = e->px * m, z = e->pz * m; e->px -= x; e->pz -= z; if (e->px * e->px + e->pz * e->pz < .25f) e->px = e->pz = 0;
            fx fy, X = (fx)(e->x * 40.96f), Y = (fx)(e->y * 40.96f), Z = (fx)(e->z * 40.96f);
            if (col_on()) { if (col_move_fx(&X, &Y, &Z, (fx)(x * 40.96f), (fx)(z * 40.96f), 600, 125)) e->x = X / 40.96f, e->y = Y / 40.96f, e->z = Z / 40.96f; }
            else if (walk_floor(CM2FX((int)(e->x + x)), CM2FX((int)(e->z + z)), CM2FX((int)e->y) + FX(.4), &fy)) e->x += x, e->z += z, e->y = fy * 100.0f / 4096;
        }
#endif
        if (e->st == S_DOWN) {
            if (e->kind == 0x206 && e->y > g_e.pl.y * 100.0f / 4096) { e->y -= 80 * VBL_PER_FRAME / 60.0f; if (e->y > g_e.pl.y * 100.0f / 4096) continue; }
            clip_of(e->slot, "down", &c, &len); if (e->t < len) continue;
            set_st(e, S_LIE);
#ifdef HDK_GAME
            if (e->id >= 1000) { script_end(e); e->id = 998; }
#endif
            continue;
        }
        if (e->st == S_LIE || e->life < 0 || locked) continue;
#ifdef HDK_GAME
        if (e->fam != F_NONE && e->st < S_DOWN) { e->t -= VBL_PER_FRAME; e->life += VBL_PER_FRAME; ai_tick(i); continue; }
#endif
        float dx, dz, d = dist_to(e, &dx, &dz); e->life += VBL_PER_FRAME;
#ifdef HDK_GAME
        if (e->id >= 1000) {                        // clocks of the fights: he leaves by himself
            int lim = e->kind == 0x208 ? (S[e->id - 1000].status == 15 ? 60 * 5 : 60 * 100) : e->kind == 0x209 && S[e->id - 1000].done ? 60 * 90 : 0;
            if (lim && e->life > lim) { if (e->kind == 0x208) { script_end(e); e->used = false; } else set_st(e, S_DOWN); continue; }
        }
#endif
        if (e->st == S_HURT) { clip_of(e->slot, "hurt", &c, &len); if (e->t >= (len < 45 ? len : 45)) set_st(e, S_WALK); continue; }
        if (e->st == S_ATTACK) {
            clip_of(e->slot, "attack", &c, &len);
            if (e->t - VBL_PER_FRAME < len * 2 / 5 && e->t >= len * 2 / 5 && d < k->reach * 1.15f && clear_line(e)) {
#ifdef HDK_GAME
                james_hit(k->dmg, false);
#else
                g_jamesHp -= k->dmg; g_enemyHitFlash = 8;
#endif
            }
            if (e->t >= len + 20) set_st(e, S_WALK);
            continue;
        }
        if (e->st == S_IDLE) { if ((d < k->sight * (g_e.light ? 1.0f : .7f) && clear_line(e)) || e->id >= 1000) set_st(e, S_WALK); continue; }
        int want = (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)) & 32767, df = ((want - e->angle) << 17) >> 17, step = DEG(4) * VBL_PER_FRAME;
        e->angle = (e->angle + (df > step ? step : df < -step ? -step : df)) & 32767;
        if (d < k->reach * .85f) { if (abs(df) < DEG(30)) set_st(e, S_ATTACK); continue; }
        if (d > k->sight * 1.6f && e->id < 1000) { set_st(e, S_IDLE); continue; }
        float a = e->angle * 6.2831853f / 32768, v = k->speed * VBL_PER_FRAME / 60, nx = e->x + sinf(a) * v, nz = e->z - cosf(a) * v; fx fy;
        for (int j = 0; j < MAXE; j++) if (j != i && s_e[j].used && s_e[j].st < S_DOWN) { float ox = nx - s_e[j].x, oz = nz - s_e[j].z, o = sqrtf(ox * ox + oz * oz) + .01f; if (o < 60) { nx += ox / o * 3; nz += oz / o * 3; } }
#ifdef HDK_GAME
        if (col_on()) {
            fx X = (fx)(e->x * 40.96f), Y = (fx)(e->y * 40.96f), Z = (fx)(e->z * 40.96f); bool fly = e->kind == 0x203 || e->kind == 0x206;
            if (fly) e->x = nx, e->z = nz;
            else if (col_move_fx(&X, &Y, &Z, (fx)(nx * 40.96f) - X, (fx)(nz * 40.96f) - Z, 600, 125)) e->x = X / 40.96f, e->y = Y / 40.96f, e->z = Z / 40.96f;
            continue;
        }
#endif
        fx fy0 = CM2FX((int)e->y) + FX(.4);
        if (walk_floor(CM2FX((int)nx), CM2FX((int)nz), fy0, &fy)) e->x = nx, e->z = nz, e->y = fy * 100.0f / 4096;
        else if (walk_floor(CM2FX((int)nx), CM2FX((int)e->z), fy0, &fy)) e->x = nx, e->y = fy * 100.0f / 4096;
        else if (walk_floor(CM2FX((int)e->x), CM2FX((int)nz), fy0, &fy)) e->z = nz, e->y = fy * 100.0f / 4096;
    }
}

#ifdef HDK_GAME
// Bodies are solid. The rule of the original as the 3DS port sh23ds found it (enemy_push_apart): whoever walks into the other gives way; James is 35 cm wide, the
// monsters 30 (Lying Figure, Mannequin, nurse, Pyramid Head), 20 (creepers), 50 (the hotel pair). x0, z0: where James stood before his step. The dead lie flat: no body.
static float body_of(const Enemy *e) {
    if (!e->used || e->id == 999 || e->life < 0 || e->st >= S_DOWN || e->type == 12) return 0;
    if (e->fam == F_IKE || e->fam == F_BOS || e->fam == F_NONE) return 0;      // they hang in the air or fly
    return e->fam == F_TYU ? 45 : on_floor(e) ? 55 : e->fam == F_ONI ? 85 : 65;
}
#ifdef HDK_EVLOG
int g_bodyT[4];                                      // tests: pictures with a monster near, with bodies 10 cm or more in each other, 25 cm or more, worst (cm)
static void body_meter(void) { float jy = g_e.pl.y * 100.0f / 4096; for (int i = 0; i < MAXE; i++) { Enemy *e = &s_e[i]; float dx, dz, r = body_of(e), d = dist_to(e, &dx, &dz); if (!r || d > 300 || fabsf(e->y - jy) > 120) continue; int o = (int)(r - d); g_bodyT[0]++; if (o >= 10) g_bodyT[1]++; if (o >= 25) g_bodyT[2]++; if (o > g_bodyT[3]) g_bodyT[3] = o; } }
#endif
void bodies_apart(fx x0, fx z0) {
    if (!game_on() || g_demoOn || g_jamesHp <= 0 || s_hold || g_boat) return;
    if (g_scriptLock && !s_atk && !s_stomp && !s_hurtT) return;                  // a scene places him
#ifdef BODY_OLD
    body_meter(); return;
#endif
    Pose *p = &g_e.pl; float jy = p->y * 100.0f / 4096; bool walked = abs(p->x - x0) + abs(p->z - z0) > 8;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < MAXE; i++) {
        Enemy *e = &s_e[i]; float r = body_of(e); if (!r || fabsf(e->y - jy) > 120) continue;
        float dx, dz, d = dist_to(e, &dx, &dz); if (d >= r) continue;
        if (d < 1) { float a = p->angle * 6.2831853f / 32768; dx = -sinf(a); dz = cosf(a); d = 1; }
        float o = r - d + .5f; if (o > 35) o = 35;                               // at most his own width a picture
        bool path = e->fam == F_RED && (e->phase == B_LEAVE || e->wait > 0);     // on the stairs he keeps to his way
        if (walked || path || s_hurtT) {                                         // James gives way; what a wall leaves over is the monster's
            col_on() ? (void)col_move_fx(&p->x, &p->y, &p->z, (fx)(dx / d * o * 40.96f), (fx)(dz / d * o * 40.96f), 900, 130) : (void)0;
            d = dist_to(e, &dx, &dz); if (d >= r || path) continue; if (d < 1) d = 1; o = r - d; if (o > 35) o = 35;
        }
        fx X = (fx)(e->x * 40.96f), Y = (fx)(e->y * 40.96f), Z = (fx)(e->z * 40.96f);
        if (col_on() && col_move_fx(&X, &Y, &Z, (fx)(-dx / d * o * 40.96f), (fx)(-dz / d * o * 40.96f), 600, 125)) e->x = X / 40.96f, e->y = Y / 40.96f, e->z = Z / 40.96f;
    }
#ifdef HDK_EVLOG
    body_meter();
#endif
}
#endif
bool enemy_near(int cm) {
    float dx, dz; for (int i = 0; i < MAXE; i++) if (s_e[i].used && s_e[i].st < S_DOWN && dist_to(&s_e[i], &dx, &dz) < cm) return true;
    return false;
}

static void draw_fig(int slot, float x, float y, float z, int angle, const char *clip, int t, int fine) {      // fine: 0 plain, 1 its own skin, 2 its own skin on the lighter mesh (plain, if it has none)
    actor_slot(slot);
    if (actor_ready()) {
        int c = actor_clip_find(clip); if (c < 0) c = actor_clip_find("idle"); if (c < 0) c = 0;
        // The plain figure saves nothing where there is no lighter mesh (Pyramid Head: 900 polygons plain, 921 in his own skin), and the lighter mesh is about half
        // of the plain one: in a crowded picture he lost his skin for the rest of the fight. Plain is left for skins that have no room.
        fine = fine == 1 || !actor_has_mid() ? 1 : 2;
        actor_fine(fine == 1 || (fine == 2 && actor_has_mid())); if (fine == 2) actor_mid(true); u32 lit = actor_lit((int)(x * 40.96f), (int)(y * 40.96f), (int)(z * 40.96f), false); glPushMatrix();
        glTranslatef32((int)(x * 40.96f), (int)(y * 40.96f), (int)(z * 40.96f));
        glRotateYi(-angle);
        glBindTexture(GL_TEXTURE_2D, 0); 
        glPolyFmt(POLY_ALPHA(31) | actor_cull() | POLY_FOG | POLY_ID(2) | lit);
        if (t < 0) actor_draw_at(c, (-1 - t) * actor_clip_poses(c) >> 8); else actor_draw(c, t);      // below 0: 1/65536 of the clip
        glPopMatrix(1);
    }
    g_actorWho = 0; actor_slot(0);
}
void enemy_own_draw(void) {                          // in a staged scene: only the program's figure
    for (int i = 0; i < MAXE; i++) { Enemy *e = &s_e[i]; if (e->used && e->id == 999) draw_fig(e->slot, e->x, e->y, e->z, e->angle, "walk", e->t, 1); }
}
void enemy_draw(void) {
    static const char *const n[] = { "idle", "walk", "attack", "hurt", "attack", "down", "lie", "rise", "crawl", "down", "lie" };
    extern int g_figFew, g_starve; int skins = g_starve ? 0 : g_figFew ? 1 : 2;      // the full mesh for the two in front, the lighter one for the rest
    int drawn = 0;                                 // at most four figures a frame, the nearest rooms are small
    for (int i = 0; i < MAXE && drawn < 4; i++) { Enemy *e = &s_e[i]; float dx, dz; if (!e->used || dist_to(e, &dx, &dz) > 2200) continue; drawn++; g_actorWho = 4 + i; draw_fig(e->slot, e->x, e->y, e->z, e->angle, e->clip && e->st < S_DOWN ? e->clip : (e->st == S_ATTACK || e->st == S_STAY) && e->alt ? "attack2" : e->st == S_FLOOR && e->alt ? "writhe" : e->st == S_HURT && e->hc ? e->hc : n[e->st], e->t + (e->st < S_ATTACK ? i * 13 : 0), skins > 0 && dx * dx + dz * dz < 800.0f * 800.0f && skins-- ? 1 : 2); }
#ifdef HDK_GAME
    if (game_on() && s_maria && s_slotModel[1][0] == 'm') draw_fig(1, s_mx, s_my, s_mz, s_ma, s_mwalk ? s_mrun ? "run" : "walk" : "idle", s_mwalk ? -1 - s_mt : g_vbl, true);
    if (g_boat) {
        if (strcmp(s_slotModel[3], "boat_boat")) { actor_slot(3); if (actor_load("boat_boat")) strcpy(s_slotModel[3], "boat_boat"); actor_slot(0); }
        draw_fig(3, g_e.pl.x * 100.0f / 4096, g_e.pl.y * 100.0f / 4096, g_e.pl.z * 100.0f / 4096, g_e.pl.angle, "idle", 0, true);
    }
#endif
}

// one soft patch under each (render.c); a lying one is longer than wide
void enemy_shadows(void) {
    extern void shadow_blob(fx, fx, fx, int, int, int, int);
    for (int i = 0; i < MAXE; i++) { Enemy *e = &s_e[i]; float dx, dz; if (!e->used || dist_to(e, &dx, &dz) > 1500) continue;
        if (kind_of(e->kind) == kind_of(0x202) || e->kind >= 0x20c) { shadow_blob(CM2FX((int)e->x), CM2FX((int)e->y), CM2FX((int)e->z), e->angle, 13, 15, 16); continue; }      // insects: a hand's breadth
        bool low = on_floor(e) || e->st >= S_DOWN; shadow_blob(CM2FX((int)e->x), CM2FX((int)e->y), CM2FX((int)e->z), e->angle, low ? 45 : 42, low ? 80 : 44, low ? 20 : 26); }
#ifdef HDK_GAME
    if (game_on() && s_maria && s_slotModel[1][0] == 'm') shadow_blob(CM2FX((int)s_mx), CM2FX((int)s_my), CM2FX((int)s_mz), s_ma, 32, 38, 26);
#endif
}

#ifdef HDK_PT
#include "game.h"
void pt_enemy_get(int i, float *o) {
    const Enemy *e = &s_e[i]; const Tile *t = tile_of(g_room.name); static const u8 K[14] = { 1, 2, 4, 11, 6, 10, 8, 3, 5, 7, 9, 0, 4, 4 }; int k = e->kind - 0x200;
    o[0] = e->used && t; if (!e->used || !t) return;
    o[1] = (e->x / 100 + t->ox) * 500; o[2] = -(e->y / 100 + t->oy) * 500; o[3] = -(e->z / 100 + t->oz) * 500; o[4] = e->st >= S_DOWN && !(e->id >= 1000 && e->st == S_LIE && e->hp > 0) ? 0 : e->hp; o[5] = k >= 0 && k < 14 ? K[k] : 0; o[6] = e->id; o[7] = e->st;
}
void pt_enemy_hurt(int i, int dmg) { if (s_e[i].used) hurt(&s_e[i], dmg, 0, 1, 1); }
void pt_enemy_clear(void) { for (int i = 0; i < MAXE; i++) if (s_e[i].used && s_e[i].id < 999) s_e[i].used = false; }
#endif
// the monsters as the camera module wants them (kira/gcam.c): place in metres in the room, w = lying down
int enemy_for_camera(float (*p)[4], int max) {
    int n = 0;
    for (int i = 0; i < MAXE && n < max; i++) if (s_e[i].used && s_e[i].hp > 0) { p[n][0] = s_e[i].x / 100; p[n][1] = s_e[i].y / 100; p[n][2] = s_e[i].z / 100; p[n++][3] = s_e[i].st == S_DOWN || s_e[i].st == S_LIE || s_e[i].st == S_FLOOR || s_e[i].st == S_CRAWL; }
    return n;
}
