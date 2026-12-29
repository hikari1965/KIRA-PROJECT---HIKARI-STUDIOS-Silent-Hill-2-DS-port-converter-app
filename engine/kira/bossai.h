// Pyramid Head (stairwell, roof), his two hotel brothers and the hospital chase, and the Abstract Daddy. Rules and numbers: the open 3DS port
// (sh23ds enemy.c red_*, oni_*, pap_*), written anew for the DS engine (centimetres, 1/60 s). Included by engine/kira/enemyai.h. GPL-3.0-or-later.
// e->phase: what he is doing; e->clip: the clip on screen; e->ft its time; e->cnt blows struck; e->clock what is left of the fight
enum { B_WALK, B_BLOW, B_HOLD, B_BACK, B_FLINCH, B_FLOOR, B_RISE, B_RUSH, B_SWINGS, B_LEAVE, B_WAIT };
static int s_hold;                                                              // James is held: ticks left; every button press shortens it
static float s_holdHurt, s_holdRate = .2f;                                                       // (s_weaponId, enemy.c: the weapon of the blow that lands now (0 = foot)
static void james_grab(const s16 *m) { if (s_dieT || g_jamesHp <= 0) return; s_hold = m[lvl()]; s_holdHurt = 0; s_holdRate = .2f; s_atk = s_stomp = s_hurtT = 0; }
static void james_held(int down) {
    if (!s_hold) return;
    g_scriptLock = true; int n = 0; for (unsigned k = down & ~KEY_TOUCH; k; k &= k - 1) n++;
    s_hold -= n * 4 + (lvl() ? (g_vbl >> 1 & 1) : VBL_PER_FRAME); if (s_hold < 0) s_hold = 0;
    s_holdHurt += s_holdRate * VBL_PER_FRAME; int h = (int)s_holdHurt; s_holdHurt -= h; g_jamesHp -= h; if (h) g_enemyHitFlash = 3;
    if (g_jamesHp <= 0) { g_jamesHp = 0; s_hold = 0; s_dieT = 1; sfx_ds(11024, 127); } else if (!s_hold) s_safe = 60;
}
static void bclip(Enemy *e, const char *c, int phase) { e->clip = c; e->ft = 0; e->t = 0; e->hit = false; e->phase = phase; }
static bool badv(Enemy *e, float rate, int frames, float *a, float *b) {        // plays on; a..b: the source frames passed; true: the clip ended
    int c, len; clip_of(e->slot, e->clip, &c, &len); if (len < 1) len = 1;
    *a = e->ft * frames / len; e->ft += VBL_PER_FRAME * rate; *b = e->ft * frames / len; e->t = (int)e->ft; return e->ft >= len;
}
static bool blow(Enemy *e, float d, int off, float a, float b, int f0, int f1, int reach, int arc, int dmg) {
    if (e->hit || b < f0 || a > f1 || d > reach || off > DEG(arc) || !clear_line(e)) return false;
    e->hit = true; if (dmg) james_hit(dmg, false); return true;
}
static bool stepped(float a, float b, int n, int f) { a -= (int)(a / n) * n; b -= (int)(b / n) * n; return b >= a ? a < f && b >= f : a < f || b >= f; }
static void place_cm(float X, float Z, float *x, float *z) { const Tile *t = tile_of(g_room.name); if (t) *x = (X / 500 - t->ox) * 100, *z = (-Z / 500 - t->oz) * 100; }
// straight to a point of the stage (his way out needs no collision); true: there
static bool walk_path(Enemy *e, float X, float Z, float v, int turn) {
    float x = e->x, z = e->z; fx fy; place_cm(X, Z, &x, &z); float dx = x - e->x, dz = z - e->z, d = sqrtf(dx * dx + dz * dz); if (d < 10) return true;
    turn_to(e, (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)) & 32767, turn); float l = v * VBL_PER_FRAME / 60; if (l > d) l = d; e->x += dx / d * l; e->z += dz / d * l;
    if (walk_floor(CM2FX((int)e->x), CM2FX((int)e->z), CM2FX((int)e->y) + FX(.5), &fy)) e->y = fy * 100.0f / 4096;
    return false;
}
#include "bossai2.h"
static void boss_init(Enemy *e, int status) {
    if (e->fam >= F_IKE) { e->type = status; e->st = S_WALK; if (e->fam == F_IKE) lip_init(e); else if (e->fam == F_EDI) eddie_init(e, status); else last_init(e, status); return; }
    static const s16 RV[4] = { 600, 2400, 4000, 5000 }, RE[4] = { 200, 700, 1000, 1200 }, RT[4] = { 20, 90, 180, 300 }, OE[4] = { 300, 500, 1300, 1500 }, OT[4] = { 60, 180, 300, 3600 }, OV[4] = { 1200, 5000, 9000, 20000 };
    static const s16 PV[2][4] = { { 500, 750, 1000, 2000 }, { 900, 2500, 5000, 7000 } }, PE[2][4] = { { 150, 285, 380, 500 }, { 300, 400, 600, 800 } };
    int L = lvl(); e->type = status; e->st = S_WALK; e->hp = 1000000; e->clock = 0; e->cnt = 0;
    if (e->fam == F_RED) { e->end = RE[L]; if (status == 6) e->hp = RV[L], e->end = e->end * 3 / 10, e->clock = RT[L] * 60; }
    else if (e->fam == F_ONI) { e->end = OE[L]; if (status == 6) e->hp = OV[L], e->clock = OT[L] * 60; if (status == 15) e->end /= 2, e->wait = 180, se_at(e, 16119, 1); }
    else { bool fight = status == 6; e->hp = PV[fight][L]; e->end = PE[fight][L]; e->homeA = e->angle; }
    e->hpMax = e->hp; e->endMax = e->end; bclip(e, status == 12 ? "bars" : "walk", B_WALK);
}
static float tired(const Enemy *e) { return .25f + .75f * (e->endMax ? (float)e->end / e->endMax : 1); }

