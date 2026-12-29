// HIKARI DEMAKE KIT engine, game layer - the item screen. GPL-3.0-or-later.
// Touch screen: the game's own item pictures in a grid (nitro:/ui/items.bin, tools/mkitems.py from the user's install), the chosen name, health and
// buttons to tap. Top screen: the item's model turning over black, its text when examined (the way of the open 3DS port: itemview.c, inventory_draw).
#include "hdk.h"
#include "events.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// The plan is the PS2 game's own screen: Status (a small view of James, green when he is well, then clear, noisy, red), Equipment and Command on top, the items in a row with the
// chosen one in the blue double frame, and Memo, Map and Option below.
#define SHOW 5                                             // items in the row, the chosen one in the middle
#define ROWY 86
#define MIDX 104
#define SW 80
#define SH 46
int ui_glyph(unsigned char c, const u8 **bmp, int *h); bool view_grab(u8 *out, int w, int h);
int g_itemView; static int s_t0; extern volatile int g_vbl;                        // the item whose model turns on the top screen, 0 none
static u16 *s_v; static FILE *s_f; static u16 s_map[96]; static int s_w, s_h, s_n; static u8 *s_pic; static struct { int item, used; } s_c[8]; static int s_tick; static u8 *s_view; static bool s_story; static int s_mood = -1;
enum { BLACK, INK0, BLUE = 9, FRAME, YELLOW, RED, BLUE2, BLUE3, DARK, VIEW };       // colours 1..8: dark to cream (text); VIEW + 0..31: James's view

static void rect(int x, int y, int w, int h, int c) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) {
        u16 *p = &s_v[j * 128 + (i >> 1)];
        if (!(i & 1) && i + 1 < x + w) { *p = c | c << 8; i++; } else *p = i & 1 ? (*p & 0x00FF) | c << 8 : (*p & 0xFF00) | c;
    }
}
static void frame(int x, int y, int w, int h, int c) { rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c); }
static int width(const char *t) { int w = 0, h; const u8 *b; for (; *t && *t != '\n'; t++) w += ui_glyph(*t, &b, &h); return w; }
// one line; bg: the colour under it (the letters are smoothed over it only roughly); tint 0 = cream, else that colour
static void text(int x, int y, const char *t, int tint) {
    for (; *t && *t != '\n'; t++) {
        const u8 *b; int h, a = ui_glyph(*t, &b, &h); if (!a) continue;
        for (int j = 0; j < h; j++) for (int i = 0; i < a; i++) { int v = b[j * a + i], X = x + i, Y = y + j; if (v < 40 || X < 0 || X > 255 || Y > 191) continue; int c = tint && v > 110 ? tint : 1 + v * 7 / 255; u16 *p = &s_v[Y * 128 + (X >> 1)]; *p = X & 1 ? (*p & 0x00FF) | c << 8 : (*p & 0xFF00) | c; }
        x += a;
    }
}
static void centre(int x, int w, int y, const char *t, int tint) { int k = width(t); text(x + (w - k) / 2, y, t, tint); }

