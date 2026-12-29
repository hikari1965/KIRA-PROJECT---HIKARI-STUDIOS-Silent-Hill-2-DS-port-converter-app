// The area maps: which one James owns and stands on, his place on it, the red marks. The rules (map_logic.h) are the open 3DS
// port's map.c (GPL-3.0-or-later); pictures and marks: nitro:/map/kNN.kmp (tools/mkmaps.py, from the user's own install).
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../source/hdk.h"
#include "events.h"
#include "prog.h"
#define N_MAPS 37
typedef struct { float x, y, z, yaw; } MapPlayer;
static MapPlayer s_pl; static int s_room, s_shown;
static bool F(int n) { return ev_flag(n); }
#include "map_logic.h"
int bgm_room_id(int glb, float x, float z);

static void rooms_load(void) {
    FILE *f = fopen("nitro:/map/map.dat", "rb"); if (!f) return;
    fseek(f, 8, SEEK_SET); fread(&s_nrooms, 4, 1, f); s_rooms = malloc(12 * s_nrooms); if (!s_rooms || fread(s_rooms, 12, s_nrooms, f) != (size_t)s_nrooms) s_nrooms = 0;
    fclose(f);
}
static int here_map(float x, float y, float z, float yaw) {          // map number, 0 = none owned
    if (!s_rooms) rooms_load();
    s_pl = (MapPlayer){ x, y, z, yaw }; s_room = bgm_room_id(ev_glb_crd(), x, z);
    int m = james_map(s_room, x, y, z); if (!available(m)) return 0;
    s_shown = m; return m;
}
static bool place(int *px, int *py, int w, int h) {                   // in a picture of that size
    float X, Y; if (!james_pos(&X, &Y)) return false;
    if (s_shown == 1 && !(s_room >= 1 && s_room <= 3) && !(s_room == 0x0e && F(381))) return false;
    *px = (int)((256 + X) * w / 512); *py = (int)((256 + Y) * h / 512); return *px >= 2 && *px < w - 2 && *py >= 2 && *py < h - 2;
}
// KMP2 (tools/mkmaps.py): the small map as 32x21 tiles of 4 bit with a colour row each, the large one as 768x576 bytes, marks as runs
#define Z_W 768
#define Z_H 576
#define SMALL (672 * 32)
static u8 *s_t; static int s_have = -1; static bool s_drawn; static int s_ox, s_oy;
static FILE *map_open(int m) { char p[40]; snprintf(p, sizeof p, "nitro:/map/k%02d.kmp", m); FILE *f = fopen(p, "rb"); char id[4]; if (f && (fread(id, 4, 1, f) != 1 || memcmp(id, "KMP2", 4))) { fclose(f); f = NULL; } return f; }
typedef struct { u16 x, y; u8 len, col; } Run;
static void marks(FILE *f, void (*run)(const Run *)) {               // the marks whose flags are set, from the file's place
    u16 n = 0, h[2]; static Run r[64]; fread(&n, 2, 1, f);
    while (n--) {
        if (fread(h, 2, 2, f) != 2) break;
        if (!F(h[0])) { fseek(f, h[1] * sizeof(Run), SEEK_CUR); continue; }
        for (int k = h[1]; k > 0;) { int c = k > 64 ? 64 : k; if (fread(r, sizeof(Run), c, f) != (size_t)c) return; k -= c; for (int i = 0; i < c; i++) run(&r[i]); }
    }
}
static void small_run(const Run *r) { for (int x = r->x; x < r->x + r->len && x < 256; x++) if (r->y < 168) { u8 *b = &s_t[((r->y >> 3) * 32 + (x >> 3)) * 32 + (r->y & 7) * 4 + ((x & 7) >> 1)]; *b = x & 1 ? (*b & 15) | (12 + r->col) << 4 : (*b & 0xf0) | (12 + r->col); } }
static void dot(int x, int y, int col) {                              // one pixel of the small map on the screen; col < 0: the map again
    if (x < 0 || y < 0 || x > 255 || y > 167) return;
    int at = ((y >> 3) * 32 + (x >> 3)) * 32 + (y & 7) * 4, sh = (x & 3) * 4; at += (x & 7) >> 2 << 1;
    if (col < 0) col = *(u16 *)(s_t + at) >> sh & 15;
    vu16 *v = ui_map_vram() + (at >> 1); *v = (*v & ~(15 << sh)) | col << sh;
}
// his arrow, turned as the 3DS port turns it; k 1 = the inside
static float arrow_turn(float yaw) {
    if (s_shown == 0x10 || s_room == 1 || s_room == 5) return yaw - 1.5708f; if (s_shown == 0x12 || s_shown == 0x13) return yaw + 1.5708f;
    return (s_room >= 9 && s_room <= 11) || s_room == 0x5c ? yaw - 3.1416f : yaw;
}
static void arrow(int px, int py, float a, float size, void (*pt)(int, int, int), bool clear) {
    float s = sinf(a), c = cosf(a); int r = (int)(size * 1.2f) + 1;
    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) {
        float u = fabsf(i * c + j * s), w = -i * s + j * c, half = (w + size) * .46f, e = size * .2f + .4f;      // a pointed triangle, tip forward
        if (clear) pt(px + i, py + j, -1); else if (w >= -size && w <= size * .75f && u <= half) pt(px + i, py + j, w <= size * .75f - e && u <= half - e ? 15 : 12);
    }
}
bool map_touch(float x, float y, float z, float yaw, bool fresh) {   // the small map on the touch screen; true = shown
    static int tick; int m = here_map(x, y, z, yaw); if (!m) { if (s_have > 0 || fresh) ui_map_show(NULL); s_have = 0; return false; }
    if (fresh || m != s_have) {
        FILE *f = map_open(m); if (!s_t) s_t = malloc(SMALL);
        static u8 row[672]; static u16 pal[256]; if (!f || !s_t) { if (f) fclose(f); s_have = 0; ui_map_show(NULL); return false; }
        fread(pal, 2, 256, f); fread(row, 1, 672, f); fread(s_t, 1, SMALL, f); fseek(f, 4, SEEK_CUR); marks(f, small_run); fclose(f);
        ui_map_show(NULL); for (int i = 16; i < 240; i++) BG_PALETTE_SUB[i] = pal[i];
        u16 *v = ui_map_vram(); for (int i = 0; i < SMALL / 2; i++) v[i] = ((u16 *)s_t)[i];
        s_have = m; s_drawn = false; ui_map_show(row); tick = 0;
    }
    if (++tick % 8 == 1) {
        int px, py; bool ok = place(&px, &py, 256, 168);
        if (s_drawn) arrow(s_ox, s_oy, 0, 6, dot, true);
        s_drawn = ok; if (ok) { arrow(px, py, arrow_turn(yaw), 6, dot, false); s_ox = px; s_oy = py; }
    }
    return true;
}
void map_forget(void) { s_have = -1; free(s_t); s_t = NULL; }