// ---- 0x208: he cannot be killed; the fight ends by the clock or when he has had enough, then he walks down the stairs
// the flights of ap88 (the port's red_stairs): James up at the landing: he climbs by two points and then comes straight at him; James down again: he comes back down by two others
static bool red_stairs(Enemy *e, float d, int off, float v, int turn, float *a, float *b) {
    static const float P[4][2] = { { 98850, -99400 }, { 99200, -99000 }, { 98850, -99400 }, { 100000, -101000 } }; const Tile *t = tile_of(g_room.name); if (!t) return false;
    float zj = -(g_e.pl.z / 4096.0f + t->oz) * 500, ze = -(e->z / 100 + t->oz) * 500;
    if (e->wait < 0 || e->wait > 5) e->wait = 0;
    if (!e->wait) { if (zj > -99300) e->wait = 1; else if (ze > -99400 && zj < -99400) e->wait = 4; }
    if (e->wait && ((zj < -99400 && ze < -99400) || (e->wait > 3 && d < 100))) e->wait = 0;
    if (!e->wait) return false;
    badv(e, .625f * v / 62, 30, a, b); if (stepped(*a, *b, 30, 2) || stepped(*a, *b, 30, 17)) se_at(e, 16113, 1);
    float X, Z; if (e->wait == 3) X = (g_e.pl.x / 4096.0f + t->ox) * 500, Z = zj; else { const float *q = P[e->wait > 3 ? e->wait - 2 : e->wait - 1]; X = q[0]; Z = q[1]; }
    if ((e->wait != 3 || d > 60) && walk_path(e, X, Z, v, turn) && e->wait != 3) e->wait = e->wait == 5 ? 0 : e->wait + 1;
    if (e->wait <= 3 && d < 300 && off < DEG(7) && e->ft >= 40 && g_jamesHp > 0 && clear_line(e)) { bool l = e->cnt > 2 || ze >= -99500; bclip(e, l ? "long" : "attack", B_BLOW); e->cnt = l ? 0 : e->cnt + 1; e->wait = 1; }
    return true;
}
static void red_tick(int i, float d, int want, int off, int df) {
    static const float TURN[4] = { .5f, .7f, 1, 1.5f }, WALK[4] = { .5f, .6f, .8f, 1 }; static const s16 SEE[4] = { 200, 300, 400, 500 }, METER[4] = { 21, 42, 84, 168 };
    static const float PATH[6][2] = { { 98850, -99400 }, { 98800, -99000 }, { 101136, -98992 }, { 101136, -99820 }, { 98800, -99800 }, { 98800, -98620 } };
    Enemy *e = &s_e[i]; int L = lvl(), turn = (int)(DEG(3) * TURN[L] * VBL_PER_FRAME); float a, b, v = 62 * WALK[L] * tired(e);
    if ((e->noise += VBL_PER_FRAME) >= 300 && rnd01() < .01f) e->noise = 0, se_at(e, 16118 + (int)(rnd01() * 1.99f), 1);
    if (e->end < e->endMax && (e->end += 200 * VBL_PER_FRAME / 60) > e->endMax) e->end = e->endMax;
    if (e->type == 15) {                                                        // the roof: to the fence, there the story goes on
        badv(e, WALK[L], 30, &a, &b); if (walk_path(e, 17800, -23200, 62 * WALK[L], turn) || e->life > 60 * 25) script_end(e), e->used = false;
        return;
    }
    if (e->type == 6 && e->phase != B_LEAVE && e->phase != B_HOLD && e->phase != B_BLOW) { e->clock -= VBL_PER_FRAME; if (e->clock <= 0 || e->hp <= 0) { bclip(e, "idle", B_LEAVE); e->cnt = 0; e->wait = 300; ev_flag_set(144, true); } }
    switch (e->phase) {
    case B_LEAVE:
        if (e->wait > 0) { badv(e, 1, 18, &a, &b); turn_to(e, want, turn); if ((e->wait -= VBL_PER_FRAME) <= 0) { float z0 = 0, x0; place_cm(99400, -99400, &x0, &z0); bclip(e, "walk", B_LEAVE); e->cnt = e->z > z0 ? 0 : 1; e->life = 0; } return; }
        badv(e, 1, 30, &a, &b); if (stepped(a, b, 30, 2) || stepped(a, b, 30, 17)) se_at(e, 16113, 1);
        if (walk_path(e, PATH[e->cnt][0], PATH[e->cnt][1], 75, turn * 2) || e->life > 480) { e->life = 0; if (++e->cnt > 5) { script_end(e); e->used = false; } }
        return;
    case B_BLOW: {
        int k = !strcmp(e->clip, "long") ? 1 : !strcmp(e->clip, "side") ? 2 : !strcmp(e->clip, "shove") ? 3 : 0;
        static const s16 N[4] = { 67, 120, 28, 11 }, F0[4] = { 21, 67, 7, 8 }, F1[4] = { 28, 72, 11, 11 }, R[4] = { 226, 226, 156, 156 }, AP[4] = { 40, 1000, 25, 10 };
        bool end = badv(e, 1, N[k], &a, &b); if (blow(e, d, off, a, b, F0[k], F1[k], R[k], 69, AP[k])) se_at(e, 16107, 1);
        turn_to(e, want, k == 3 ? DEG(10) * VBL_PER_FRAME : k == 1 && L > 2 ? DEG(1) * VBL_PER_FRAME : turn); if (!end) return;
        if (k == 3 && e->hit) { james_grab(METER); bclip(e, "hold", B_HOLD); return; }
        bclip(e, "walk", B_WALK); return; }
    case B_HOLD: badv(e, 1, 24, &a, &b); if (!s_hold) bclip(e, "letgo", B_BACK); return;
    case B_BACK: if (badv(e, 1, 11, &a, &b)) bclip(e, "walk", B_WALK); return;
    }
    if (e->type == 6 && red_stairs(e, d, off, v, turn, &a, &b)) return;
    badv(e, .625f * WALK[L] * tired(e), 30, &a, &b); if (stepped(a, b, 30, 2) || stepped(a, b, 30, 17)) se_at(e, 16113, 1), se_at(e, 16100 + (int)(rnd01() * 5.99f), .8f);
    turn_to(e, want, turn); if (d > 60) step_on(i, v * (1 - off / 32768.0f));
    if (e->ft < 40 || d > (g_e.light ? SEE[L] : SEE[L] * 3 / 4) || g_jamesHp <= 0 || !clear_line(e)) return;
    const char *c = e->type == 6 && d < 100 && off < DEG(30) ? "shove" : e->cnt > 2 && d < 300 && off < DEG(7) ? "long" : d < 180 && off < DEG(10) ? "attack" : d < 100 && df > -DEG(40) && df < DEG(30) ? "side" : NULL;
    if (c) { bclip(e, c, B_BLOW); e->cnt = !strcmp(c, "long") ? 0 : e->cnt + 1; }
}