// a heading over a blue bar, as all six of that screen
static void bar(int x, int w, int y, const char *t) {
    static const u8 c[8] = { BLUE3, BLUE2, BLUE, FRAME, BLUE, BLUE2, BLUE3, BLACK };
    rect(x, y - 2, w, 20, BLACK); for (int i = 0; i < 7; i++) rect(x, y + 5 + i, w, 1, c[i]); centre(x, w, y, t, 0);
}
const char *g_itemNote[3];
bool items_open(bool story) {
    s_story = story; s_view = malloc(SW * SH); if (s_view && !view_grab(s_view, SW, SH)) { free(s_view); s_view = NULL; }
    if (s_view) {                                      // dark places: as much lighter as the brightest part allows, so James is seen
        int hist[32] = { 0 }, n = 0, top = 31; for (int i = 0; i < SW * SH; i++) hist[s_view[i] & 31]++;
        while (top > 1 && (n += hist[top]) < SW * SH / 40) top--;
        int g = 25 * 256 / top; if (g < 256) g = 256; if (g > 4 * 256) g = 4 * 256;
        for (int i = 0; i < SW * SH; i++) { int v = (s_view[i] & 31) * g >> 8; s_view[i] = v > 31 ? 31 : v; }
    }
    if (!s_f) {
        s_f = fopen("nitro:/ui/items.bin", "rb"); char m[4]; u16 h[4];
        if (!s_f || fread(m, 4, 1, s_f) != 1 || memcmp(m, "HKI1", 4) || fread(h, 8, 1, s_f) != 1) { if (s_f) fclose(s_f); s_f = NULL; free(s_view); s_view = NULL; return false; }
        s_w = h[0]; s_h = h[1]; s_n = h[2] > 96 ? 96 : h[2];
    }
    s_pic = mem_need(4, 8 * s_w * s_h); if (!s_pic) { free(s_view); s_view = NULL; return false; } memset(s_c, 0, sizeof s_c); s_mood = -1;
    static u16 pal[256]; fseek(s_f, 12, SEEK_SET); fread(pal, 2, 256, s_f); fread(s_map, 2, s_n, s_f);
    for (int i = 0; i < 8; i++) { int k = 5 + i * 26 / 7; pal[1 + i] = RGB15(k, k * 30 / 31, k * 29 / 31); }
    pal[0] = 0; pal[BLUE] = RGB15(3, 9, 26); pal[FRAME] = RGB15(9, 16, 31); pal[YELLOW] = RGB15(30, 26, 8); pal[RED] = RGB15(22, 3, 2); pal[BLUE2] = RGB15(1, 5, 17); pal[BLUE3] = RGB15(0, 2, 8); pal[DARK] = RGB15(13, 13, 13);
    videoSetModeSub(MODE_5_2D); vramSetBankH(VRAM_H_SUB_BG); vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    int bg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0); bgSetPriority(bg, 0); bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
    s_v = (u16 *)bgGetGfxPtr(bg); dmaFillHalfWords(0, s_v, 256 * 192); for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = pal[i] | 0x8000;
    bar(2, 82, 3, "Status"); bar(88, 80, 3, "Equipment"); if (story) bar(172, 82, 3, "Notes");
    if (story) bar(2, 82, 173, "Map"); bar(88, 80, 173, "Option"); bar(172, 82, 173, "Back");
    if (story) for (int i = 0; i < 3; i++) if (g_itemNote[i]) {
        char b[28]; snprintf(b, sizeof b, "%s", g_itemNote[i]); int k = strlen(b);
        if (width(b) > 80) { while (k > 1 && (width(b) > 80 - width("..") || b[k - 1] == ' ')) b[--k] = 0; strcpy(b + k, ".."); }      // too long: cut, with two dots
        text(174, 23 + 16 * i, b, 0);
    }      // the notes found last
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE); return true;
}
void stagemdl_view_end(void);
void items_close(void) { g_itemView = 0; stagemdl_view_end(); free(s_pic); free(s_view); s_pic = s_view = NULL; ui_dialog_clear(); ui_init(); }

