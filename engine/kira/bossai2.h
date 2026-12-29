// Flesh Lip (0x203), Eddie (0x205) and the last boss (0x206). Rules and numbers: the open 3DS port (sh23ds enemy.c ike_*, edi_*, bos_*), written anew for
// the DS engine (centimetres, 1/60 s). Included by engine/kira/bossai.h. GPL-3.0-or-later.
enum { I_WAIT = 20, I_DROP, I_CHASE, I_GRAB, I_HOLD, I_BACK, I_KICK, I_HURT, I_LIFT, E_CHASE, E_AIM, E_SHOT, E_PUNCH, E_SIDE, E_HURT, E_FLEE, E_RUN, E_COVER, Q_NEAR, Q_FAR, Q_MOTHS, Q_LUNGE, Q_CATCH, Q_HOLD, Q_BACK, Q_SWIPE, Q_HURT };
int game_clip_left(void); void fx_moths(float x, float y, float z, float spread);
static float stage_x(void) { const Tile *t = tile_of(g_room.name); return (g_e.pl.x / 4096.0f + (t ? t->ox : 0)) * 500; }
static float stage_z(void) { const Tile *t = tile_of(g_room.name); return -(g_e.pl.z / 4096.0f + (t ? t->oz : 0)) * 500; }
static float height_cm(float Y) { const Tile *t = tile_of(g_room.name); return (-Y / 500 - (t ? t->oy : 0)) * 100; }
static int dir_of(float dx, float dz) { return (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)) & 32767; }
static int away(int a, int b) { return abs(((a - b) << 17) >> 17); }
static bool james_free(void) { return !s_hold && !s_dieT && g_jamesHp > 0; }
// those that hang or fly: the body is up in the air, sight and walls are asked at the height of James' floor
static float jy(void) { return g_e.pl.y * 100.0f / 4096; }
static bool clear_low(Enemy *e) { float y = e->y; e->y = jy(); bool r = clear_line(e); e->y = y; return r; }
static bool fly_on(Enemy *e, float vx, float vz, float near_) {
    float k = VBL_PER_FRAME / 60.0f, nx = e->x + vx * k, nz = e->z + vz * k, ax = nx - g_e.pl.x * 100.0f / 4096, az = nz - g_e.pl.z * 100.0f / 4096, bx = e->x - g_e.pl.x * 100.0f / 4096, bz = e->z - g_e.pl.z * 100.0f / 4096;
    if (ax * ax + az * az < near_ * near_ && ax * ax + az * az < bx * bx + bz * bz) return false;
    for (int j = 0; j < MAXE; j++) if (&s_e[j] != e && s_e[j].used && s_e[j].st < S_DOWN) { float qx = nx - s_e[j].x, qz = nz - s_e[j].z, o = qx * qx + qz * qz; if (o < 3600 && o > .01f) { o = sqrtf(o); nx += qx / o * 3; nz += qz / o * 3; } }
    if (!col_on()) { e->x = nx; e->z = nz; return true; }
    fx X = (fx)(e->x * 40.96f), Y = g_e.pl.y, Z = (fx)(e->z * 40.96f); if (!col_move_fx(&X, &Y, &Z, (fx)(nx * 40.96f) - X, (fx)(nz * 40.96f) - Z, 600, 125)) return false;
    e->x = X / 40.96f; e->z = Z / 40.96f; return true;
}
static void hold_james(const s16 *m, float a_tick) { james_grab(m); s_holdRate = a_tick; }

