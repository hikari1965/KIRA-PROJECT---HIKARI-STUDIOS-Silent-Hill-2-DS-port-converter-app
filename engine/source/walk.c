// HIKARI DEMAKE KIT - walking on the room's collision grid, and the three cameras
// (free fly for the viewer, follow behind the walker, fixed room cameras with hard cuts).
#include <math.h>
#include "hdk.h"

Engine g_e;

#define STEP_UP FX(0.45)
#define BODY_LO 25      // cm above the floor where walls start to block
#define BODY_HI 160

// highest walkable floor in the cell at (x,z) that is at most STEP_UP above footY
bool walk_floor(fx x, fx z, fx footY, fx *outY) {
#ifdef HDK_GAME
    if (g_boat) { *outY = footY > g_e.pl.y ? g_e.pl.y : footY; return true; }
#endif
#ifdef HDK_GAME
    if (col_on()) return col_floor_fx(x, z, footY, outY);
#endif
    HdkColHdr *c = g_room.col;
    int cxm = (x * 100 >> 12) - c->x0, czm = (z * 100 >> 12) - c->z0;   // cm from grid origin
    if (cxm < 0 || czm < 0) return false;
    int ix = cxm / c->cell, iz = czm / c->cell;
    if (ix >= c->nx || iz >= c->nz) return false;
    HdkCell cell = g_room.cell[iz * c->nx + ix];
    int nfloor = (cell >> 24) & 15, nwall = cell >> 28;
    const s16 *p = g_room.pool + (cell & 0xFFFFFF);
    int foot = footY * 100 >> 12, best = -32768;
    for (int i = 0; i < nfloor; i++) {
        int f = p[i];
        if (f > foot + 45 || f <= best) continue;
        bool blocked = false;
        for (int w = 0; w < nwall; w++) {
            int lo = p[nfloor + 2 * w], hi = p[nfloor + 2 * w + 1];
            if (lo < f + BODY_HI && hi > f + BODY_LO) { blocked = true; break; }
        }
        if (!blocked) best = f;
    }
    if (best == -32768) return false;
    *outY = CM2FX(best);
    return true;
}

static bool can_stand(fx x, fx z, fx y, fx *ny) {
    fx r = FX(0.2), t;
    if (script_blocked(x, z)) return false;   // invisible walls from the event script
    if (!walk_floor(x, z, y, ny)) return false;
    // body radius: the four side points must have some floor too
    return walk_floor(x + r, z, y, &t) && walk_floor(x - r, z, y, &t) &&
           walk_floor(x, z + r, y, &t) && walk_floor(x, z - r, y, &t);
}

// a wall of the visible room between lo and hi cm above y (camera)
bool walk_solid(fx x, fx z, fx y, int lo, int hi) {
    HdkColHdr *c = g_room.col;
    int cxm = (x * 100 >> 12) - c->x0, czm = (z * 100 >> 12) - c->z0;
    if (cxm < 0 || czm < 0 || cxm / c->cell >= c->nx || czm / c->cell >= c->nz) return true;
    HdkCell cell = g_room.cell[czm / c->cell * c->nx + cxm / c->cell];
    int nf = (cell >> 24) & 15, nw = cell >> 28, f = y * 100 >> 12; const s16 *p = g_room.pool + (cell & 0xFFFFFF) + nf;
    for (int w = 0; w < nw; w++) if (p[2 * w] < f + hi && p[2 * w + 1] > f + lo) return true;
    return false;
}

static bool try_move(Pose *p, fx dx, fx dz) {
    fx ny;
#ifdef HDK_GAME
    { void lane_step(fx, fx, fx *, fx *); if (!g_scriptWalk && !g_e.debug) lane_step(p->x, p->z, &dx, &dz); }      // kira/lane.c: the road of the opening
    if (col_on() && !g_boat) return !script_blocked(p->x + dx, p->z + dz) && col_move_fx(&p->x, &p->y, &p->z, dx, dz, 900, 130);
#endif
    if (can_stand(p->x + dx, p->z + dz, p->y, &ny)) { p->x += dx; p->z += dz; return true; }
    if (can_stand(p->x + dx, p->z, p->y, &ny)) { p->x += dx; return true; }      // slide
    if (can_stand(p->x, p->z + dz, p->y, &ny)) { p->z += dz; return true; }
    return false;
}

