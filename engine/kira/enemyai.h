// The common monsters (Lying Figure, Mannequin, Nurse, Creeper) with the behaviour of the original game: they wander, notice James by light and
// noise, spit / strike / lunge, are knocked down when their endurance is gone, writhe, crawl off or stand up again, and die for good by a
// stomp or when their health is out. Numbers and rules: the open 3DS port (sh23ds enemy.c), written anew for the DS engine (centimetres, 1/60 s).
// Included by engine/source/enemy.c. GPL-3.0-or-later. Pyramid Head and the Abstract Daddy: bossai.h; Flesh Lip, Eddie, the last boss: bossai2.h.
extern volatile int g_vbl; int prog_action_level(void); void sfx_ds(int id, int vol); void sfx_radio(int vol);
static float rnd01(void) { static u32 s = 0x1234567; s = s * 1664525 + 1013904223 + g_vbl; return (s >> 8 & 0xffff) / 65536.0f; }
static int lvl(void) { int d = prog_action_level(); return d < 0 ? 0 : d > 3 ? 3 : d; }
static bool in_town(void) { int s = ev_stage(); return (s >= 1 && s <= 4) || s == 17; }
static void se_at(const Enemy *e, int id, float vol) {
    float dx, dz, d = dist_to(e, &dx, &dz); int v = (int)(127 * vol * (d < 300 ? 1 : 300 / d)); if (v > 6) sfx_ds(id, v);
}
enum { F_SCU, F_MKN, F_NSE, F_TYU, F_NONE, F_RED, F_ONI, F_PAP, F_IKE, F_EDI, F_BOS };       // from F_RED on: bossai.h
static int family(int kind) { switch (kind) { case 0x200: return F_SCU; case 0x201: return F_MKN; case 0x207: case 0x20b: return F_NSE; case 0x202: case 0x20c: case 0x20d: return F_TYU; case 0x208: return F_RED; case 0x209: return F_ONI; case 0x204: return F_PAP; case 0x203: return F_IKE; case 0x205: return F_EDI; case 0x206: return F_BOS; } return F_NONE; }