// ---- 0x203: three of them on the rails of the ceiling; the third comes down when the others are gone
static const float LIP_AT[7][3] = { { -141100, -20400, 1.571f }, { -141100, -19800, 1.571f }, { -140200, -18500, 3.142f }, { -139600, -18500, 3.142f }, { -138900, -19600, -1.571f }, { -138900, -20400, -1.571f }, { -140000, -21500, 0 } };
static void lip_init(Enemy *e) {
    static const s16 HP[4] = { 500, 2000, 3000, 5000 }; e->hp = e->hpMax = (int)(HP[lvl()] * (.75f + rnd01() * .5f));
    bool up = e->id >= 1000 && e->y > height_cm(-2140); bclip(e, "idle", e->id < 1000 ? I_CHASE : up ? I_WAIT : I_DROP); e->wait = up ? 10800 : 60; e->lost = 0;
}
// The hold has killed him: it turns square to the room, slides along the rail to its end, through the wall, and rises with him; only then is the game over.
static struct { int on; float x, y, z; } s_lift;
bool enemy_james_rises(void) { return s_dieT && s_lift.on > 1; }
static bool lip_lifts(void) {
    if (s_lift.on > 3) return false;
    Enemy *e = NULL; for (int k = 0; k < MAXE && !e; k++) if (s_e[k].used && s_e[k].fam == F_IKE && s_e[k].st < S_DOWN && (s_e[k].phase == I_HOLD || s_e[k].phase == I_LIFT)) e = &s_e[k];
    if (!e) return false;
    float jx = g_e.pl.x * 100.0f / 4096, jz = g_e.pl.z * 100.0f / 4096, dt = VBL_PER_FRAME / 60.0f, a, b, ex = e->x, ez = e->z;
    if (e->phase == I_HOLD) { e->phase = I_LIFT; s_lift.on = 1; s_lift.x = jx - e->x; s_lift.y = jy() - e->y; s_lift.z = jz - e->z; }
    place_cm(-140000, -21450, &ex, &ez); badv(e, 1, 24, &a, &b); turn_to(e, e->angle > 8192 && e->angle < 24576 ? 16384 : 0, DEG(.5) * VBL_PER_FRAME);
    if (s_lift.on == 1) { float s = ez > e->z ? 1 : -1; e->z += s * 100 * dt; if ((ez - e->z) * s <= 0) s_lift.on = 2; }
    else if ((e->y += 100 * dt) > height_cm(-4000)) s_lift.on = 4;
    g_e.pl.x = (fx)((e->x + s_lift.x) * 40.96f); g_e.pl.y = (fx)((e->y + s_lift.y) * 40.96f); g_e.pl.z = (fx)((e->z + s_lift.z) * 40.96f);
    if (s_lift.on > 3) s_dieT = 130;
    return true;
}
static void lip_tick(int i, float d, int want, int off) {
    static const float SP[4] = { .5f, .8f, 1, 1.2f }; static const s16 METER[4] = { 30, 30, 60, 120 };
    Enemy *e = &s_e[i]; int L = lvl(), others = 0; bool holds = false; float a, b, low = e->id < 1000 ? e->y : height_cm(-1640);
    for (int k = 0; k < MAXE; k++) if (k != i && s_e[k].used && s_e[k].fam == F_IKE && s_e[k].st < S_DOWN) { others += s_e[k].phase != I_WAIT; holds |= s_e[k].phase == I_GRAB || s_e[k].phase == I_HOLD; }
    if (e->phase == I_WAIT) {
        if ((e->wait -= VBL_PER_FRAME) > 0 && others) return;
        int best = 0; float bd = -1, x = stage_x(), z = stage_z(); for (int k = 0; k < 7; k++) { float q = hypotf(LIP_AT[k][0] - x, LIP_AT[k][1] - z); if (q > bd) bd = q, best = k; }
        place_cm(LIP_AT[best][0], LIP_AT[best][1], &e->x, &e->z); e->angle = (int)(LIP_AT[best][2] * 32768 / 6.2831853f) & 32767; bclip(e, "idle", I_DROP); e->wait = 60; return;
    }
    if ((e->noise += VBL_PER_FRAME) >= 60) { e->noise = -(int)(rnd01() * 60); se_at(e, 18512 + (int)(rnd01() * 5.99f), .8f); }
    if (e->lost > 0) e->lost -= VBL_PER_FRAME;
    switch (e->phase) {
    case I_DROP: badv(e, 1, 23, &a, &b); if (e->y > low + 1) { e->y -= 50 * VBL_PER_FRAME / 60.0f; if (e->y < low) e->y = low; } else if ((e->wait -= VBL_PER_FRAME) <= 0) bclip(e, "idle", I_CHASE); return;
    case I_GRAB: { bool end = badv(e, 1, 32, &a, &b); if (!holds && james_free() && blow(e, d, off, a, b, 28, 31, 90, 69, 7)) hold_james(METER, .2f); if (end) bclip(e, e->hit && s_hold ? "hold" : "letgo", e->hit && s_hold ? I_HOLD : I_BACK); return; }
    case I_HOLD: badv(e, 1, 24, &a, &b); if ((e->wait -= VBL_PER_FRAME) <= 0) e->wait = 120, se_at(e, 18504 + (int)(rnd01() * 1.99f), 1); if (!s_hold && !s_dieT) bclip(e, "letgo", I_BACK); return;
    case I_BACK: if (badv(e, 1, 15, &a, &b)) bclip(e, "idle", I_CHASE), e->lost = 60; return;
    case I_KICK: { bool end = badv(e, 1, 28, &a, &b); blow(e, d, off, a, b, 11, 14, 110, 52, 17); if (end) bclip(e, "idle", I_CHASE), e->lost = 90; return; }
    case I_HURT: if (badv(e, 1, strcmp(e->clip, "hurt2") ? 19 : 33, &a, &b)) bclip(e, "idle", I_CHASE); return;
    }
    badv(e, 1, 23, &a, &b); bool sees = d < 500; if (sees) turn_to(e, want, DEG(1) * VBL_PER_FRAME); else if (rnd01() < .02f) e->homeA = (e->angle + (int)((rnd01() - .5f) * 16384)) & 32767;
    if (!sees) turn_to(e, e->homeA, DEG(.5) * VBL_PER_FRAME);
    float v = (.8f + .2f * e->hp / e->hpMax) * SP[L] * 100, fa = e->angle * 6.2831853f / 32768; if (!fly_on(e, sinf(fa) * v, -cosf(fa) * v, 45) && !sees) e->homeA = (e->angle + 12000) & 32767;
    if (!james_free() || holds || s_safe > 0) return;
    if (d < 60 && e->lost <= 0) { bclip(e, "grab", I_GRAB); return; }
    if (e->lost <= 0 && L > 1 && d < 200 && off < DEG(10) && clear_low(e)) bclip(e, "attack", I_KICK);
}

