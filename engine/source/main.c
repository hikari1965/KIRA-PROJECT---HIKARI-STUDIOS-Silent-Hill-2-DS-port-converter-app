// HIKARI DEMAKE KIT - main loop: room list, input, cameras, stats.
// Controls (all modes): Y flashlight, SELECT fog, START camera mode, touch buttons (room, mode...).
//   ROOM/WALK: D-pad tank controls (X: switch to camera-relative), B run, L/R side-step,
//              A held: over-the-shoulder view.  ROOM = the room's own camera roads (default).
//   FLY:  D-pad move/turn, B fast, X up, A down, L/R pitch.
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <filesystem.h>
#include "hdk.h"

volatile int g_vbl; int g_loadStay;
#ifdef HDK_GAME
void fogsheet_vbl(int fade);
static void veil_vbl(void) { if (g_still) return; if (g_veil == 3) { REG_DISPCNT |= DISPLAY_BG0_ACTIVE; BG_PALETTE[0] = 0; g_veil = 0; } else if (g_veil == 2) g_veil = 3; }
static void on_vblank(void) { g_vbl++; veil_vbl(); loading_vbl(); fogsheet_vbl(loading_on() ? 32 : game_fade()); }
#else
static void on_vblank(void) { g_vbl++; if (g_veil == 3) { REG_DISPCNT |= DISPLAY_BG0_ACTIVE; g_veil = 0; } else if (g_veil == 2) g_veil = 3; }
#endif

#ifdef HDK_CHECKTABLE
void card_table_check(int where);
#define CHK(n) card_table_check(n)
#else
#define CHK(n)
#endif
#ifdef HDK_EVLOG
extern u32 g_stg[10]; static int g_rlFree, g_rlBlock; static int s_prof[10], s_profN, s_profT;
static int lines(void) { int a = g_vbl, b = vline(); if (a != g_vbl) { a = g_vbl; b = 0; } return a * 263 + b; }
void prof(int k) { CHK(k); int t = lines(); if (k >= 0) { extern u32 g_perf[]; s_prof[k] += t - s_profT; g_perf[20 + k] += t - s_profT; g_stg[k] += t - s_profT; } s_profT = t;
#ifdef HDK_SAMPLE
    extern int g_sampAt; g_sampAt = k + 1;
#endif
    if (k == 9 && ++s_profN == 30) { char l[40]; int n = 0; for (int i = 0; i < 9; i++) n += snprintf(l + n, sizeof l - n, "%d ", s_prof[i] * 64 / 3000); memset(s_prof, 0, sizeof s_prof); s_profN = 0;      // tenths of a ms
        while (n < 32) l[n++] = ' '; l[32] = 0; ui_touch_text(7, 0, l);
        snprintf(l, sizeof l, "RL %s t%d e%d r%d %d/%d w%d>%d/%d ", g_rl.name, g_rl.tries, g_rl.err, g_rl.why, g_rl.free >> 10, g_rl.block >> 10, g_rl.want >> 10, g_rlFree, g_rlBlock); ui_touch_text(10, 0, l); } }
#endif
#ifdef HDK_SAMPLE                                      // sampling profiler: which function runs, 2047 times a second (tools/test/prof.py reads it)
u16 g_pcs[0x6000]; u32 g_pcN; extern u8 __sp_irq[];
u32 g_pcRaw[4]; int g_sampWant = -1, g_sampAt; static void on_sample(void) { if (g_sampWant >= 0 && g_sampAt != g_sampWant) return; u32 pc = *(u32 *)(__sp_irq - 4) - 4; g_pcN++; extern u32 g_pcRaw[4]; if (pc >> 24 != 2 && (pc & 0x7ff0) >= 0x3560) { g_pcRaw[0] = pc; g_pcRaw[1] = ((u32 *)__sp_irq)[-2]; g_pcRaw[2]++; } u32 i = pc >> 24 == 0xff ? 0x57ff : pc >> 24 == 2 ? (pc & 0xffffff) >> 4 : 0x5800 + ((pc & 0x7fff) >> 4); if (i < 0x6000) g_pcs[i]++; }
#endif
extern int g_missed;
static char s_rooms[420][24];
static int s_nrooms, s_cur, s_lastV;
static bool s_roomPref;        // the user wants the room camera (falls back to follow without data)

static int s_seekTab = -99; static u8 *s_romFile;
static void read_room_list(void) {
    FILE *f = fopen("nitro:/rooms/rooms.txt", "r");
    if (!f) return;
    char line[64];
    while (s_nrooms < 420 && fgets(line, sizeof line, f)) {
        int n = strcspn(line, "\r\n");
        line[n] = 0;
        if (n == 0) continue;
        snprintf(s_rooms[s_nrooms++], 24, "%s", line);
    }
    fclose(f);
}

bool engine_goto_room(const char *name, bool hasPos, fx x, fx y, fx z, int angle);
// for the log: how the place just left was drawn, and where its time went (lines of the screen, prof() in hdk.h)
u32 g_stg[10]; int g_stgT;
static struct { u32 n, late, lines; int most, polys; } s_rs; static int s_stepCost[6] = { 90, 90, 90, 90, 90, 90 };      // lines the dearest step took lately: unpacking (by its kind: table, tables, lists, pictures, collision), [5] a block from the card
#ifdef HDK_EVLOG
u32 g_perf[30] = { 0, 0, 0, 0, 0, 1 << 30 };      // tests: pictures, late ones, lines, most, corners lit, least free memory; pieces in the beam without light of their own: too big, no table room, no memory, no time
#endif
static void room_stat(int lines) { if (lines > 2630) return;
#ifdef HDK_EVLOG
    g_perf[0]++; g_perf[1] += g_missed != 0; if (g_missed) { extern int g_vtSpent, g_lastPolys; g_perf[16] += g_vtSpent; g_perf[17] += lines; g_perf[18] += g_rs.lightLines; g_perf[19] += g_lastPolys; } g_perf[2] += lines; if (lines > (int)g_perf[3]) g_perf[3] = lines; g_perf[4] += g_rs.litVerts; if ((u32)heap_free() < g_perf[5]) g_perf[5] = heap_free();
#endif
    s_rs.n++; s_rs.lines += lines; if (g_missed) s_rs.late++; if (lines > s_rs.most) s_rs.most = lines; if (g_rs.hwPolys > s_rs.polys) s_rs.polys = g_rs.hwPolys; }