// Controls (walk modes): D-pad = tank (UP forward, LEFT/RIGHT turn) or, with X toggled,
// relative to the camera (the walker turns toward the pressed direction and walks);
// B run, L/R side-step, A (held) over-the-shoulder view.
void walk_update(int keys, int held) {
    Pose *p = &g_e.pl;
    // Game layout (AKIRA's DS mapping of the PS2 buttons): B = run, A = action / accept, Y = flashlight,
    // X = map/items, L (held) = weapon ready: only then A strikes, R = the camera behind him and back (the original's search view, switched). Debug layout: same run key, A = shoulder view, X toggles controls.
    bool game = !g_e.debug;
    bool run = (held & KEY_B) != 0;
    if (!game && (keys & KEY_X)) g_e.ctl2d = !g_e.ctl2d;
    g_e.search = !game && (held & KEY_A) != 0; 
    if (game && (keys & KEY_R)) g_e.look = !g_e.look;
    g_e.lookHeld = game && g_e.look; g_e.ready = game && (held & KEY_L) && game_weapon(); if (g_e.ready) run = false;
    fx sp = (run ? FX(0.075) : FX(0.035)) * VBL_PER_FRAME;
    sp = sp * (g_scriptWalk ? g_walkPct : PLAYER_PCT) / 100;
    int dir = 0;
    if (!g_e.ctl2d) {
        int turn = (run ? DEG(4) : DEG(3)) * VBL_PER_FRAME;
        if (held & KEY_LEFT) p->angle -= turn;
        if (held & KEY_RIGHT) p->angle += turn;
        dir = (held & KEY_UP) ? 1 : (held & KEY_DOWN) ? -1 : 0;
    } else {
        int jx = ((held & KEY_RIGHT) ? 1 : 0) - ((held & KEY_LEFT) ? 1 : 0);
        int jz = ((held & KEY_DOWN) ? 1 : 0) - ((held & KEY_UP) ? 1 : 0);
        if (jx || jz) {
            // camera yaw (0 = looking toward -z), then the pressed direction relative to it
            fx vx = g_e.tx - g_e.ex, vz = g_e.tz - g_e.ez;
            int cam = (int)(atan2f((float)vx, (float)-vz) * (32768.0f / 6.2831853f));
            int rel = (int)(atan2f((float)jx, (float)-jz) * (32768.0f / 6.2831853f));
            int want = cam + rel;
            int diff = (s16)((want - p->angle) & 0xFFFF);
            diff = (diff << 17) >> 17;                         // wrap to -16384..16383
            int step = DEG(10) * VBL_PER_FRAME;
            p->angle += diff > step ? step : diff < -step ? -step : diff;
            dir = 1;
        }
    }
    if (game && dir < 0) sp = FX(0.035) * VBL_PER_FRAME * PLAYER_PCT / 125;      // backwards: at 0.8 of his walk and never running, as in the original (3DS port, move.c)
    g_e.running = run && dir > 0;
    if (dir) try_move(p, fmul(isin(p->angle), sp) * dir, fmul(-icos(p->angle), sp) * dir);
    int side = game ? 0 : ((held & KEY_R) ? 1 : 0) - ((held & KEY_L) ? 1 : 0);
    if (side) {
        fx ss = FX(0.03) * VBL_PER_FRAME;
        try_move(p, fmul(icos(p->angle), ss) * side, fmul(isin(p->angle), ss) * side);
    }
    p->angle &= 0x7FFF;
    fx fy;
    if (walk_floor(p->x, p->z, p->y, &fy)) {
        if (fy > p->y) p->y = fy;                         // step up
        else if (p->y - fy > FX(0.08) * VBL_PER_FRAME) p->y -= FX(0.08) * VBL_PER_FRAME;  // fall / step down
        else p->y = fy;
    }
}