// ---- 0x205: Eddie. First round: he comes on and shoots, and runs for the door when he has had enough; second round: he keeps away, and goes for cover when he is weak
static const float COVER[11][2] = { { 138900, -97760 }, { 140200, -97561 }, { 141500, -96916 }, { 138900, -98986 }, { 141500, -98202 }, { 138900, -100236 }, { 140200, -99800 }, { 141500, -101270 }, { 138900, -102965 }, { 140200, -102423 }, { 141500, -102587 } };
static const float PILLAR[6][2] = { { 142500, -103750 }, { 142500, -96250 }, { 138250, -103750 }, { 138250, -97500 }, { 139500, -96250 }, { 142500, -97000 } };
static void eddie_init(Enemy *e, int status) {
    static const s16 H0[4] = { 100, 1800, 2500, 4000 }, H6[4] = { 1000, 4000, 5000, 10000 }, EN[4] = { 200, 300, 350, 500 }; int L = lvl();
    e->type = status == 6; e->hp = e->hpMax = (e->type ? H6 : H0)[L]; e->end = e->endMax = EN[L]; e->cnt = 6; e->wait = 60; e->clock = e->homeA = 0; bclip(e, "walk", E_CHASE);
}
static bool eddie_place(Enemy *e, float d) {                                    // the nearest spot behind something, out of James' sight; else a pillar. Not one of the last three
    float jx = stage_x(), jz = stage_z(), bd = 1e30f, bx = 0, bz = 0; int best = -1;
    for (int k = 0; k < 17; k++) {
        if ((e->homeA & 31) == k + 1 || (e->homeA >> 5 & 31) == k + 1 || (e->homeA >> 10 & 31) == k + 1 || (k > 10 && best >= 0)) continue;
        float X = k < 11 ? COVER[k][0] : PILLAR[k - 11][0], Z = k < 11 ? COVER[k][1] : PILLAR[k - 11][1], x, z;
        if (k < 11) { float ux = X - jx, uz = Z - jz, l = hypotf(ux, uz); if (l < 1) continue; X += ux / l * 500; Z += uz / l * 500; if (l + 500 < 2000) continue; }
        x = e->x; z = e->z; place_cm(X, Z, &x, &z);
        if (k < 11 && (!col_on() || col_ray_fx(g_e.pl.x, g_e.pl.y, g_e.pl.z, CM2FX((int)x), CM2FX((int)z), 400, 600) >= 1)) continue;
        float q = hypotf(x - e->x, z - e->z); if (q < bd) bd = q, best = k, bx = x, bz = z;
    }
    (void)d; if (best < 0) return false;
    e->homeA = (e->homeA << 5 | (best + 1)) & 32767; e->homeX = bx; e->homeZ = bz; bclip(e, "run", E_RUN); e->clock = 0; return true;
}
static void eddie_tick(int i, float d, int want, int off) {
    static const float WALK[4] = { .7f, .8f, 1, 1.2f }, RUN[4] = { .7f, .8f, 1, 1.4f }, TURN[4] = { .5f, .6f, .85f, 1.2f }; static const u8 REST[4] = { 7, 15, 30, 30 };
    Enemy *e = &s_e[i]; int L = lvl(), turn = (int)(DEG(3) * TURN[L] * VBL_PER_FRAME); float a, b, walk = 200 * WALK[L], run = 280 * RUN[L];
    if (e->wait > 0) e->wait -= VBL_PER_FRAME;
    if (((g_vbl / VBL_PER_FRAME + i) & 3) == 0) e->see = d < 1000 && clear_line(e);
    int s = !e->see || g_jamesHp <= 0 ? 0 : off < DEG(30) ? d < 110 ? 3 : d < 800 ? 2 : 1 : off <= DEG(80);
    bool stepping = !strcmp(e->clip, "walk") || !strcmp(e->clip, "run");
    switch (e->phase) {
    case E_AIM: turn_to(e, want, turn); if (badv(e, 1, 24, &a, &b)) { bclip(e, "attack", E_SHOT); se_at(e, 11048, 1); if (e->see && d < 1000 && off < DEG(7)) james_hit(24, false); e->cnt--; } return;
    case E_SHOT:
        turn_to(e, want, turn); if (!badv(e, 1, 42, &a, &b)) return;
        e->wait = 30; if (e->cnt <= 0) e->cnt = 6, e->wait = REST[L] * 20;
        if (e->type && e->hp * 10 < e->hpMax * 3 && d > 150 && eddie_place(e, d)) return;
        bclip(e, "walk", E_CHASE); return;
    case E_PUNCH: {
        turn_to(e, want, turn); bool end = badv(e, 1, 33, &a, &b); blow(e, d, off, a, b, 9, 11, 110, 46, 15); if (!end) return;
        if (++e->lost >= (L < 2 ? 2 : 3)) { e->lost = 0; bclip(e, rnd01() < .5f ? "left" : "right", E_SIDE); } else bclip(e, "walk", E_CHASE);
        return; }
    case E_SIDE: { bool end = badv(e, 1, 20, &a, &b); int k = e->angle; e->angle = (e->angle + 16384) & 32767; step_on(i, walk); e->angle = k; if (end) e->wait = 120, bclip(e, "walk", E_CHASE); return; }
    case E_HURT: if (!badv(e, 1, 15, &a, &b)) return; if (e->hp > 0) { bclip(e, "walk", E_CHASE); return; } e->clock = 0; bclip(e, "run", E_FLEE); return;
    case E_FLEE: badv(e, 1, 24, &a, &b); if (stepped(a, b, 24, 3) || stepped(a, b, 24, 15)) se_at(e, 18200, 1);
        if (walk_path(e, 100000, -99100, 280, turn) || (e->clock += VBL_PER_FRAME) > 60 * 12) { script_end(e); e->used = false; }
        return;
    case E_RUN: {
        badv(e, 1, 24, &a, &b); if (stepped(a, b, 24, 3) || stepped(a, b, 24, 15)) se_at(e, 18200, 1);
        float dx = e->homeX - e->x, dz = e->homeZ - e->z; turn_to(e, dir_of(dx, dz), turn * 2); bool ok = step_on(i, run); e->clock += ok ? VBL_PER_FRAME : 4 * VBL_PER_FRAME;
        if (d < 150) { bclip(e, "walk", E_CHASE); return; }
        if (dx * dx + dz * dz < 30 * 30 || e->clock > 480) { bclip(e, "idle", E_COVER); e->clock = L < 2 ? 180 : 180 + L * 60; }
        return; }
    case E_COVER:
        badv(e, 1, 10, &a, &b); turn_to(e, want, turn); if (d < 200) { bclip(e, "walk", E_CHASE); return; }
        if (s == 2 && e->wait <= 0) { bclip(e, "aim", E_AIM); return; }
        if ((e->clock -= VBL_PER_FRAME) <= 0 || d < 300) { if (!eddie_place(e, d)) bclip(e, "walk", E_CHASE); }
        return;
    }
    bool far_ = d > 500; if (far_ != !strcmp(e->clip, "run")) bclip(e, far_ ? "run" : "walk", E_CHASE);
    badv(e, 1, 24, &a, &b); int s1 = far_ ? 3 : 7; if (stepping && (stepped(a, b, 24, s1) || stepped(a, b, 24, s1 + 12))) se_at(e, 18200, 1);
    turn_to(e, want, turn);
    if (e->type && d < 200 && s != 3) { int k = e->angle; e->angle = (e->angle + 16384) & 32767; step_on(i, walk * .6f); e->angle = k; }
    else if (d > 70) step_on(i, far_ ? run : walk);
    if (e->wait > 0 || !james_free()) return;
    if (s == 3) bclip(e, "punch", E_PUNCH); else if (s == 2 && (d > 200 || !e->type)) bclip(e, "aim", E_AIM);
}