#define STG(i) (unsigned long)(g_stg[i] / s_rs.n)
extern bool g_streamLater;
static void enter_room(int i) {
    if (s_nrooms == 0) return;
#ifdef HDK_SAMPLE
    extern int g_sampAt; g_sampAt = 77;      // samp.sh with ST=77: only the change of room
#endif
    if (s_rs.n > 30 && g_room.h) { log_add("  %-6s %lu pictures, %lu late, work %lu lines, most %d (a picture has %d), polygons %d\n", g_room.name, (unsigned long)s_rs.n, (unsigned long)s_rs.late, (unsigned long)(s_rs.lines / s_rs.n), s_rs.most, VBL_PER_FRAME * 263, s_rs.polys); log_add("         lines: script %lu game %lu camera %lu pieces %lu choice %lu light %lu figures %lu things %lu room %lu\n", STG(0), STG(1), STG(2), STG(3), STG(4), STG(5), STG(6), STG(7), STG(8)); }
    memset(&s_rs, 0, sizeof s_rs); memset(g_stg, 0, sizeof g_stg); int v0 = g_vbl;
    s_cur = (i + s_nrooms) % s_nrooms;
    if (g_room.data && !strcmp(g_room.name, s_rooms[s_cur])) {      // already here (a scene in the same place, a warp inside the room): nothing to read again
#ifdef HDK_GAME
        stagemdl_unload(); fx_unload();
#endif
    } else if (!room_load(s_rooms[s_cur])
#ifdef HDK_FAILROOM                              // test only: every room load "fails", to look at the message
        || true
#endif
        ) {
        static const char *const why[] = { "", "file not found", "file table", "memory (table)", "bad data (head)", "memory (head)", "memory (room)", "bad data (room)", "shapes", "no texture", "memory (texture)", "bad data (texture)", "memory (shapes)" };       // nothing sensible can go on without a room
        loading_stop(); REG_DISPCNT = MODE_0_2D; BG_PALETTE[0] = 0; lcdMainOnBottom(); consoleDemoInit(); REG_MASTER_BRIGHT = (2 << 14) | 16; REG_MASTER_BRIGHT_SUB = 0;
        printf("\n This room could not be loaded.\n\n Room   %s\n Reason %d %s\n Error  %d\n Wanted %d KB\n Free   %d KB\n Block  %d KB\n Table  %d\n DSi    %d\n\n Please note these lines.\n Hold the power button to stop.", g_rl.name, g_rl.why, why[g_rl.why % 12], g_rl.err, g_rl.want >> 10, g_rl.free >> 10, g_rl.block >> 10, s_seekTab, isDSiMode());
        while (1) swiWaitForVBlank();
    }
#ifdef HDK_EVLOG
    g_rlFree = heap_free() >> 10; g_rlBlock = heap_block() >> 10;
#endif
#ifdef HDK_EVLOG
    int q[8], nq = 0;
#define MARK q[nq++] = lines(); CHK(40 + nq);
#else
#define MARK
#endif
    MARK render_room_setup();
    roadcam_reset();
#ifdef HDK_GAME
    col_room(s_rooms[s_cur]); MARK
    game_room(s_rooms[s_cur]); MARK env_room(); MARK
#endif
    enemy_room(s_rooms[s_cur]); { extern void file_ahead_drop(void); file_ahead_drop(); } MARK      // (the collision file read ahead has been used)
    HdkHeader *h = g_room.h;
    g_e.pl.x = CM2FX(h->spawn[0]); g_e.pl.y = CM2FX(h->spawn[1]); g_e.pl.z = CM2FX(h->spawn[2]);
    g_e.pl.angle = h->spawn_angle;
    g_e.fly = g_e.pl;
    g_e.fly.y += FX(1.6);
    g_e.fly.pitch = 0;
    if (s_roomPref) g_e.mode = CAM_ROOM;   // no camera data: follow
    if (!g_streamLater) cams_update(true);      // his real place comes in a moment (engine_goto_room): looking at the room's own start first threw the original camera back to 1.6 m behind him at every new piece of a road (AKIRA 2026-12-27)
    MARK
    ui_game_refresh(); MARK
#ifdef HDK_EVLOG
    { extern void ld_mark(int); ld_mark(6); }
#endif
    log_add("  all in %d ms%s; a step ahead: card %d, unpacking %d lines\n", (g_vbl - v0) * 1000 / 60, g_photo < 0 ? " behind the photo" : g_photo ? " behind fog" : "", s_stepCost[5], s_stepCost[3]); if (g_room.streaming) log_later(); else log_write();      // from piece to piece of a street he must not wait for the card once more
#ifdef HDK_EVLOG
    MARK log_add("  lines: collision %d game %d fog %d enemies %d camera %d panel %d log %d\n", q[1] - q[0], q[2] - q[1], q[3] - q[2], q[4] - q[3], q[5] - q[4], q[6] - q[5], q[7] - q[6]);
#endif
}