// ---- 0x209: the hotel pair take turns; beaten (or out of time) both go to their places and the story ends it. In the hospital he only hunts.
static Enemy *brother(const Enemy *e) { for (int k = 0; k < MAXE; k++) if (&s_e[k] != e && s_e[k].used && s_e[k].kind == 0x209 && s_e[k].st < S_DOWN) return &s_e[k]; return NULL; }
static void oni_tick(int i, float d, int want, int off) {
    static const float TURN[4] = { .5f, .7f, 1, 1.2f }, RATE[4] = { .6f, .8f, 1, 1 }, HIT[4] = { .75f, .8f, 1, 1 }; static const s16 FEEL[4] = { 200, 300, 400, 500 }, COOL[4] = { 1800, 960, 540, 120 };
    static const float SPOT[2][3] = { { -19344.45f, 21723.15f, -.5236f }, { -19622.80f, 22746.35f, .7854f } };
    Enemy *e = &s_e[i], *o = brother(e); int L = lvl(), turn = (int)(DEG(3) * TURN[L] * VBL_PER_FRAME); float a, b, r = RATE[L] * tired(e) * (e->type == 15 ? 1.5f : 1), hr = HIT[L] * tired(e);
    if (e->lost > 0) e->lost -= VBL_PER_FRAME; else if (e->end < e->endMax && (e->end += (L < 2 ? 4 : 7)) > e->endMax) e->end = e->endMax;
    if (e->type == 6 && e->phase != B_LEAVE && e->phase != B_FLINCH) {
        if (L < 3 && (e->clock -= VBL_PER_FRAME) <= 0) e->hp = 0;
        if (e->hp <= 0 && (!o || o->hp <= 0)) { bclip(e, "walk", B_LEAVE); e->cnt = 0; e->life = 0; return; }
    }
    switch (e->phase) {
    case B_LEAVE: {
        const float *s = SPOT[e->id & 1];
        if (!e->cnt) { badv(e, 1, 46, &a, &b); if (walk_path(e, s[0], s[1], 58, turn) || e->life > 60 * 20) { bclip(e, "idle", B_LEAVE); e->cnt = 1; } return; }
        badv(e, 1, 18, &a, &b); if (e->cnt == 1 && turn_to(e, (int)(s[2] * 32768 / 6.2831853f) & 32767, turn)) e->cnt = 2;
        if (e->cnt == 2 && (!o || (o->phase == B_LEAVE && o->cnt == 2))) { if (o) o->used = false; script_end(e); e->used = false; }
        return; }
    case B_BLOW: {
        bool end = badv(e, hr, 39, &a, &b); if (blow(e, d, off, a, b, 17, 24, 256, 46, 30)) se_at(e, 16108, 1);
        if (L > 2 || d < 100) turn_to(e, want, turn);
        if (end) { if (e->type == 15 && e->hit) e->wait = COOL[L]; bclip(e, o && e->type == 6 && d < 250 ? "idle" : "walk", o && e->type == 6 && d < 250 ? B_WAIT : B_WALK); }
        return; }
    case B_WAIT:                                                                // he lets his brother have a go
        badv(e, 1, 18, &a, &b); turn_to(e, want, turn); if (e->ft > 90 && (!o || o->phase != B_BLOW)) bclip(e, "walk", B_WALK); return;
    case B_SWINGS:
        if (!strcmp(e->clip, "swing0")) { if (badv(e, 1, 13, &a, &b)) bclip(e, "swings", B_SWINGS), e->cnt = 2 + (int)(rnd01() * 3.99f); return; }
        if (!strcmp(e->clip, "swing1")) { if (badv(e, 1, 13, &a, &b)) bclip(e, "walk", B_WALK); return; }
        turn_to(e, want, turn); { bool end = badv(e, 1, 29, &a, &b); blow(e, d, off, a, b, 0, 29, 256, 57, 50); if (stepped(a, b, 29, 5) || stepped(a, b, 29, 20)) se_at(e, 16109, 1); if (end) { if (--e->cnt <= 0 || d > 500) bclip(e, "swing1", B_SWINGS); else bclip(e, "swings", B_SWINGS); } }
        return;
    case B_FLINCH: if (badv(e, 1, 22, &a, &b)) { e->end = e->endMax; bclip(e, "walk", B_WALK); } return;
    }
    if (e->wait > 0) e->wait -= VBL_PER_FRAME;
    badv(e, r, 46, &a, &b); if (stepped(a, b, 46, 4) || stepped(a, b, 46, 26)) se_at(e, 16113, 1);
    bool see = d < (e->type ? 3000 : g_e.light ? FEEL[L] : FEEL[L] * 3 / 4) && (e->type || clear_line(e)); float v = 58 * r;
    if (!see) { if (rnd01() < .01f) e->homeA = (e->angle + (int)((rnd01() - .5f) * 16384)) & 32767; turn_to(e, e->homeA, turn); if (!step_on(i, v)) e->homeA = (e->angle + DEG(75) + (int)(rnd01() * DEG(90))) & 32767; return; }
    int way = want, wo = off; float tx, tz;                                    // the hunter keeps to James's way (e->clock: marks passed)
    if (e->type == 15 && trail_next(e->x, e->z, &e->clock, &tx, &tz)) { way = (int)(atan2f(tx - e->x, -(tz - e->z)) * (32768 / 6.2831853f)) & 32767; wo = abs(((way - e->angle) << 17) >> 17); }
    turn_to(e, way, e->type == 15 ? turn * 2 : turn); if (e->type == 6 && L > 1 && off < DEG(5)) v *= 1.5f;
    { float fa = g_e.pl.angle * 6.2831853f / 32768, dx, dz; dist_to(e, &dx, &dz); if (e->type == 15 && d > 500 && -dx * sinf(fa) + dz * cosf(fa) < 0) v = 300; }      // behind his back he catches up
    if (e->type == 15 && wo > DEG(40)) v = v * .3f;
    if (d > 110) step_on(i, v * (1 - wo / 32768.0f));
    if (e->ft < 20 || e->wait > 0 || g_jamesHp <= 0 || d > (e->type == 15 ? 150 : 250) || off > DEG(10) || !clear_line(e) || (o && (o->phase == B_BLOW || o->phase == B_SWINGS))) return;
    if (e->type == 6 && d < 220 && rnd01() < .3f) bclip(e, "swing0", B_SWINGS); else bclip(e, "attack", B_BLOW);
}