static void fly_update(int held) {
    Pose *f = &g_e.fly;
    if (held & KEY_LEFT) f->angle -= DEG(2) * VBL_PER_FRAME;
    if (held & KEY_RIGHT) f->angle += DEG(2) * VBL_PER_FRAME;
    if (held & KEY_L) f->pitch += DEG(1);
    if (held & KEY_R) f->pitch -= DEG(1);
    if (f->pitch > DEG(80)) f->pitch = DEG(80);
    if (f->pitch < -DEG(80)) f->pitch = -DEG(80);
    fx sp = ((held & KEY_B) ? FX(0.12) : FX(0.04)) * VBL_PER_FRAME;
    fx dx = fmul(isin(f->angle), sp), dz = fmul(-icos(f->angle), sp);
    if (held & KEY_UP) { f->x += dx; f->z += dz; }
    if (held & KEY_DOWN) { f->x -= dx; f->z -= dz; }
    if (held & KEY_X) f->y += sp;
    if (held & KEY_A) f->y -= sp;
}

void cams_update(bool snap) {
    int held = keysHeld();
    if (g_e.mode == CAM_FLY) {
        fly_update(held);
        Pose *f = &g_e.fly;
        fx cp = icos(f->pitch);
        g_e.ex = f->x; g_e.ey = f->y; g_e.ez = f->z;
        g_e.tx = f->x + fmul(fmul(isin(f->angle), cp), FX(4));
        g_e.ty = f->y + fmul(isin(f->pitch), FX(4));
        g_e.tz = f->z + fmul(fmul(-icos(f->angle), cp), FX(4));
        return;
    }
    if (g_scriptLock) held = 0;              // an event is running: the walker waits
    if (g_scriptWalk) {          // scripted walk (op walk x z): face the target and walk forward
        static int frames; Pose *q = &g_e.pl;
        float cx_ = (float)q->x * 100.0f / 4096.0f, cz_ = (float)q->z * 100.0f / 4096.0f;
        if (g_walkQ[0][0] == 0x7FFFFFFF) g_walkQ[0][0] = (int)cx_;
        if (g_walkQ[0][1] == 0x7FFFFFFF) g_walkQ[0][1] = (int)cz_;
        float dx = g_walkQ[0][0] - cx_, dz = g_walkQ[0][1] - cz_;
        if (dx * dx + dz * dz < 35.0f * 35.0f || ++frames > 1500) {      // reached (or stuck): next waypoint
            frames = 0;
            for (int i = 1; i < g_walkN; i++) { g_walkQ[i - 1][0] = g_walkQ[i][0]; g_walkQ[i - 1][1] = g_walkQ[i][1]; }
            if (--g_walkN <= 0) { g_walkN = 0; g_scriptWalk = false; }
            walk_update(0, 0);
        }
        else {
            float a = atan2f(dx, -dz); if (a < 0) a += 6.2831853f;
            q->angle = (int)(a * (32768.0f / 6.2831853f)) & 32767;
            walk_update(0, KEY_UP);
        }
    } else {
#ifdef HDK_GAME
        void bodies_apart(fx, fx); fx wx = g_e.pl.x, wz = g_e.pl.z; walk_update(g_scriptLock ? 0 : keysDown(), held); if (!snap) bodies_apart(wx, wz);
#else
        walk_update(g_scriptLock ? 0 : keysDown(), held);
#endif
    }
    Pose *p = &g_e.pl;
#ifdef HDK_GAME
    if (enemy_james_rises()) return;
#endif
    fx tx = p->x, ty = p->y + FX(1.2), tz = p->z;
    fx ex, ey, ez;
    g_e.fovy = DEG(60);
    if (g_e.mode == CAM_ROOM && !g_e.search) {
        if (roadcam_update(&ex, &ey, &ez, &tx, &ty, &tz)) snap = true;   // new road: cut
    } else if (g_e.mode == CAM_FOLLOW || g_e.mode == CAM_ROOM) {    // ROOM without roads / A held
        if (g_e.mode == CAM_ROOM) {   // A held: look ahead from just behind the head (walker hidden)
            fx sx = isin(p->angle), sz = -icos(p->angle);
            ex = p->x - fmul(sx, FX(0.25)); ez = p->z - fmul(sz, FX(0.25)); ey = p->y + FX(1.65);
            tx = p->x + fmul(sx, FX(4)); tz = p->z + fmul(sz, FX(4)); ty = p->y + FX(1.3);
        }
        else {
        ex = p->x - fmul(isin(p->angle), FX(2.0));
        ez = p->z + fmul(icos(p->angle), FX(2.0));
        ey = p->y + FX(1.9);
        }
    } else {
        // fixed cameras: the nearest node that is at least 1.5 m away from the walker
        int best = -1; int64_t bd = 0;
        for (u32 i = 0; i < g_room.h->cam_count; i++) {
            fx cx = CM2FX(g_room.cam[i].pos[0]) - p->x, cz = CM2FX(g_room.cam[i].pos[2]) - p->z;
            int64_t d = (int64_t)cx * cx + (int64_t)cz * cz;
            if (d < (int64_t)FX(1.5) * FX(1.5)) continue;
            if (best < 0 || d < bd) { best = i; bd = d; }
        }
        if (best < 0) best = 0;
        g_e.fixedCam = best;
        ex = CM2FX(g_room.cam[best].pos[0]); ey = CM2FX(g_room.cam[best].pos[1]); ez = CM2FX(g_room.cam[best].pos[2]);
        snap = true;   // hard cuts
    }
    if (g_scriptEyeOn) {   // scripted close-up shot (camset)
        ex = CM2FX(g_scriptEye[0]); ey = CM2FX(g_scriptEye[1]); ez = CM2FX(g_scriptEye[2]);
        tx = CM2FX(g_scriptEye[3]); ty = CM2FX(g_scriptEye[4]); tz = CM2FX(g_scriptEye[5]);
        extern int g_scriptFov; g_e.fovy = g_scriptFov ? g_scriptFov : DEG(50); g_e.camFree = true; snap = true;
    }
#ifdef HDK_PROPCAM
    { bool stagemdl_nearest(fx *p); fx q[3]; if (!g_demoOn && stagemdl_nearest(q)) {      // test: look at the nearest pickup / object from close by
        fx dx = g_e.pl.x - q[0], dz = g_e.pl.z - q[2]; float l = sqrtf((float)dx * dx + (float)dz * dz); if (l < 1) l = 1;
        g_e.ex = q[0] + (fx)(dx / l * FX(1.1)); g_e.ez = q[2] + (fx)(dz / l * FX(1.1)); g_e.ey = q[1] + FX(.7); g_e.tx = q[0]; g_e.ty = q[1]; g_e.tz = q[2]; g_e.fovy = DEG(45); g_e.camFree = true; return; } }
#endif
    if (g_demoOn) { demo_camera(); g_e.camFree = true; return; }     // the scene's own camera track
    if (snap) { g_e.ex = ex; g_e.ey = ey; g_e.ez = ez; g_e.tx = tx; g_e.ty = ty; g_e.tz = tz; return; }
    const int ke = VBL_PER_FRAME == 2 ? 2 : 3, kt = VBL_PER_FRAME == 2 ? 1 : 2;   // same easing per second
    g_e.ex += (ex - g_e.ex) >> ke; g_e.ey += (ey - g_e.ey) >> ke; g_e.ez += (ez - g_e.ez) >> ke;
    g_e.tx += (tx - g_e.tx) >> kt; g_e.ty += (ty - g_e.ty) >> kt; g_e.tz += (tz - g_e.tz) >> kt;
}