// scripts: go to a room by name, at the room's spawn point or at a given place (fx, angle)
// ---- outdoor tiles (nitro:/rooms/tiles.txt from tools/kira_worldgen.py): "name ox oy oz xmin xmax zmin zmax group" (metres).
// The 3DS port streams neighbouring maps; here the walker hops to the neighbour map when he leaves the current
// map's box into a box of the same group, keeping his world position.
static Tile *s_tiles; static int s_ntiles;
static void tiles_load(void) {
    FILE *f = fopen("nitro:/rooms/tiles.txt", "r"); if (!f) return;
    s_tiles = malloc(420 * sizeof(Tile)); char line[160];
    while (s_tiles && s_ntiles < 420 && fgets(line, sizeof line, f)) {
        Tile *t = &s_tiles[s_ntiles];
        if (sscanf(line, "%23s %f %f %f %f %f %f %f %d", t->name, &t->ox, &t->oy, &t->oz, &t->x0, &t->x1, &t->z0, &t->z1, &t->group) == 9) s_ntiles++;
    }
    fclose(f);
}
bool room_exists(const char *name) { for (int i = 0; i < s_nrooms; i++) if (!strcmp(s_rooms[i], name)) return true; return false; }
const Tile *tile_of(const char *room) {                 // asked for the same room many times a frame
    static int last; if (last < s_ntiles && !strcmp(s_tiles[last].name, room)) return &s_tiles[last];
    for (int i = 0; i < s_ntiles; i++) if (!strcmp(s_tiles[i].name, room)) { last = i; return &s_tiles[i]; }
    return NULL;
}
const char *tile_stack(const char *name, float y) { return !strcmp(name, "ru73") && y > 31.6f ? "ru74" : !strcmp(name, "ru74") && y < 31.0f ? "ru73" : NULL; }      // world height, m
const Tile *tile_at(const char *prefix, float wx, float wz) {      // the room of an area whose box holds a world point
    const Tile *best = NULL; float ba = 1e30f; size_t n = strlen(prefix);
    for (int i = 0; i < s_ntiles; i++) {
        const Tile *t = &s_tiles[i];
        if (strncmp(t->name, prefix, n) || wx < t->x0 || wx > t->x1 || wz < t->z0 || wz > t->z1) continue;
        float a = (t->x1 - t->x0) * (t->z1 - t->z0); if (a < ba) { ba = a; best = t; }
    }
    return best;
}
#ifdef HDK_GAME
int game_doors_near(char (*out)[8], float *metres, int max);
float col_ray_fx(fx x, fx y, fx z, fx x1, fx z1, int lo, int hi);
#endif
static int s_badTile[420], s_tileNow;
// the piece that takes over at a place (world metres): the first of the group whose box holds it and that has ground there. ahead: it must also have ground 1 m on
static int piece_for(const Tile *cur, float tx, float y, float tz, bool ahead) {
    float a = g_e.pl.angle * 6.2831853f / 32768.0f, ax = tx + sinf(a), az = tz - cosf(a);
    for (int i = 0; i < s_ntiles; i++) {
        Tile *t = &s_tiles[i]; if (t == cur || t->group != cur->group || tx < t->x0 || tx > t->x1 || tz < t->z0 || tz > t->z1) continue;
        if (ahead && (ax < t->x0 || ax > t->x1 || az < t->z0 || az > t->z1)) continue;
        if (s_badTile[i] > s_tileNow) continue;                    // this neighbour had no floor here a moment ago
#ifdef HDK_GAME
        if (!col_peek(t->name, tx, y, tz) || (ahead && !col_peek(t->name, ax, y, az))) continue;
#endif
        return i;
    }
    return -1;
}
// The cemetery (ca11) is the largest room and reaches up to its western gate; ca13 lies under the same path and ends at the same gate. Changing to it there leads nowhere,
// and beside ca11 there is memory for one prepared room only: it must be the one behind the gate (ca15).
static bool leads_nowhere(const char *cur, const char *to, float wx, float dirx) { return !strcmp(cur, "ca11") && !strcmp(to, "ca13") && (wx < -36 || (wx < 0 && dirx < -0.5f)); }
// The cemetery and the road behind it meet only at that gate, and it opens with A (the game's own door, which puts him down on the other side). Walking on into the
// other piece put him inside the bars, and from there they hold him on one side only: he went through the closed gate (AKIRA 2026-12-27).
// Only while he stands on the other side of the bars (x = -19,975 of the original, 39.95 m) than the piece he would get: once through, the road must come.
static bool gate_between(const char *a, const char *b, float wx) {
    #define GRAVE(n) (!strcmp(n, "ca11") || !strcmp(n, "ca13"))
    #define ROAD(n) (!strcmp(n, "ca15") || !strcmp(n, "ca16"))
    bool outside = wx < -39.95f; return (GRAVE(a) && ROAD(b) && !outside) || (ROAD(a) && GRAVE(b) && outside);
}
static char s_gate[12];                                          // the room behind the exit he walks up to (under 3 m), or nothing
static void tiles_update(int held) {
    static int tick, cool; if (!s_ntiles || (++tick & 3)) return;   // ~8 times a second at 30 fps
    s_tileNow++; if (cool > 0) { cool--; return; }
    Tile *cur = NULL;
    for (int i = 0; i < s_ntiles; i++) if (!strcmp(s_tiles[i].name, s_rooms[s_cur])) { cur = &s_tiles[i]; break; }
    if (cur) {      // two maps on top of each other: the tower of the last stairs, and from 32 m up the roof with the bed frame (one place in the original)
        const char *st = tile_stack(cur->name, cur->oy + g_e.pl.y / 4096.0f);
        if (st) { const Tile *t = tile_of(st); if (t && room_exists(st)) { engine_goto_room(st, true, g_e.pl.x + (fx)((cur->ox - t->ox) * 4096), g_e.pl.y + (fx)((cur->oy - t->oy) * 4096), g_e.pl.z + (fx)((cur->oz - t->oz) * 4096), g_e.pl.angle); cool = 6; } return; }
    }
    if (!cur || cur->group < 0) return;
    // probe 1 m ahead (D-pad held): no floor there in this map but inside a neighbour's box -> hop to the neighbour.
    // Also hop when the walker himself left this map's box. (The 3DS port streams neighbours; the DS holds one map.)
    float fa = g_e.pl.angle * 6.2831853f / 32768.0f;
    fx qx = g_e.pl.x + (fx)(sinf(fa) * 4096), qz = g_e.pl.z - (fx)(cosf(fa) * 4096), fy;
    float wx = cur->ox + g_e.pl.x / 4096.0f, wz = cur->oz + g_e.pl.z / 4096.0f;
    float px = cur->ox + qx / 4096.0f, pz = cur->oz + qz / 4096.0f;
    const float out = 1.0f;                                // this map also holds a strip of its neighbours: hop 1 m past its own box
    bool outside = wx < cur->x0 - out || wx > cur->x1 + out || wz < cur->z0 - out || wz > cur->z1 + out;
    bool blocked = (held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) && !walk_floor(qx, qz, g_e.pl.y + FX(1), &fy);
    if (!outside && !blocked) return;
    // Where is he put down? On his own spot, if the neighbour has ground there. Only else 1 m ahead, and never through a wall or a closed gate
    // (the cemetery gate was walked through that way, AKIRA 2026-12-23).
    for (int step = 0; step < (outside ? 1 : 2); step++) {
        float tx = step ? px : wx, tz = step ? pz : wz;
#ifdef HDK_GAME
        if (step && col_ray_fx(g_e.pl.x, g_e.pl.y, g_e.pl.z, qx, qz, 300, 900) < 1) return;
#endif
        int i = piece_for(cur, tx, cur->oy + g_e.pl.y / 4096.0f, tz, !step && !outside); if (i < 0) continue;
        Tile *t = &s_tiles[i];
            if (!outside && leads_nowhere(cur->name, t->name, wx, sinf(fa))) return;
            if (gate_between(cur->name, t->name, wx)) return;
            int a = g_e.pl.angle; float oy = cur->oy - t->oy;
#ifdef HDK_EVLOG
            { extern void card_list(void); const char *rn = room_ready_name(0), *r2 = room_ready_name(1); if ((!rn || strcmp(rn, t->name)) && (!r2 || strcmp(r2, t->name))) { char to[8][8]; float dd[8]; int nd = game_doors_near(to, dd, 8); log_add("  t%d MISS %s->%s at %.1f %.1f angle %d, ready %s, busy %d has %d doors %d %s %.1f\n", g_vbl, cur->name, t->name, wx, wz, a, rn ? rn : "-", 0, card_has(t->name), nd, nd ? to[0] : "", nd ? dd[0] : 0); card_list(); } }
#endif
            char back[24]; strcpy(back, cur->name); Pose old = g_e.pl;
            engine_goto_room(t->name, true, (fx)((tx - t->ox) * 4096), g_e.pl.y + (fx)(oy * 4096), (fx)((tz - t->oz) * 4096), a);
            fx fy2, wantY = old.y + (fx)(oy * 4096);
            if (!walk_floor(g_e.pl.x, g_e.pl.z, wantY + FX(1), &fy2) || fy2 < wantY - FX(2)) {   // no floor under James there: go back
                s_badTile[i] = s_tileNow + 40;
                engine_goto_room(back, true, old.x, old.y, old.z, old.angle);
            }
            cool = 6;
            return;
    }
    if (!big_ram()) cool = 3;                              // nobody: on a DS the question costs a look at the card, not at every step
}