static void boss_init(Enemy *e, int status); static bool boss_hurt(Enemy *e, int dmg);
static void lip_tick(int i, float d, int want, int off), eddie_tick(int i, float d, int want, int off), last_tick(int i, float d, int want, int off);
static void red_tick(int i, float d, int want, int off, int df), oni_tick(int i, float d, int want, int off), pap_tick(int i, float d, int want, int off);
static void ai_init(Enemy *e, int status) {
    static const s16 VIT[3][4] = { { 400, 400, 700, 1500 }, { 400, 400, 700, 1500 }, { 400, 500, 800, 1500 } }, END[4] = { 10, 190, 285, 380 };
    e->fam = family(e->kind); if (e->fam == F_NONE || e->id == 999) { e->fam = F_NONE; return; }
    if (e->fam >= F_RED) { boss_init(e, status); return; }
    if (e->fam == F_TYU) { e->hp = e->hpMax = 60; e->end = 40; e->st = S_WALK; return; }
    float hp = VIT[e->fam][lvl()], en = END[lvl()], k = status == 1 ? 1.2f : status == 2 ? .5f : status == 3 || status == 4 ? .3f : status == 16 ? .8f : 1;
    int g = ev_glb_crd(); g = g >= 9 && g <= 13 ? g - 8 : 0;                    // the buildings past the apartments ask more
    if (g == 2 || g == 3) hp *= 1.5f; if (g == 3) en *= 1.2f; if (g >= 4) hp *= 2, en *= 1.5f;
    if (e->kind == 0x20b) k *= 1.2f;
    hp *= k * (.75f + rnd01() * .5f); en *= k * (.85f + rnd01() * .3f);
    e->hp = e->hpMax = (int)hp + 1; e->end = e->endMax = (int)en + 1; e->homeX = e->x; e->homeZ = e->z; e->noise = (int)(rnd01() * 300);
    e->st = e->fam == F_MKN ? S_STAY : S_WALK; e->mood = M_WANDER;
    if (e->fam == F_MKN) e->t = (int)(rnd01() * 34), e->alt = rnd01() < .5f;    // frozen in the middle of a blow
    if (status == 3 || status == 4) e->st = S_FLOOR, e->wait = 180 + (int)(rnd01() * 600);
    if (status == 7 || status == 8 || status == 18) e->st = S_CRAWL, e->wait = 120;
}
static void cry(const Enemy *e) {                                            // every blow that meets him: his voice (3DS port, enemy_damage)
    int f = e->fam, id = f == F_MKN ? 12503 + (int)(rnd01() * 1.99f) : f == F_NSE ? 12113 + (int)(rnd01() * 3.99f) : f == F_TYU ? 12208 + (int)(rnd01() * 5.99f) : f == F_RED || f == F_ONI ? 16110 : f == F_PAP ? 18301 : e->kind == 0x20a ? 12255 : f == F_BOS ? 18863 : f == F_SCU ? 12017 + (int)(rnd01() * 1.99f) : 0;
    if (id) se_at(e, id, 1);
}
static void go(Enemy *e, int st, int mood) { e->st = st; e->mood = mood; e->t = 0; e->struck = false; }
static bool turn_to(Enemy *e, int want, int step) { int df = ((want - e->angle) << 17) >> 17; e->angle = (e->angle + (df > step ? step : df < -step ? -step : df)) & 32767; return abs(df) < DEG(30); }
// one step ahead (cm/s), stops at James and at walls; false: the way was blocked
static bool step_on(int i, float v) {
    Enemy *e = &s_e[i]; float a = e->angle * 6.2831853f / 32768, l = v * VBL_PER_FRAME / 60, nx = e->x + sinf(a) * l, nz = e->z - cosf(a) * l, ox = e->x, oz = e->z;
    float jx = nx - g_e.pl.x * 100.0f / 4096, jz = nz - g_e.pl.z * 100.0f / 4096, near_ = e->fam == F_TYU ? 34 : 52, jd = jx * jx + jz * jz;
    if (jd < near_ * near_ && e->st != S_CRAWL) { float cx = e->x - g_e.pl.x * 100.0f / 4096, cz = e->z - g_e.pl.z * 100.0f / 4096; if (jd < cx * cx + cz * cz) return true; }
    for (int j = 0; j < MAXE; j++) if (j != i && s_e[j].used && s_e[j].st < S_DOWN) { float qx = nx - s_e[j].x, qz = nz - s_e[j].z, o = qx * qx + qz * qz; if (o < 3600 && o > .01f) { o = sqrtf(o); nx += qx / o * 3; nz += qz / o * 3; } }
    fx fy;
    if (col_on()) {
        fx X = (fx)(e->x * 40.96f), Y = (fx)(e->y * 40.96f), Z = (fx)(e->z * 40.96f);
        if (col_move_fx(&X, &Y, &Z, (fx)(nx * 40.96f) - X, (fx)(nz * 40.96f) - Z, e->fam == F_TYU || e->st == S_CRAWL ? 250 : 600, 125)) e->x = X / 40.96f, e->y = Y / 40.96f, e->z = Z / 40.96f;
    } else if (walk_floor(CM2FX((int)nx), CM2FX((int)nz), CM2FX((int)e->y) + FX(.4), &fy)) e->x = nx, e->z = nz, e->y = fy * 100.0f / 4096;
    float mx = e->x - ox, mz = e->z - oz; return mx * mx + mz * mz > l * l * .2f || l < .5f;
}
// 0 nothing, 1 sees James, 2 feels him near, 3 he stands right in reach
static int senses(Enemy *e, float d, int off) {
    static const s16 SEE[3][3] = { { 1000, 800, 150 }, { 1000, 600, 180 }, { 800, 700, 200 } }, HEAR[3][4] = { { 0, 150, 200, 300 }, { 0, 150, 200, 300 }, { 100, 150, 240, 300 } }, VIEW[3] = { 70, 60, 80 };
    static const s16 SPIT[4] = { 150, 180, 240, 300 };
    int li = in_town() ? 0 : g_e.light ? 1 : 2;
    if ((((int)g_vbl / VBL_PER_FRAME + (int)(e - s_e)) & 3) == 0) e->see = d < 1300 && clear_line(e);
    if (!e->see) return d < HEAR[e->fam][lvl()] ? 2 : 0;
    int reach = e->fam == F_SCU ? SPIT[lvl()] * (li < 2 ? 3 : 2) / 2 : e->fam == F_MKN ? 220 : off < DEG(5) ? 300 : 180, cone = e->fam == F_SCU ? DEG(8) : e->fam == F_MKN ? DEG(15) : DEG(30);
    if (d < reach && off < cone) return 3;
    if (d < SEE[e->fam][li] && off < DEG(VIEW[e->fam])) return 1;
    return d < HEAR[e->fam][lvl()] ? 2 : 0;
}
static void noises(Enemy *e, int t0, bool walking, int len) {
    static const s16 STEP[3] = { 12019, 12500, 12100 };
    if (walking && len > 0) { int a = t0 % len, b = e->t % len, h1 = len / 15, h2 = len * 17 / 30; if ((a < h1 && b >= h1) || (a < h2 && b >= h2)) se_at(e, STEP[e->fam], .8f); }
    e->noise += VBL_PER_FRAME; if (e->st == S_STAY) return;
    if (e->fam == F_NSE) { if (e->noise >= 60) { e->noise = 0; se_at(e, 12103 + (int)(rnd01() * 3.99f), .6f); } return; }
    if (e->noise < 600 || (walking && rnd01() > .2f * VBL_PER_FRAME / 60)) return;
    se_at(e, e->fam == F_MKN ? 12505 + (int)(rnd01() * 3.99f) : 12001 + (int)(rnd01() * 7.99f), 1); e->noise = 0;
}
// every blow of James comes here first; true: handled
static bool ai_hurt(Enemy *e, int dmg, int weapon) {
    if (e->fam == F_NONE || e->st >= S_DOWN) return false;
    if (e->fam >= F_RED) return boss_hurt(e, dmg);
    if (e->st == S_RISE) return true;                                        // getting up: nothing touches him
    bool floor_ = e->st == S_FLOOR || e->st == S_FALL || e->st == S_CRAWL;
    e->hp -= dmg; e->end -= dmg; if (e->end < 0) e->end = 0;
    if (e->fam == F_TYU) { if (e->hp > 0) { go(e, S_FLOOR, M_WANDER); e->wait = 300; } return e->hp > 0; }
    if (floor_) { if (e->hp > 0) { if (e->st == S_CRAWL) go(e, S_FLOOR, M_WANDER); e->wait = 90; return true; } return false; }
    if (e->hp <= 0 || !(e->end > 0 && (e->end >= 100 || rnd01() <= e->end * .002f + .8f))) {
        if (e->id >= 1000) return false;                                      // the first monster of the story dies when he falls
        if (e->hp <= 0 && weapon >= 0) { e->hp = 0; }
        go(e, S_FALL, M_WANDER); return true;
    }
    go(e, S_HURT, M_CHASE); int w = s_weaponId; e->hc = w == 13 || w == 14 ? s_side ? "hurtl" : "hurtr" : "hurt"; { int c, len; clip_of(e->slot, e->hc, &c, &len); if (c < 0) e->hc = "hurt"; } return true;
}
static void ai_die(Enemy *e, bool fell);
static void ai_tick(int i) {
    Enemy *e = &s_e[i]; int c, len, t0 = e->t; float dx, dz, d = dist_to(e, &dx, &dz); e->t += VBL_PER_FRAME;
    int L = lvl(), want = (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)) & 32767, df = ((want - e->angle) << 17) >> 17, off = abs(df);
    if (e->fam >= F_RED) { e->t = t0; if (e->type == 12) { e->t += VBL_PER_FRAME; return; } if (e->fam == F_RED) red_tick(i, d, want, off, df); else if (e->fam == F_ONI) oni_tick(i, d, want, off); else if (e->fam == F_IKE) lip_tick(i, d, want, off); else if (e->fam == F_EDI) eddie_tick(i, d, want, off); else if (e->fam == F_BOS) last_tick(i, d, want, off); else pap_tick(i, d, want, off); return; }
    if (d > 3000 && e->st != S_FLOOR) { e->t = t0; return; }                 // far away: he rests
    if (e->fam == F_TYU) {                                                    // creepers: run about, dart in, bite, run off sideways
        static const s16 CH[4] = { 0, 100, 120, 150 }, BITE[4] = { 60, 40, 30, 20 }; float gap = d - 40, v = 200 + 25 * L;
        if (e->st == S_FLOOR) { if ((e->wait -= VBL_PER_FRAME) <= 0) go(e, S_WALK, M_WANDER); return; }
        if (e->st == S_ATTACK) { if (!e->struck && gap < 60) { e->struck = true; james_hit(5, false); se_at(e, 12200, .8f); } if (e->t >= BITE[L]) go(e, S_WALK, M_FLEE); return; }
        bool awake = L && (g_e.light || in_town());
        if (e->mood == M_FLEE) turn_to(e, want + 8192, DEG(5) * VBL_PER_FRAME); else if (e->mood == M_CHASE) turn_to(e, want, DEG(5) * VBL_PER_FRAME); else if (rnd01() < .02f) e->angle = (e->angle + (int)(rnd01() * 5461)) & 32767;
        if (!step_on(i, v)) { e->angle = (e->angle + DEG(60) + (int)(rnd01() * DEG(90))) & 32767; if (e->mood == M_FLEE) e->mood = M_WANDER; }
        if ((e->noise -= VBL_PER_FRAME) <= 0) { e->noise = 8 + (int)(rnd01() * 30); if (d < 500) se_at(e, 12200 + (int)(rnd01() * 7.99f), .15f); }
        if (e->mood == M_FLEE) { if (gap > CH[L]) e->mood = M_WANDER; } else if (awake && gap < 30 && off < DEG(60)) go(e, S_ATTACK, M_CHASE); else e->mood = awake && gap < CH[L] ? M_CHASE : M_WANDER;
        return;
    }
    static const u8 RATE[4] = { 70, 80, 100, 120 }; static const s16 DOWN[3][4] = { { 900, 400, 300, 240 }, { 900, 500, 400, 300 }, { 600, 480, 360, 300 } }, STEPV[3] = { 80, 115, 65 };
    static const float PROB[3][4] = { { .5f, .5f, .7f, .8f }, { .4f, .5f, .8f, .9f }, { .1f, .5f, .7f, .9f } }, AGAIN[3][4] = { { 0, 0, .2f, .5f }, { 0, 0, .2f, .6f }, { .1f, .5f, .7f, .9f } };
    int turn = DEG(3) * RATE[L] / 100 * VBL_PER_FRAME; if (!in_town() && !g_e.light) turn /= 2;
    float full = e->hpMax > 0 ? (float)e->hp / e->hpMax : 1, v = STEPV[e->fam] * RATE[L] * .01f * (.6f + .4f * full);
    if (e->st < S_FALL && e->st != S_HURT && e->end < e->endMax && L) { static const u8 R[4] = { 0, 1, 2, 4 }; if ((g_vbl & 3) < VBL_PER_FRAME) e->end += R[L]; }
    switch (e->st) {
    case S_STAY: {                                                            // the mannequin stands dead still until light or steps wake her
        e->t = t0; if (e->wait > 0) { if ((e->wait -= VBL_PER_FRAME) <= 0) goto wake; return; }
        if ((((int)g_vbl / VBL_PER_FRAME + i) & 3) || d > 700 || !clear_line(e)) return;
        float fa = g_e.pl.angle * 6.2831853f / 32768, front = (-dx * sinf(fa) + dz * cosf(fa)) / d;
        bool seen = in_town() || (g_e.light ? d <= 450 && front > .766f : d <= 250 && off < DEG(90));
        if (!seen && d >= 180) return;
    wake: go(e, S_ATTACK, M_CHASE); se_at(e, 12503 + (int)(rnd01() * 1.99f), 1);
        for (int k = 0; k < MAXE; k++) if (k != i && s_e[k].used && s_e[k].st == S_STAY && !s_e[k].wait) { float qx = s_e[k].x - e->x, qz = s_e[k].z - e->z; if (qx * qx + qz * qz < 200 * 200) s_e[k].wait = 90; }
        return; }
    case S_ATTACK: {
        clip_of(e->slot, e->alt ? "attack2" : "attack", &c, &len);
        if (e->fam != F_SCU || in_town()) turn_to(e, want, e->fam == F_SCU ? turn / 3 : turn);
        if (e->fam == F_MKN) step_on(i, 88); else if (e->fam == F_NSE) step_on(i, e->alt ? 78 : 41);
        if (e->fam != F_SCU && L < 2) { int q = VBL_PER_FRAME * RATE[L] + e->lost; e->t = t0 + q / 100; e->lost = q % 100; }      // slower blows on the lower levels
        int n = e->fam == F_SCU ? 24 : e->fam == F_MKN ? 35 : e->alt ? 34 : 32, f0 = e->fam == F_SCU ? 9 : e->fam == F_MKN ? 19 : e->alt ? 13 : 15, f1 = e->fam == F_SCU ? 22 : f0 + 4, f = e->t * n / (len ? len : 1);
        if (e->fam == F_SCU && f >= 10 && f < 20) fx_acid(e->x / 100, e->y / 100 + 1.4f, e->z / 100, e->angle);
        if (!e->struck && f >= f0 && f <= f1 && clear_line(e)) {
            float s = sinf(off * 6.2831853f / 32768) * d, reach = e->fam == F_SCU ? (in_town() || g_e.light ? 390 : 270) : 166;
            if (e->fam == F_SCU ? off < DEG(80) && d < reach && s < 76 : d < reach && off < DEG(57)) { e->struck = true; james_hit(e->fam == F_SCU ? 7 : e->fam == F_MKN ? 18 : e->alt ? 15 : 20, e->fam == F_SCU); }
        }
        if (e->t >= len) { if (rnd01() < AGAIN[e->fam][L] && senses(e, d, off) == 3) { go(e, S_ATTACK, M_CHASE); e->alt = !e->alt && e->fam != F_SCU; } else go(e, S_WALK, M_CHASE); }
        return; }
    case S_HURT: clip_of(e->slot, e->hc ? e->hc : "hurt", &c, &len); if (e->t >= len) go(e, S_IDLE, M_CHASE); return;
    case S_FALL: clip_of(e->slot, "down", &c, &len); if (e->t >= len) { if (e->hp <= 0) { ai_die(e, true); return; } go(e, S_FLOOR, M_WANDER); e->wait = DOWN[e->fam][L]; } return;
    case S_FLOOR:
        noises(e, t0, false, 0);
        if (e->hp <= 0) { ai_die(e, true); return; }
        if ((e->wait -= VBL_PER_FRAME) > 0 || s_stomp) { if (e->t >= 60) { e->t = 0; e->alt = rnd01() < .5f + full * .4f; e->hp += 10; if (e->hp > e->hpMax) e->hp = e->hpMax; } return; }
        if (!L) { ai_die(e, true); return; }                                   // beginner: he does not get up
        e->hp += 50; if (e->hp > e->hpMax) e->hp = e->hpMax; e->end = e->endMax < e->hp ? e->endMax : e->hp; e->alt = false;
        if (e->fam == F_SCU && rnd01() < .8f) { go(e, S_CRAWL, M_WANDER); e->wait = 90 + (int)(rnd01() * 180); return; }
        go(e, S_RISE, M_CHASE); return;
    case S_RISE: clip_of(e->slot, "rise", &c, &len); if (e->t >= len) go(e, S_WALK, M_CHASE); return;
    case S_CRAWL:                                                             // scuttles over the floor and grabs at the legs
        if ((e->noise -= VBL_PER_FRAME) <= 0) { e->noise = 20; se_at(e, 12009 + (int)(rnd01() * 5.99f), .9f); }
        if (!e->struck && d < 120) turn_to(e, want, turn); else if (rnd01() < .01f * VBL_PER_FRAME) e->homeA = (e->angle + (int)((rnd01() - .5f) * 16384)) & 32767;
        else turn_to(e, e->homeA, turn);
        if (!step_on(i, (L ? 300 : 220) * (.75f + .25f * full))) { e->angle = e->homeA = (e->angle + DEG(70) + (int)(rnd01() * DEG(60))) & 32767; }
        if (L > 1 && !e->struck && d < 95 && off < DEG(60)) { e->struck = true; james_hit(5, false); }
        if ((e->wait -= VBL_PER_FRAME) <= 0 && !s_stomp) { if (rnd01() < .3f && L) go(e, S_RISE, M_CHASE); else { go(e, S_FLOOR, M_WANDER); e->wait = 90 + (int)(rnd01() * 180); } }
        return;
    }
    // on his feet: standing or walking
    int s = senses(e, d, off); clip_of(e->slot, "walk", &c, &len); noises(e, t0, e->st == S_WALK, len);
    if (e->st == S_IDLE) {
        if (e->mood != M_WANDER || s) turn_to(e, want, turn);
        clip_of(e->slot, "idle", &c, &len); if (e->t < len) return;
        go(e, S_WALK, s ? M_CHASE : M_WANDER); return;
    }
    if (s == 3 && e->t > 30) {
        if (rnd01() < PROB[e->fam][L]) { go(e, S_ATTACK, M_CHASE); e->alt = e->fam != F_SCU && rnd01() < .5f; if (e->fam == F_SCU) se_at(e, 12000, 1); else if (e->fam == F_NSE) se_at(e, 12107 + (int)(rnd01() * 1.99f), 1); else se_at(e, 12501 + (int)(rnd01() * 1.99f), .9f); }
        else go(e, S_IDLE, M_CHASE);
        return;
    }
    if (s == 1 || s == 3) e->mood = M_CHASE, e->lost = 0;
    else if (s == 2) { if (e->mood == M_WANDER) { go(e, S_IDLE, M_CHASE); return; } }
    else if (e->mood == M_CHASE && (e->lost += VBL_PER_FRAME) > 120) e->mood = M_WANDER, e->homeX = e->x, e->homeZ = e->z, e->homeA = e->angle;
    if (e->mood == M_CHASE) { turn_to(e, want, turn); v *= 1 - off / 32768.0f; }
    else {
        float hx = e->homeX - e->x, hz = e->homeZ - e->z; float r = rnd01();
        if (hx * hx + hz * hz > (e->fam == F_MKN ? 1000 * 1000 : 600 * 600)) e->homeA = (int)(atan2f(hx, -hz) * (32768 / 6.2831853f)) & 32767;
        else if (r < .01f) e->homeA = (e->angle + (int)((rnd01() - .5f) * 8192)) & 32767;
        else if (r > .998f) { if (e->fam == F_NSE) se_at(e, 12109 + (int)(rnd01() * 1.99f), 1); go(e, S_IDLE, M_WANDER); return; }
        turn_to(e, e->homeA, turn);
    }
    if (!step_on(i, v) && e->mood == M_WANDER) e->homeA = (e->angle + DEG(75) + (int)(rnd01() * DEG(90))) & 32767;
}
static void script_end(Enemy *e);
#include "bossai.h"