// ---- 0x206: she hovers three metres over the floor, dips when James strikes at her; grabs, swipes, or sends the moths
static float s_mothX, s_mothZ, s_mothY, s_mothV, s_mothR; static int s_mothT;       // the swarm; s_mothT: 0 none, > 0 on its way, -1 on James, < -1 it leaves
static void last_init(Enemy *e, int status) {
    static const s16 HP[4] = { 1200, 4000, 8000, 20000 }; e->hp = e->hpMax = status == 13 ? 1 : HP[lvl()]; e->clock = (lvl() < 3 ? 30 : 300) * 60; e->ft = 0; e->vel = e->rise = 0; e->homeA = e->angle; s_mothT = 0;
    bclip(e, "walk", Q_NEAR); if (status == 13) e->clip = NULL;
}
static void last_moths_leave(void) { if (s_mothT > 0 || s_mothT == -1) s_mothT = -2; }
static void last_tick(int i, float d, int want, int off) {
    static const float SP[4] = { .6f, .8f, 1, 3 }, MO[4] = { .4f, .6f, 1, 1 }; static const s16 METER[4] = { 30, 30, 60, 120 };
    Enemy *e = &s_e[i]; int L = lvl(); float a, b, dt = VBL_PER_FRAME / 60.0f, px = g_e.pl.x * 100.0f / 4096, pz = g_e.pl.z * 100.0f / 4096, fa = g_e.pl.angle * 6.2831853f / 32768, fx_ = px + sinf(fa) * 110, fz_ = pz - cosf(fa) * 110;
    int mark = e->homeA; bool moving = true; float top = SP[L] * 100;
    if ((e->noise += VBL_PER_FRAME) >= 60) e->noise = 0, se_at(e, 18862 + (int)(rnd01() * 3.99f), .4f);
    if (e->phase != Q_MOTHS) last_moths_leave();
    switch (e->phase) {
    case Q_NEAR: case Q_FAR: {
        badv(e, 1, 59, &a, &b); int c = 0;
        if (james_free() && s_safe <= 0) { if (d > 80 && d < 140 && off < DEG(5) && away(g_e.pl.angle, e->angle) > DEG(80)) c = 2; else if (d < 120 && off < DEG(5)) c = 1; }
        if (c == 2) { float X = stage_x(), Z = stage_z(); if (hypotf(X - 58800, Z - 58700) < 1000 || hypotf(X - 60900, Z - 55600) < 1000) c = 1; }      // no room there to lift him
        if (e->phase == Q_NEAR) mark = dir_of(fx_ - e->x, fz_ - e->z);
        else { float ux = (e->x - px) / d, uz = (e->z - pz) / d; mark = dir_of(px + ux * 300 - e->x, pz + uz * 300 - e->z); if ((e->wait -= VBL_PER_FRAME) <= 0 || c) e->phase = Q_NEAR; }
        if (e->phase == Q_NEAR) {
            if (c == 1) { bclip(e, "swipe", Q_SWIPE); se_at(e, 18850 + (int)(rnd01() * 1.99f), 1); }
            else if (c == 2) { bclip(e, "attack", Q_LUNGE); e->homeX = fx_; e->homeZ = fz_; se_at(e, 18852 + (int)(rnd01() * 3.99f), 1); }
            else if (d >= 300 && james_free() && rnd01() < .005f * VBL_PER_FRAME) { e->phase = Q_MOTHS; s_mothT = 1; s_mothX = e->x; s_mothZ = e->z; s_mothY = e->y; s_mothV = 100; s_mothR = 30; se_at(e, 18866, 1); }
        }
        if (!(ev_item_count(5) | ev_item_count(7) | ev_item_count(9) | ev_item_count(11) | game_clip_left()) && (e->clock -= VBL_PER_FRAME) <= 0) { e->hp = 0; ai_die(e, false); return; }      // nothing left to shoot with: it ends all the same
        break; }
    case Q_MOTHS: {
        badv(e, 1, 59, &a, &b); mark = want; float ux = px - s_mothX, uz = pz - s_mothZ, q = sqrtf(ux * ux + uz * uz) + .01f; top *= .5f;
        if (s_mothT == -1) { s_mothX += ux * 4 * dt; s_mothZ += uz * 4 * dt; s_mothY += (jy() + 110 - s_mothY) * 4 * dt; s_mothR += (24 - s_mothR) * 3 * dt; if (!s_hold) { s_mothT = -2; e->phase = Q_FAR; e->wait = 120; } break; }
        s_mothV += 50 * dt; float v = MO[L] * sqrtf(q * .01f) * s_mothV * dt; if (v > q) v = q; s_mothX += ux / q * v; s_mothZ += uz / q * v; s_mothY += (jy() + 130 - s_mothY) * 2 * dt; s_mothR += (60 - s_mothR) * dt;
        if (q < 50 && james_free() && s_safe <= 0) { james_hit(1, false); hold_james(METER, .05f); s_mothT = -1; }
        else if ((s_mothT += VBL_PER_FRAME) > (L > 2 ? 400 : 300)) { s_mothT = -2; e->phase = Q_FAR; e->wait = 120; }
        break; }
    case Q_LUNGE: {
        moving = false; bool end = badv(e, 1, 15, &a, &b); float k = 4 * dt; fly_on(e, (e->homeX - e->x) * k / dt, (e->homeZ - e->z) * k / dt, 40);
        if (james_free() && blow(e, d, off, a, b, 11, 14, 130, 46, 10)) hold_james(METER, .2f);
        if (end) { bool got = e->hit && s_hold; bclip(e, got ? "catch" : "miss", got ? Q_CATCH : Q_BACK); }
        break; }
    case Q_CATCH: moving = false; if (badv(e, 1, 15, &a, &b)) bclip(e, "hold", Q_HOLD); break;
    case Q_HOLD: moving = false; badv(e, 1, 24, &a, &b); if (!s_hold) bclip(e, "letgo", Q_BACK); break;
    case Q_BACK: moving = false; if (badv(e, 1, strcmp(e->clip, "miss") ? 24 : 9, &a, &b)) { e->vel = 0; bclip(e, "walk", Q_FAR); e->wait = 120; } break;
    case Q_SWIPE: { bool end = badv(e, 1, 24, &a, &b); blow(e, d, off, a, b, 7, 9, 110, 46, 20); if (end) bclip(e, "walk", Q_NEAR); break; }
    case Q_HURT: { bool end = badv(e, 1, 27, &a, &b); e->vel -= 100 * dt; if (e->vel < 0) e->vel = 0; if (end) { bclip(e, "walk", Q_FAR); e->wait = 120; } break; }
    }
    if (moving) {
        if ((e->vel += 50 * dt) > top) e->vel = top;
        int df = ((mark - e->homeA) << 17) >> 17, st = DEG(2) * VBL_PER_FRAME; e->homeA = (e->homeA + (df > st ? st : df < -st ? -st : df)) & 32767; float h = e->homeA * 6.2831853f / 32768;
        if (!fly_on(e, sinf(h) * e->vel, -cosf(h) * e->vel, 60)) e->vel *= .8f;
    }
    if (e->phase != Q_HOLD) turn_to(e, want, DEG(1) * VBL_PER_FRAME);
    float up = height_cm(-17500) + 8 * sinf(g_vbl * .035f); if (s_atk && d < 150 && e->phase != Q_HURT) up = height_cm(-16600);
    e->rise += ((up - e->y) * 3 - e->rise) * 4 * dt; e->y += e->rise * dt;
}
void enemy_moths(void) {                                                          // drawn with the other effects
    if (!s_mothT) return;
    if (s_mothT < -1) { s_mothT -= VBL_PER_FRAME; s_mothY += 140 * VBL_PER_FRAME / 60.0f; s_mothR += 80 * VBL_PER_FRAME / 60.0f; if (s_mothT < -150) { s_mothT = 0; return; } }
    fx_moths(s_mothX / 100, s_mothY / 100, s_mothZ / 100, s_mothR / 100);
}
// a blow of James; false: that was the end
static bool boss2_hurt(Enemy *e, int dmg, bool gun) {
    int w = s_weaponId;
    if (e->fam == F_IKE) {
        if (e->phase < I_CHASE || (e->phase == I_HOLD && s_hold)) return true;
        if (e->phase == I_GRAB || e->phase == I_HOLD) s_hold = 0;
        if ((e->hp -= dmg) <= 0) return false;
        if (e->phase != I_HURT) bclip(e, gun ? "hurt" : "hurt2", I_HURT);
        return true;
    }
    if (e->fam == F_EDI) {
        if (e->phase == E_FLEE) return true;
        e->hp -= dmg; e->end -= dmg; if (e->phase == E_HURT) return true;
        if (e->hp <= 0 && e->type) { se_at(e, 18207, 1); return false; }
        if (e->hp <= 0 || e->end <= 0) { e->end = e->endMax; e->lost = 0; bclip(e, gun ? "hurt" : "hurt2", E_HURT); }
        return true;
    }
    if (e->phase >= Q_CATCH && e->phase <= Q_HOLD && s_hold) return true;
    bool heavy = w == 14; e->hp -= heavy ? dmg * 5 : dmg; if (e->hp <= 0) { last_moths_leave(); return false; }
    if (heavy || (w != 4 && w != 10 && (e->phase == Q_NEAR || e->phase == Q_FAR || e->phase == Q_MOTHS))) { if (e->phase == Q_LUNGE) s_hold = 0; bclip(e, "hurt", Q_HURT); }
    return true;
}