#ifdef HDK_EVLOG
// tests: into this piece of a street, at a place where he can cross over from a neighbour
void road_go(const char *name) {
    int c = -1; for (int i = 0; i < s_ntiles; i++) if (!strcmp(s_tiles[i].name, name)) c = i;
    if (c < 0) return;
    Tile *t = &s_tiles[c]; float w = t->x1 - t->x0, h = t->z1 - t->z0; int n = (int)(2 * (w + h));
    for (float in = 0.5f; in < 3; in += 1) for (int k = 0; k < n; k++) {
        float q = k; float x = q < w ? t->x0 + q : q < w + h ? t->x1 - in : q < 2 * w + h ? t->x1 - (q - w - h) : t->x0 + in, z = q < w ? t->z0 + in : q < w + h ? t->z0 + q - w : q < 2 * w + h ? t->z1 - in : t->z1 - (q - 2 * w - h);
        for (float y = t->oy + 8; y > t->oy - 8; y -= 1) if (col_peek(name, x, y, z)) {
            for (int i = 0; i < s_ntiles; i++) { Tile *o = &s_tiles[i]; if (o == t || o->group != t->group || strncmp(o->name, name, 2) || x < o->x0 || x > o->x1 || z < o->z0 || z > o->z1 || !col_peek(o->name, x, y, z)) continue;
                float cx = (t->x0 + t->x1) / 2 - x, cz = (t->z0 + t->z1) / 2 - z; engine_goto_room(name, true, (fx)((x - t->ox) * 4096), (fx)((y - t->oy) * 4096), (fx)((z - t->oz) * 4096), (int)(atan2f(cx, -cz) * 32768 / 6.2831853f) & 32767); return; }
            break;
        }
    }
    engine_goto_room(name, false, 0, 0, 0, 0);
}
#endif
// DSi: the pieces of the outside world around James are read before he needs them, nearest first, one block a picture
static float tile_dist(const Tile *t, float wx, float wz) { float dx = wx < t->x0 ? t->x0 - wx : wx > t->x1 ? wx - t->x1 : 0, dz = wz < t->z0 ? t->z0 - wz : wz > t->z1 ? wz - t->z1 : 0; return dx > dz ? dx : dz; }
static float way_dist(const Tile *t, float wx, float wz, float a) { return tile_dist(t, wx + sinf(a) * 3, wz - cosf(a) * 3) + tile_dist(t, wx + sinf(a), wz - cosf(a)) * 0.5f; }
typedef struct { char name[12]; float d; } Wish; static Wish s_wish[6]; static int s_nwish;
static void wish(const char *name, float d) {                        // sorted by distance, every room once
    for (int i = 0; i < s_nwish; i++) if (!strcmp(s_wish[i].name, name)) { if (s_wish[i].d <= d) return; for (s_nwish--; i < s_nwish; i++) s_wish[i] = s_wish[i + 1]; break; }
    int at = s_nwish; if (at == 6) { if (s_wish[5].d <= d) return; at = 5; } else s_nwish++;
    while (at > 0 && s_wish[at - 1].d > d) { s_wish[at] = s_wish[at - 1]; at--; }
    snprintf(s_wish[at].name, sizeof s_wish[at].name, "%s", name); s_wish[at].d = d;
}
static void tile_wishes(const Tile *cur, float wx, float wz) {       // the piece he walks towards, and the one he gets if he turns
    float a = g_e.pl.angle * 6.2831853f / 32768.0f; const Tile *ahead = NULL; bool wall = false;
#ifdef HDK_GAME
    // straight on: where will this piece end, and which one takes over there (the rules of tiles_update)?
    float open = col_ray_fx(g_e.pl.x, g_e.pl.y, g_e.pl.z, g_e.pl.x + (fx)(sinf(a) * 13 * 4096), g_e.pl.z - (fx)(cosf(a) * 13 * 4096), 300, 900) * 13; if (open < 12.9f) wall = true;      // how far he can go straight on
    fx gy = g_e.pl.y;                                      // the ground under the line, so that a slope does not look like a missing floor
    for (int k = 1; k <= 38; k++) {                       // 20 cm steps close to him (gaps in the ground can be that narrow), 50 cm farther on
        float r = k <= 20 ? k * 0.2f : 4 + (k - 20) * 0.5f; if (r > open + 0.6f) break; float x = wx + sinf(a) * r, z = wz - cosf(a) * r, y = cur->oy + gy / 4096.0f; fx fy;
        bool outside = x < cur->x0 - 1 || x > cur->x1 + 1 || z < cur->z0 - 1 || z > cur->z1 + 1;
        if (!outside && walk_floor((fx)((x - cur->ox) * 4096), (fx)((z - cur->oz) * 4096), gy + FX(1), &fy)) { gy = fy; continue; }
        int i = outside ? -1 : piece_for(cur, x - sinf(a), y, z + cosf(a), true); if (i < 0) i = piece_for(cur, x, y, z, false);
        if (i >= 0 && leads_nowhere(cur->name, s_tiles[i].name, wx, sinf(a))) break;
        if (i >= 0) { ahead = &s_tiles[i]; wish(ahead->name, r * 0.25f); } break;      // (it is the likeliest: neighbours that merely lie beside him must not push it out)
    }
#endif
    const Tile *b[2] = { NULL, NULL }; float bd[2] = { 25, 25 };      // the two nearest on his way
    for (int i = 0; i < s_ntiles; i++) {
        const Tile *t = &s_tiles[i]; if (leads_nowhere(cur->name, t->name, wx, sinf(a))) continue; if (t == cur || t == ahead || t->group != cur->group || strncmp(t->name, cur->name, 2)) continue;
        float d = way_dist(t, wx, wz, a); if (d < bd[0]) { b[1] = b[0]; bd[1] = bd[0]; b[0] = t; bd[0] = d; } else if (d < bd[1]) { b[1] = t; bd[1] = d; }
    }
    for (int k = 0; k < 2; k++) if (b[k]) wish(b[k]->name, bd[k] + (ahead ? 4 : wall ? 8 : 0));
}
#ifdef HDK_GAME
int game_doors_near(char (*out)[8], float *metres, int max);
#endif
extern int g_workFree;
static int s_work = 400, s_aheadUsed;                             // lines the last picture took without the work below, and what the work took (263 a refresh)
static int line_now(void) { int a = g_vbl, b = vline(); if (a != g_vbl) { a = g_vbl; b = 0; } return a * 263 + b; }
// A DS prepares one room: the exit he stands at, else the piece of the street that begins where this one ends in his direction, else the one nearest to his way. Boxes only,
// no look at the card. A new wish must stay for a second before it replaces what is there.
void ds_want(const char *name); const char *ds_name(void);
typedef struct { s16 x, z; s8 dx, dz; u16 to; } Next; static Next s_next[320]; static int s_nnext;      // rooms/next.bin (tools/mknext.py): where the pieces of a street hand over
static void next_read(int tile) {
    static int now = -1; if (tile == now) return;
    static u32 *idx; static bool tried; now = tile; s_nnext = 0; FILE *f = tried && !idx ? NULL : (fopen)("nitro:/rooms/next.bin", "rb"); if (!f) { tried = true; return; }
    if (!tried) { tried = true; u32 h[2]; if (fread(h, 4, 2, f) == 2 && h[0] == 0x31584e48 && (idx = malloc(h[1] * 8))) for (u32 i = 0; i < h[1]; i++) { u32 q[4]; if (fread(q, 4, 4, f) != 4 || i >= (u32)s_ntiles) { idx[2 * i + 1] = 0; continue; } idx[2 * i] = q[2]; idx[2 * i + 1] = q[3]; } }
    if (idx) { fseek(f, idx[2 * tile], SEEK_SET); int n = idx[2 * tile + 1]; s_nnext = fread(s_next, sizeof(Next), n > 320 ? 320 : n, f); }
    fclose(f);
}
static void ds_ahead(void) {
    static int tick, same; static char last[12]; if ((++tick & 7) || g_demoOn) return;
    char w[12] = ""; float best = 25;
    const Tile *cur = s_ntiles ? tile_of(s_rooms[s_cur]) : NULL; float a = g_e.pl.angle * 6.2831853f / 32768.0f;
    if (cur && cur->group >= 0) {
        float wx = cur->ox + g_e.pl.x / 4096.0f, wz = cur->oz + g_e.pl.z / 4096.0f; int X = wx * 256, Z = wz * 256, sx = sinf(a) * 256, sz = -cosf(a) * 256, bi = -1, bd = 25 * 256;      // 1/256 m: up to 300 places
        next_read(cur - s_tiles);
        for (int i = 0; i < s_nnext; i++) {              // the way there: straight on counts less than turning round, and walking off through it less than along it
            const Next *q = &s_next[i]; if (q->to >= s_ntiles) continue;
            int x = q->x * 128 - X, z = q->z * 128 - Z; if (abs(x) > 8192 || abs(z) > 8192) continue;
            int d = sqrt32(x * x + z * z), al = (x * sx + z * sz) >> 8, e = (q->dx * sx + q->dz * sz) / 100; d = (d * 410 - al * 154) / 256 + 512 - 2 * e; if (e < 40) d += 6 * 256; if (d < bd && !leads_nowhere(cur->name, s_tiles[q->to].name, wx, sx / 256.0f)) bd = d, bi = q->to;
        }
        if (bi >= 0) best = bd / 256.0f, snprintf(w, sizeof w, "%s", s_tiles[bi].name);
    }
#ifdef HDK_GAME
    { char to[4][8]; float d[4]; int n = game_doors_near(to, d, 4), k = 0; for (int i = 1; i < n; i++) if (d[i] < d[k]) k = i; if (n && (!w[0] || d[k] < 2.5f || d[k] < best * .5f)) snprintf(w, sizeof w, "%s", to[k]); }
#endif
    if (!w[0] || !room_exists(w)) return;
    same = strcmp(w, last) ? 0 : same + 1; snprintf(last, sizeof last, "%s", w);
    const char *h = ds_name(); if (!h || (strcmp(h, w) && same >= 2)) ds_want(w);
}
static void tiles_ahead(void) {
    static int tick, wait, alt; int *cost = s_stepCost;           // the dearest step of late, for the card and for unpacking
    s_aheadUsed = 0; int room = g_loadStay ? 500 : VBL_PER_FRAME * 263 - s_work - 140, t0 = line_now();      // this work must not be seen: only what the picture has left over
    for (int n = 0; n < 24; n++) {
        bool ready = room_ready_busy(), card = card_busy(); if (!ready && !card) break;
        int k = ready && (!card || (alt++ & 1)) ? room_ready_kind() : 5; if (s_aheadUsed + cost[k] > room && !(n == 0 && ++wait >= 10)) { if (cost[k] > 90) cost[k] -= cost[k] >> 5; break; }
        int a = line_now(); wait = 0; CHK(29); if (k < 5) room_ready_step(); else card_ahead_step(); CHK(30 + k); int b = line_now(); if (b - a > cost[k]) cost[k] = b - a; else cost[k] -= (cost[k] - (b - a)) >> 6; s_aheadUsed = b - t0;
    }
    if (!big_ram()) { ds_ahead(); return; }
    if (++tick & 3) return;
    s_nwish = 0;
#ifdef HDK_GAME
    { char to[6][8]; float d[6]; int n = game_doors_near(to, d, 6); 
      static char ln[8]; static float ld, best; static bool up;     // walking up to it (or close already); over when he is 60 cm farther away again
      bool same = n && !strcmp(ln, to[0]); if (!same || d[0] >= 3) up = false; if (!same) best = 99;
      if (n && d[0] < 3) { if (d[0] < 1.5f || (same && d[0] < ld - 0.02f)) up = true; if (d[0] < best) best = d[0]; if (d[0] > best + 0.6f) { up = false; best = d[0]; } }
      if (n) { memcpy(ln, to[0], 8); ld = d[0]; }
      snprintf(s_gate, sizeof s_gate, "%s", up ? to[0] : ""); for (int i = 0; i < n; i++) wish(to[i], i == 0 && up ? -1 : d[i]); }      // an exit he walks up to comes before everything
#endif
    const Tile *cur = s_ntiles ? tile_of(s_rooms[s_cur]) : NULL; float wx = 0, wz = 0;
    if (cur) {
        const char *up = tile_stack(cur->name, cur->oy + g_e.pl.y / 4096.0f + 14); if (up) wish(up, 0);      // the roof above the last stairs is read while he climbs them
        wx = cur->ox + g_e.pl.x / 4096.0f; wz = cur->oz + g_e.pl.z / 4096.0f; if (cur->group >= 0) tile_wishes(cur, wx, wz);
    }
    const char *w[3]; int nw = 0; for (int i = 0; i < s_nwish && i < 3; i++) if (room_exists(s_wish[i].name)) { if (card_has(s_wish[i].name)) w[nw++] = s_wish[i].name; }
#ifdef HDK_EVLOG
    { static char was[12]; if (nw && strcmp(was, w[0])) { snprintf(was, sizeof was, "%s", w[0]); log_add("  first %s:", w[0]); for (int i = 0; i < s_nwish; i++) log_add(" %s %.1f%s", s_wish[i].name, (double)s_wish[i].d, card_has(s_wish[i].name) ? "" : "-"); log_add(" at %.1f %.1f gate %s\n", (double)wx, (double)wz, s_gate); } }
#endif
    if (nw) room_ready_want(w, nw);
    for (int i = 0; i < s_nwish; i++) if (room_exists(s_wish[i].name) && card_ahead(s_wish[i].name)) return;      // the card is busy: what he needs soonest comes first
    if (!cur || cur->group < 0) return;
    // the nearest pieces that fit into the memory for them, nearest first; those farther away never push them out
    static u8 idx[64], dst[64]; int n = 0; u32 sum = card_size(cur->name) + (256 << 10);
    for (int i = 0; i < s_ntiles && i < 256 && n < 64; i++) {
        const Tile *t = &s_tiles[i]; if (t == cur || t->group != cur->group || strncmp(t->name, cur->name, 2)) continue;
        float d = tile_dist(t, wx, wz); if (d < 60) { idx[n] = i; dst[n++] = d * 4; }
    }
    while (n) {
        int k = 0; for (int i = 1; i < n; i++) if (dst[i] < dst[k]) k = i;
        const char *nm = s_tiles[idx[k]].name; idx[k] = idx[--n]; dst[k] = dst[n];
        sum += card_size(nm); if (sum > card_room() || card_ahead(nm)) return;
    }
}
#ifdef HDK_EVLOG
int g_ldShow;
#endif
bool engine_goto_room(const char *name, bool hasPos, fx x, fx y, fx z, int angle) {
    for (int i = 0; i < s_nrooms; i++) {
        if (strcmp(s_rooms[i], name)) continue;
        g_streamLater = hasPos; enter_room(i); g_streamLater = false;
        if (hasPos) {
            g_e.pl.x = x; g_e.pl.z = z; g_e.pl.angle = angle;
#ifdef HDK_EVLOG
            extern void ld_mark(int); ld_mark(7);
#endif
            fx fy;
            g_e.pl.y = walk_floor(x, z, y + FX(1), &fy) || walk_floor(x, z, FX(500), &fy) ? fy : y;
            roadcam_reset();
            cams_update(true);
            { bool eye = g_e.mode == CAM_FLY || g_e.mode == CAM_ROOM; room_stream_view(eye ? g_e.ex : x, eye ? g_e.ez : z); }      // only what the first picture shows; the rest comes while he walks
#ifdef HDK_EVLOG
            ld_mark(8); g_ldShow = 1;
#endif
        }
        return true;
    }
    return false;
}