// ---- 0x204: walks at James, lunges and holds him; knocked down when the endurance is gone, the first one gets straight up again
static void pap_tick(int i, float d, int want, int off) {
    static const float TURN[4] = { .5f, .8f, 1, 2 }, RATE[4] = { .7f, .8f, 1, 1.2f }; static const s16 METER[4] = { 30, 60, 120, 240 }, LIE[4] = { 900, 480, 360, 300 }; static const u8 REC[4] = { 0, 10, 30, 60 };
    Enemy *e = &s_e[i]; bool boss = e->type == 6; int L = lvl(), turn = (int)(DEG(1.5) * TURN[L] * (g_e.light ? 1 : .5f) * VBL_PER_FRAME); if (turn < DEG(.7)) turn = DEG(.7); float a, b, r = RATE[L] * (.5f + .5f * e->hp / e->hpMax) * (boss ? .5f : 1);
    if (e->phase <= B_BLOW && (e->noise += VBL_PER_FRAME) >= 120) e->noise = 0, se_at(e, 18305 + (int)(rnd01() * 7.99f), .5f);
    if (e->phase == B_WALK && (g_vbl & 63) < VBL_PER_FRAME && (e->end += REC[L]) > e->endMax) e->end = e->endMax;
    switch (e->phase) {
    case B_BLOW: { bool end = badv(e, 1, 20, &a, &b); turn_to(e, want, turn);
        if (blow(e, d, off, a, b, 0, 19, 106, 34, 10)) james_grab(METER);
        if (d > 60) step_on(i, 110); if (end) bclip(e, e->hit && s_hold ? "attack" : "back", e->hit && s_hold ? B_HOLD : B_BACK); return; }
    case B_HOLD: badv(e, 1, 24, &a, &b); if (!s_hold) { bclip(e, "back", B_BACK); e->lost = 1; } return;
    case B_BACK: { bool end = badv(e, 1, 20, &a, &b); if (e->lost == 1) { int k = e->angle; e->angle = (e->angle + 16384) & 32767; step_on(i, 100); e->angle = k; } if (end) e->lost = 0, bclip(e, "walk", B_WALK); return; }
    case B_FLINCH: if (badv(e, 1, 13, &a, &b)) { bool gun = e->cnt == 1; e->cnt = 0; bclip(e, "walk", gun && (boss || L >= 2) ? B_RUSH : B_WALK); e->wait = 300; e->lost = 0; } return;
    case B_FLOOR:
        if (!strcmp(e->clip, "down")) { if (!badv(e, 1, 32, &a, &b)) return; if (e->hp <= 0) { ai_die(e, true); return; } bclip(e, "writhe", B_FLOOR); e->wait = boss ? 0 : LIE[L]; }
        badv(e, 1, 18, &a, &b); if (e->hp <= 0) { ai_die(e, true); return; }
        if ((e->wait -= VBL_PER_FRAME) > 0 || s_stomp) return;
        e->st = S_WALK; bclip(e, "rise", B_RISE); if ((e->hp += 100) > e->hpMax) e->hp = e->hpMax; e->end = e->endMax; return;
    case B_RISE: if (badv(e, 1, 33, &a, &b)) bclip(e, "walk", B_WALK); return;
    }
    if (e->phase == B_RUSH) { r *= 1.25f; if ((e->wait -= VBL_PER_FRAME) <= 0) e->phase = B_WALK; }
    badv(e, r, 28, &a, &b); if (stepped(a, b, 28, 2) || stepped(a, b, 28, 16)) se_at(e, 18300, .9f);
    bool see = boss || (d < 500 && clear_line(e) && (off <= DEG(10) || d < 200 || e->mood == M_CHASE)); e->mood = see ? M_CHASE : M_WANDER;
    if (see) turn_to(e, want, turn); else { if (rnd01() < .01f) e->homeA = (e->angle + (int)((rnd01() - .5f) * 8192)) & 32767; turn_to(e, e->homeA, turn); }
    if (d > 70 && !step_on(i, 125 * r * (see ? 1 - off / 32768.0f : 1)) && !see) e->homeA = (e->angle + DEG(75) + (int)(rnd01() * DEG(90))) & 32767;
    if (see && d < 104 && off < DEG(10) && g_jamesHp > 0 && s_safe <= 0 && clear_line(e)) bclip(e, "lunge", B_BLOW);
}
// a blow of James; true: he is still there. Changes hp himself.
static bool boss_hurt(Enemy *e, int dmg) {
    int w = s_weaponId; bool gun = w == 4 || w == 10;
    if (e->type == 12) return true;
    if (e->fam >= F_IKE) return boss2_hurt(e, dmg, gun);
    if (e->phase == B_LEAVE) return true;
    if (e->fam == F_RED) { if ((e->end -= dmg) < 0) e->end = 0; if (e->type == 6 && (e->hp -= dmg) < 0) e->hp = 0; return true; }
    if (e->fam == F_ONI) {
        static const u8 STUN[4] = { 180, 90, 60, 40 }; if (!gun || e->type != 6) e->lost = STUN[lvl()];
        if (e->type != 6) { if ((e->end -= dmg) < 0) e->end = 0; if (e->type == 15) { e->wait += 90; if (e->wait < 180) e->wait = 180; if (e->wait > 600) e->wait = 600; } return true; }
        float f = dmg * (e->phase == B_BLOW || e->phase == B_SWINGS ? 1.5f : 1) * (w == 8 ? 1.5f : w == 15 ? 5 : 1); e->hp -= (int)f; if (w == 14) e->end = 0;
        if (e->hp < 0) { Enemy *o = brother(e); if (o && o->type == 6) { o->hp += e->hp * 3 / 4; if (o->hp < 0) o->hp = 0; } e->hp = 0; }
        if ((e->end -= (int)f) <= 0) { e->end = 0; if (!gun && w != 13 && w != 12 && e->phase != B_FLINCH) bclip(e, "hurt", B_FLINCH); }
        return true;
    }
    if (e->phase == B_HOLD || e->phase == B_RISE) return true;
    if (e->phase == B_RUSH && gun && e->lost < 8 && e->hp > dmg) { e->lost++; e->hp -= dmg * 2 / 5; return true; }
    if (e->phase == B_FLOOR) { if (!w && e->type != 6) e->hp = 0; else if (w) { e->hp -= dmg; if (e->wait < 60) e->wait = 60; } return true; }
    bool fresh = e->end >= e->endMax && e->phase != B_BLOW; e->hp -= dmg; if ((e->end -= dmg) < 0) e->end = 0;
    if (e->hp > 0 && fresh && e->end > 0) return true;                          // rested: he does not even flinch
    if (e->hp <= 0 || e->end <= 0 || (e->end < 100 && rnd01() > .8f + .002f * e->end)) { e->st = S_FLOOR; bclip(e, "down", B_FLOOR); return true; }
    e->cnt = gun; bclip(e, "hurt", B_FLINCH); return true;
}