// James's small view: its colours and its noise tell how he is (green, clear, a little noise, much noise, red, deep red)
void items_tick(int hp) {
    static int n; static u32 rnd = 1; int m = hp > 85 ? 0 : hp > 70 ? 1 : hp > 50 ? 2 : hp > 34 ? 3 : hp > 17 ? 4 : 5; if (!s_pic) return;
    if (m != s_mood) {
        static const u8 tint[6][3] = { { 20, 30, 20 }, { 30, 29, 26 }, { 30, 29, 26 }, { 28, 27, 25 }, { 31, 20, 18 }, { 31, 9, 7 } };
        for (int i = 0; i < 32; i++) { int k = i * 5 / 4 + 1; if (k > 31) k = 31; BG_PALETTE_SUB[VIEW + i] = 0x8000 | RGB15(k * tint[m][0] / 31, k * tint[m][1] / 31, k * tint[m][2] / 31); }
        if (!s_view) rect(3, 24, SW, SH, VIEW + 14);
    }
    if (m == s_mood && (m < 2 || !s_view || (++n & 3))) return;
    s_mood = m; if (!s_view) return; static const u8 noise[6] = { 0, 0, 18, 60, 50, 80 }; int q = noise[m];
    for (int y = 0; y < SH; y++) { u16 *o = &s_v[(y + 24) * 128 + 2]; const u8 *p = s_view + y * SW; for (int x = 0; x < SW; x += 2) { int a = p[x], b = p[x + 1]; if (q) { rnd = rnd * 1664525 + 1013904223; if ((rnd >> 24) < (u32)q) { a = rnd >> 16 & 31; b = rnd >> 11 & 31; } } *o++ = (VIEW + a) | (VIEW + b) << 8; } }
}
static const u8 *picture(int item) {                       // the eight used last stay in memory
    int q = item < s_n ? s_map[item] : 0xFFFF, k = 0; if (q == 0xFFFF) return NULL;
    for (int i = 0; i < 8; i++) { if (s_c[i].item == item) { s_c[i].used = ++s_tick; return s_pic + i * s_w * s_h; } if (s_c[i].used < s_c[k].used) k = i; }
    s_c[k].item = item; s_c[k].used = ++s_tick; fseek(s_f, 12 + 512 + 2 * s_n + (long)q * s_w * s_h, SEEK_SET); fread(s_pic + k * s_w * s_h, 1, s_w * s_h, s_f); return s_pic + k * s_w * s_h;
}
static void put(const u8 *p, int x, int y, int dim) {      // dim: every second pixel stays black
    if (p) for (int j = 0; j < s_h; j++) for (int i = 0; i < s_w; i++) { int c = p[j * s_w + i], X = x + i, Y = y + j; if (!c || (unsigned)X > 255 || (dim && ((X ^ Y) & 1))) continue; u16 *q = &s_v[Y * 128 + (X >> 1)]; *q = X & 1 ? (*q & 0x00FF) | c << 8 : (*q & 0xFF00) | c; }
}
static void arrow(int x, int d) { for (int i = 0; i < 9; i++) { rect(x + d * i, ROWY + 30 - i, 1, 2, INK0 + 6); rect(x + d * i, ROWY + 30 + i, 1, 2, INK0 + 6); } rect(x + d * 8, ROWY + 22, 1, 18, INK0 + 6); }
static bool shown(int o, int n) { int a = o < 0 ? -o : o; return !o || n > 2 * a || (o > 0 && n == 2 * o); }
#define KEYY 70
static int s_keyX;
void items_draw(const ItemRow *it, int n, int sel, int health, bool join, const char *use) {
    int held = 0; for (int i = 0; i < n; i++) if (it[i].held) held = it[i].id;
    rect(88, 23, 80, 49, BLACK); if (held) { const u8 *p = picture(held); if (p) for (int j = 0; j < 48; j++) for (int i = 0; i < 38; i++) { int c = p[(j * 5 >> 2) * s_w + (i * 5 >> 2)], X = 109 + i; if (c) { u16 *q = &s_v[(23 + j) * 128 + (X >> 1)]; *q = X & 1 ? (*q & 0x00FF) | c << 8 : (*q & 0xFF00) | c; } } }
    rect(0, ROWY - 2, 256, 66, BLACK);
    for (int o = -2; o <= 2 && n; o++) {
        if (!shown(o, n)) continue; const ItemRow *r = &it[(sel + o + n) % n]; int x = o < 0 ? MIDX - 6 + 50 * o : o ? MIDX + 4 + 50 * o : MIDX;
        put(picture(r->id), x, ROWY + 1, o == 2 || o == -2); if (r->mark && o) frame(x, ROWY, 48, 62, YELLOW);
        if (o) continue;
        int c = r->mark ? YELLOW : FRAME; frame(MIDX - 2, ROWY, 52, 62, c); rect(MIDX - 5, ROWY - 2, 28, 1, c); rect(MIDX - 5, ROWY - 2, 1, 28, c); rect(MIDX + 25, ROWY + 63, 28, 1, c); rect(MIDX + 52, ROWY + 36, 1, 28, c);
        if (r->count) { char b[8]; snprintf(b, sizeof b, "-%d-", r->count); int w = width(b); rect(MIDX + 47 - w, ROWY + 45, w + 2, 15, BLACK); text(MIDX + 48 - w, ROWY + 45, b, 0); }
    }
    if (n > 1) { arrow(MIDX - 18, 1); arrow(MIDX + 65, -1); }
    rect(0, 152, 256, 18, BLACK);
    if (!n) centre(0, 256, 153, "No items", 0); else { const char *nm = ev_item_name(it[sel].id); centre(0, 256, 153, nm ? nm : "?", it[sel].mark ? YELLOW : 0); }
    // what the buttons do, below James's picture (AKIRA 2026-12-27: no column of commands). R still examines.
    rect(0, KEYY, 256, 15, BLACK); bool m = n && it[sel].mark; s_keyX = 0;
    if (n) { const char *a = join && !m ? "Combine" : use, *y = m ? "Leave out" : join ? "Add" : "Combine"; text(3, KEYY, "A", FRAME); text(15, KEYY, a, 0); s_keyX = 15 + width(a) + 12; text(s_keyX, KEYY, "Y", FRAME); text(s_keyX + 12, KEYY, y, 0); }
    if (n && it[sel].id != g_itemView) { g_itemView = it[sel].id; s_t0 = g_vbl; }
    if (!n) g_itemView = 0;
    items_tick(health);
}
// a tap: the key it stands for; on a picture of the row *sel changes (a tap on the chosen one uses it)
int items_touch(int x, int y, int n, int *sel) {
    if (y >= 166) return x >= 170 ? KEY_B : x >= 85 ? ITEMS_OPTION : s_story ? ITEMS_MAP : 0;
    if (y < KEYY && x >= 170) return s_story ? ITEMS_MEMO : 0;      // Notes
    if (y >= KEYY - 1 && y < KEYY + 15 && n && x < s_keyX + 90) return x < s_keyX - 6 ? KEY_A : KEY_Y;
    if (y < ROWY - 2 || y > ROWY + 64 || !n) return 0;
    int o = x < 48 ? -2 : x < 98 ? -1 : x < 158 ? 0 : x < 208 ? 1 : 2; if (!o) return KEY_A;
    if (!shown(o, n)) return 0;
    *sel = (*sel + o + n) % n; return 0;
}
bool stagemdl_view(int item, int turn);
bool items_view_draw(void) {                          // the whole 3D picture while the screen is open (render.c)
    if (!s_pic) return false;
    glClearColor(0, 0, 0, 31); glDisable(GL_FOG); glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspectivef32(DEG(30), FX(256.0 / 192.0), FX(2.5), FX(9)); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    if (g_itemView) stagemdl_view(g_itemView, (g_vbl - s_t0) * 78);
    glFlush(GL_WBUFFERING); return true;
}