// The library builds the seek table of the ROM file with room for 255 pieces; a file of 500 MB on a well used card can have more, and a
// half-built table makes every read go wrong. Room for 8000 pieces (what is not needed is given back). Linked with --wrap.
int __real_fatInitLookupCache(int fd, uint32_t size); 
int __wrap_fatInitLookupCache(int fd, uint32_t size) { s_romFile = (u8 *)(fd & 0x0fffffff); return s_seekTab = __real_fatInitLookupCache(fd, size < 32000 ? 32000 : size); }
// One missed read of the SD card marks the file as broken for good (FIL.err, byte 17), and every nitro: file is a part of that one file.
// The mark is taken off before a new try. Returns the error that was there.
#ifdef HDK_FAILTEST
void card_error_fake(void) { if (s_romFile) s_romFile[17] = 1; }
#endif
int card_error_clear(void) { if (!s_romFile || s_seekTab) return 0; int e = s_romFile[17]; s_romFile[17] = 0; return e; }
void intro_cover(bool white), intro_play(void), intro_logo(void), intro_end(void), screens_on(void);      // kira/intro.c

// The pace. A picture that needs more than two refreshes would slow the whole game down (its clock counts pictures), and a rate that changes from
// picture to picture stutters. So: 30 a second; where more than a third of the pictures come late even with the smaller budget, a steady 20 with
// the clock to match, until the work fits into two refreshes again for four seconds. Reading rooms and streaming does not count.
#ifdef HDK_PACE30
int g_pace = 60 / HDK_FPS;
#else
int g_pace = HDK_FPS == 30 ? 3 : 60 / HDK_FPS;
#endif
int g_optFast;                   // options page: 30 pictures a second where the place allows it (a DSi holds it nearly everywhere)
extern int g_missed;
static void pace_update(int lines) {
    if (HDK_FPS != 30) return;
#ifndef HDK_PACE30
    static bool was; if (!g_optFast) { g_pace = 3; was = false; return; }
    if (!was) { was = true; g_pace = 2; }             // AKIRA 2026-12-24: 20 pictures a second, always; 30 only when chosen in the options
#endif
    static u32 loads; static int late, n, good, rest; if (loads != g_room.streamLoads) { loads = g_room.streamLoads; rest = 6; }
    if (rest) { rest--; return; }
    if (g_pace == 2) { n++; late += g_missed; if (n >= 48) { if (late > 16) { g_pace = 3; good = 0; } n = late = 0; } }
    else { if (lines < 440) { if (++good > 80) { g_pace = 2; n = late = 0; } } else if (good > 4) good -= 4; else good = 0; }
}