// ---- the reader: a third of the map at three times the size on the upper screen, the whole map with a frame round that part on the touch screen.
// The upper picture is written into bank D and shown straight from there, as the photo of a room change (room.c); its textures wait in main memory
static u8 *s_z; static u16 s_zp[256];
static void large_run(const Run *r) { if (r->y < Z_H && r->x + r->len <= Z_W) memset(s_z + r->y * Z_W + r->x, 236 + r->col, r->len); }
static void large_dot(int x, int y, int c) { if (c >= 0 && x >= 0 && y >= 0 && x < Z_W && y < Z_H) s_z[y * Z_W + x] = 224 + c; }
static void frame(int x, int y, int col) {                            // 86 x 56, two pixels wide
    for (int k = 0; k < 2; k++) { for (int i = k; i < 86 - k; i++) dot(x + i, y + k, col), dot(x + i, y + 55 - k, col); for (int j = k; j < 56 - k; j++) dot(x + k, y + j, col), dot(x + 85 - k, y + j, col); }
}
static void view(int x, int y) { u16 *v = (u16 *)VRAM_D; for (int j = 0; j < 192; j++) { const u8 *q = s_z + (y + j) * Z_W + x; for (int i = 0; i < 256; i++) *v++ = s_zp[q[i]]; } }
// a DS (4 MB) may not have 440 KB left: then the part in view comes from the file each time
static long s_at, s_mk; static int s_wx, s_wy; static FILE *s_zf;
static void win_run(const Run *r) { int y = r->y - s_wy; if (y < 0 || y > 191) return; for (int x = r->x - s_wx, e = x + r->len; x < e; x++) if (x >= 0 && x < 256) VRAM_D[y * 256 + x] = s_zp[236 + r->col]; }
static void win_dot(int x, int y, int c) { x -= s_wx; y -= s_wy; if (c >= 0 && x >= 0 && y >= 0 && x < 256 && y < 192) VRAM_D[y * 256 + x] = s_zp[224 + c]; }
static void view_file(int x, int y, int px, int py, float a, bool him) {
    static u8 row[Z_W]; s_wx = x; s_wy = y; fseek(s_zf, s_at + (long)y * Z_W, SEEK_SET);
    for (int j = 0; j < 192; j++) { if (fread(row, 1, Z_W, s_zf) != Z_W) break; u16 *v = VRAM_D + j * 256; for (int i = 0; i < 256; i++) v[i] = s_zp[row[x + i]]; if (!(j & 31)) audio_update(); }
    fseek(s_zf, s_mk, SEEK_SET); marks(s_zf, win_run); if (him) arrow(px, py, a, 15, win_dot, false);
}
bool map_big(float x, float y, float z, float yaw) {                 // until a button or a tap below the map; the small map is up already
    int m = here_map(x, y, z, yaw); if (!m || m != s_have || !s_t) return false;
    FILE *f = map_open(m); if (!f) return false;
    u16 *keep = malloc(256 * 192 * 2); s_z = malloc(Z_W * Z_H);
    if (!keep || !s_z) { free(keep); free(s_z); room_ready_drop(); keep = mem_need(4, 256 * 192 * 2); s_z = mem_need(4, Z_W * Z_H); }
#ifdef HDK_LEANMAP
    free(s_z); s_z = NULL;
#endif
    if (!keep) { free(keep); free(s_z); s_z = NULL; fclose(f); return false; }
    u32 n = 0; fseek(f, 4 + 512 + 672 + SMALL, SEEK_SET); fread(&n, 4, 1, f); fseek(f, n, SEEK_CUR);
    fread(s_zp, 2, 256, f); for (int i = 0; i < 256; i++) s_zp[i] |= 0x8000;
    s_at = ftell(f); s_mk = s_at + (long)Z_W * Z_H; s_zf = f;
    if (s_z) for (int j = 0; j < Z_H; j += 48) { fread(s_z + j * Z_W, Z_W, 48, f); audio_update(); }
    if (s_z) { marks(f, large_run); fclose(f); }
    int cx = Z_W / 2, cy = Z_H / 2, px, py; bool him = place(&px, &py, Z_W, Z_H); if (him) { if (s_z) arrow(px, py, arrow_turn(yaw), 15, large_dot, false); cx = px; cy = py; }
    still_drop(); while (GFX_BUSY) ; swiWaitForVBlank();
    u32 cnt = REG_DISPCNT; vramSetBankD(VRAM_D_LCD); for (int i = 0; i < 256 * 192; i++) keep[i] = VRAM_D[i];
    int vx = -1, vy = -1, fx = 0, fy = 0; bool on = true;
    while (on) {
        scanKeys(); int k = keysDown(), h = keysHeld();
        if (h & KEY_TOUCH) { touchPosition t; touchRead(&t); if (t.py < 168) { cx = t.px * 3; cy = t.py * Z_H / 168; } else if (k & KEY_TOUCH) on = false; }
        int st = s_z ? 6 : 24; if (h & KEY_LEFT) cx -= st; if (h & KEY_RIGHT) cx += st; if (h & KEY_UP) cy -= st; if (h & KEY_DOWN) cy += st;
        if (k & (KEY_A | KEY_B | KEY_X | KEY_START)) on = false;
        cx = cx < 128 ? 128 : cx > Z_W - 128 ? Z_W - 128 : cx; cy = cy < 96 ? 96 : cy > Z_H - 96 ? Z_H - 96 : cy;
        int nx = cx - 128, ny = cy - 96;
        if (nx != vx || ny != vy) {
            if (s_z) view(nx, ny); else view_file(nx, ny, px, py, arrow_turn(yaw), him); if (vx < 0) REG_DISPCNT = (cnt & ~(3u << 16 | 3u << 18)) | 2u << 16 | 3u << 18; else frame(fx, fy, -1);
            vx = nx; vy = ny; fx = nx / 3; fy = ny * 168 / Z_H; if (s_drawn) arrow(s_ox, s_oy, arrow_turn(yaw), 6, dot, false); frame(fx, fy, 14);
        }
        audio_update(); swiWaitForVBlank();
    }
    for (int i = 0; i < 256 * 192; i++) VRAM_D[i] = keep[i];
    swiWaitForVBlank(); vramSetBankD(VRAM_D_TEXTURE); REG_DISPCNT = cnt; if (!s_z) fclose(f); free(keep); free(s_z); s_z = NULL; return true;
}