// ---- the lid. By default libnds puts the console to sleep out of an interrupt, wherever the program is: in the middle of a card read the flashcart
// (or the SD card) does not come back, and the game stands still (AKIRA's DS, 2026-12-26: "most of the times"). So that is switched off, and the game
// looks at the lid where it reads the keys: no card read is under way there. It then stands still, allows the sleep and waits. The ARM7, which sees the lid
// itself, still picks the moment: asking for the sleep from here (systemSleep) could come just after the lid was opened again, and then nothing woke it up.
// Every loop of the game calls scanKeys(), so this holds for menus and films too.
int g_sleeps;
void __real_scanKeys(void);
void __wrap_scanKeys(void) {
    static int shut, last = -1; __real_scanKeys();
#ifdef HDK_LIBLID                              // tests: as before, the library's own way
    return;
#endif
    if (!(keysHeld() & KEY_LID)) { shut = 0; return; }
    if (g_vbl == last) return;
    last = g_vbl; if (++shut < 3) return;
    shut = 0; if (++g_sleeps < 20) log_add("  lid closed in %s\n", g_room.name);
    while (DMA_CR(0) & DMA_BUSY || DMA_CR(3) & DMA_BUSY) {}
    enableSleep();
    do { swiWaitForVBlank(); __real_scanKeys(); } while (keysHeld() & KEY_LID);
    disableSleep();
}

int main(int argc, char **argv) {
    intro_cover(true); BG_PALETTE[0] = 0; BG_PALETTE_SUB[0] = 0;          // black, never the loader's white
    defaultExceptionHandler();                         // a crash shows its registers instead of a dead screen
    irqSet(IRQ_VBLANK, on_vblank);
    irqEnable(IRQ_VBLANK);
#ifndef HDK_LIBLID
    disableSleep();
#endif
#ifdef HDK_SAMPLE
    timerStart(1, ClockDivider_1024, TIMER_FREQ_1024(2047), on_sample);
#endif
    if (isDSiMode()) setCpuClock(true);                // the processor of a DSi runs at twice the speed of a DS
    { void room_arena(void); room_arena(); }
    ui_init();
    render_init(); { extern void shadow_init(void); shadow_init(); } actor_seats_init();
    g_e.fog = true; g_e.cull = true; g_e.light = false; g_e.stats = true;
    if (!nitroFSInit(NULL)) {
        screens_on();
        printf("\x1b[2;0HThe game file cannot be read.\nSD card table: %d, DSi mode: %d\nStart it from TWiLight Menu++.\n", s_seekTab, isDSiMode());
        while (1) swiWaitForVBlank();
    }
    card_init(); intro_play();
    ui_load_map();
    tiles_load();
    read_room_list();
#ifdef HDK_START_MODE
    g_e.mode = HDK_START_MODE;
#else
    g_e.mode = CAM_ROOM;
#endif
    s_roomPref = g_e.mode == CAM_ROOM;
    if (s_nrooms == 0) {
        still_drop(); screens_on(); printf("No rooms in nitro:/rooms/rooms.txt\n");
        while (1) swiWaitForVBlank();
    }
    audio_init();
    actor_load("player");              // optional nitro:/actor/player.hka (converter/hdkactor.py)
    intro_logo(); bool scripted = script_init(argc, argv);
#ifdef HDK_GAME
    game_init(); fogsheet_init(); loading_init();
#endif
    intro_end();
    if (scripted) { g_e.stats = false; g_e.debug = false; ui_set_debug(false); script_begin(); }
    else { ui_set_debug(true); enter_room(0); }
    screens_on();
    int fps = 0, fpsFrames = 0, fpsV = g_vbl, cpu = 0, frame = 0;
    while (1) {
        extern int g_missed; static volatile u32 g_frames; g_frames = g_frames + 1;      // (read by the tests)
        g_missed = (g_vbl - s_lastV) > VBL_PER_FRAME; pace_update(cpu);
        s_lastV = g_vbl;
        int v0 = g_vbl, l0 = vline();   // lines since vblank start
        render_begin(v0 * 263 + l0);
        scanKeys();
        int down = keysDown();
#ifdef HDK_GAME
        down = game_hud_tap(down);
#endif
        int btn = -1;
        int held = keysHeld();
        if (scripted && (down & (KEY_START | KEY_SELECT)) && (held & KEY_START) && (held & KEY_SELECT)) {
            ui_set_debug(!g_e.debug);                  // hidden engine menu: SELECT + START together
            down &= ~(KEY_START | KEY_SELECT);
        } else if (g_e.debug) {
            if (down & KEY_TOUCH) { touchPosition t; touchRead(&t); btn = ui_touch(t.px, t.py); }
            if ((down & KEY_START) || btn == BTN_MODE) {
                g_e.mode = (g_e.mode + 1) % CAM_COUNT;
                if (g_e.mode == CAM_ROOM && !g_room.h->road_count) g_e.mode = CAM_FLY;
                g_e.road = -1;
                s_roomPref = g_e.mode == CAM_ROOM;
                if (g_e.mode == CAM_FOLLOW) {   // drop the walker where the viewer camera is, if it can stand there
                    fx y;
                    if (walk_floor(g_e.fly.x, g_e.fly.z, g_e.fly.y, &y)) {
                        g_e.pl.x = g_e.fly.x; g_e.pl.z = g_e.fly.z; g_e.pl.y = y; g_e.pl.angle = g_e.fly.angle;
                    }
                }
                if (g_e.mode == CAM_FLY) { g_e.fly.x = g_e.ex; g_e.fly.y = g_e.ey; g_e.fly.z = g_e.ez; g_e.fly.angle = g_e.pl.angle; g_e.fly.pitch = -DEG(15); }
                cams_update(true);
            }
            if ((down & KEY_Y) || btn == BTN_LIGHT) g_e.light = !g_e.light;
            if ((down & KEY_SELECT) || btn == BTN_FOG) g_e.fog = !g_e.fog;
            if (btn == BTN_CULL) g_e.cull = !g_e.cull;
            if (btn == BTN_PREV) enter_room(s_cur - 1);
            if (btn == BTN_NEXT) enter_room(s_cur + 1);
        } else if (!g_scriptLock) {
#ifdef HDK_GAME
            if ((down & KEY_Y) && game_has_light()) g_e.light = !g_e.light; // Y: flashlight, once James has found it
#else
            if (down & KEY_Y) g_e.light = !g_e.light;                       // Y: flashlight
#endif
#ifdef HDK_GAME
            if ((down & KEY_X) && !game_open_items()) { g_e.items = !g_e.items; ui_game_refresh(); }
#else
            if (down & KEY_X) { g_e.items = !g_e.items; ui_game_refresh(); } // Triangle: map / items
#endif
        }
        prof(-1); script_update(down);
#ifdef HDK_GAME
        game_update(down, held);
#endif
        prof(0); if (!g_scriptLock && !g_demoOn) tiles_update(keysHeld());
        CHK(20); tiles_ahead(); CHK(21); if (!keysHeld()) log_idle();
        enemy_update(g_scriptLock || g_demoOn, down); CHK(22);
        audio_update();
        prof(1); cams_update(false); prof(2);
        {   // the pieces of a big room come from the card: around the walker, in a staged scene around its camera (all of them before its first picture)
            bool eye = g_demoOn || g_e.mode == CAM_FLY || g_e.mode == CAM_ROOM; static bool was; static fx ox, oz; int most = 2;
            if (g_demoOn) { most = !was ? 400 : abs(g_e.ex - ox) + abs(g_e.ez - oz) > FX(2) ? 12 : 3; ox = g_e.ex; oz = g_e.ez; }
            { static fx cx, cz; static int ctx, ctz; int tx = g_e.tx - g_e.ex, tz = g_e.tz - g_e.ez;      // the camera cut to another place or direction: what it sees now is needed now
              if (!g_demoOn && (abs(g_e.ex - cx) + abs(g_e.ez - cz) > FX(1.5) || ((long long)tx * ctx + (long long)tz * ctz) < 0)) room_stream_view(eye ? g_e.ex : g_e.pl.x, eye ? g_e.ez : g_e.pl.z);
              cx = g_e.ex; cz = g_e.ez; ctx = tx; ctz = tz; }
            room_stream_update(eye ? g_e.ex : g_e.pl.x, eye ? g_e.ez : g_e.pl.z, was && !g_demoOn ? 400 : g_loadStay ? 6 : most, g_demoOn || was ? 0 : g_loadStay ? 250 : g_workFree < 30 ? 30 : g_workFree > 120 ? 120 : g_workFree); was = g_demoOn;
        }
        prof(3); render_frame(); prof(8);
        cpu = (g_vbl - v0) * 263 + vline() - l0;
        s_work = cpu - s_aheadUsed; room_stat(s_work); { extern int g_workFree, g_vtSpent; int f = VBL_PER_FRAME * 263 - s_work + g_vtSpent - 130; g_workFree += f < g_workFree ? f - g_workFree : (f - g_workFree) / 4; static int pen; if (g_missed) pen = 40; else if (pen) pen--; if (pen && g_workFree > 60) g_workFree = 60; }      // a picture was late: two seconds with less light work
        if (++fpsFrames == 30) { fps = 30 * 60 / (g_vbl - fpsV > 0 ? g_vbl - fpsV : 1); fpsV = g_vbl; fpsFrames = 0; }
        if ((frame++ & 15) == 0) {
            char b[40];
            snprintf(b, sizeof b, "%2dfps %4dp %3dK %s", fps, g_rs.hwPolys, (int)(g_room.texBytes / 1024),
                     g_e.light ? "LIGHT" : "");
            ui_top(g_e.stats ? b : "");
        } else if (g_e.debug) {
            ui_bottom(fps, cpu, s_cur, s_nrooms);   // one group of lines per frame
        } else {
            ui_game_tick(frame);
        }
        prof(9); do swiWaitForVBlank(); while (g_vbl - v0 < VBL_PER_FRAME);
        actor_vblank(); CHK(10);
    }
}
