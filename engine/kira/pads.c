// HIKARI DEMAKE KIT engine, game layer - buttons on the touch screen for puzzles that are watched on the upper screen. GPL-3.0-or-later.
// The look (dark cell, thin edge, the pressed one on a red ground, only the moves that do something) follows the touch pads of the
// 3DS port sh23ds (touchui.c, GPL-3.0); drawn here in software into the 8-bit picture of the sub engine. Every button has three
// colours of its own, so lighting one writes three palette entries and no pixels.
#include "hdk.h"
#include "compat.h"
#include "prog_int.h"
#include <stdlib.h>
#include <string.h>
bool g_pads; static const Pad *s_p; static int s_n; static u32 s_lit;
u16 *pic_blank_low(void); void pic_hide(void); int ui_glyph(unsigned char c, const u8 **bmp, int *h); void game_pads(bool on);
#define COL(i) (32 + (i) * 4)                       // cell, edge, sign
static u8 *s_b;
static void dot(int x, int y, int c) { if ((unsigned)x < 256 && (unsigned)y < 192) s_b[y * 256 + x] = c; }
static void word(int cx, int cy, const char *t, int c) {
    const u8 *b; int h = 0, w = 0; for (const char *q = t; *q; q++) w += ui_glyph(*q, &b, &h);
    int x = cx - w / 2, y = cy - h / 2; for (; *t; t++) { int a = ui_glyph(*t, &b, &h); if (!a) continue; for (int j = 0; j < h; j++) for (int i = 0; i < a; i++) if (b[j * a + i] > 90) dot(x + i, y + j, c); x += a; }
}
static void shade(int i, bool on) {
    BG_PALETTE_SUB[COL(i)] = on ? RGB15(13, 2, 2) : RGB15(4, 4, 4); BG_PALETTE_SUB[COL(i) + 1] = on ? RGB15(28, 16, 13) : RGB15(13, 13, 12); BG_PALETTE_SUB[COL(i) + 2] = on ? RGB15(31, 30, 28) : RGB15(23, 22, 20);
}
void pads_open(const char *title, const Pad *pad, int n) {
    s_b = calloc(256, 192); if (!s_b) return;       // (the console's own buttons still work)
    game_pads(true); s_p = pad; s_n = n; s_lit = 0;
    for (int i = 0; i < n; i++) {
        const Pad *p = &pad[i]; int c = COL(i), cx = (p->x0 + p->x1) / 2, cy = (p->y0 + p->y1) / 2;
        for (int y = p->y0; y <= p->y1; y++) for (int x = p->x0; x <= p->x1; x++) {
            int ex = x - p->x0 < p->x1 - x ? x - p->x0 : p->x1 - x, ey = y - p->y0 < p->y1 - y ? y - p->y0 : p->y1 - y;
            if (ex + ey < 3) continue;
            dot(x, y, !ex || !ey || ex + ey == 3 ? c + 1 : c);
        }
        if (p->label) { word(cx, cy, p->label, c + 2); continue; }
        int dx = p->key & KEY_LEFT ? -1 : p->key & KEY_RIGHT ? 1 : 0, dy = p->key & KEY_UP ? -1 : p->key & KEY_DOWN ? 1 : 0;
        for (int k = -9; k <= 9; k++) for (int w = -(9 - k); w <= 9 - k; w++) dot(cx + dx * k + (dx ? 0 : w), cy + dy * k + (dy ? 0 : w), c + 2);      // a triangle, its point forward
    }
    if (title) word(128, 96, title, 1);
    u16 *v = pic_blank_low(); const u16 *q = (const u16 *)s_b; for (int i = 0; i < 128 * 192; i++) v[i] = q[i];
    free(s_b); s_b = NULL; swiWaitForVBlank(); BG_PALETTE_SUB[1] = RGB15(20, 19, 17); for (int i = 0; i < n; i++) shade(i, false);
    g_pads = true;
}
void pads_close(void) { if (!g_pads) return; g_pads = false; s_n = 0; pic_hide(); game_pads(false); }
static int under(void) {
    if (g_ptouch.x < 0) return -1;
    for (int i = 0; i < s_n; i++) if (g_ptouch.x >= s_p[i].x0 - 3 && g_ptouch.x <= s_p[i].x1 + 3 && g_ptouch.y >= s_p[i].y0 - 3 && g_ptouch.y <= s_p[i].y1 + 3) return i;
    return -1;
}
u32 pads_press(void) { int i = g_pads && g_ptouch.press ? under() : -1; return i < 0 ? 0 : s_p[i].key; }
void pads_light(u32 held) {
    if (!g_pads) return;
    int t = g_ptouch.held ? under() : -1; u32 lit = 0; for (int i = 0; i < s_n; i++) if (i == t || (s_p[i].key & held)) lit |= 1u << i;
    for (int i = 0; i < s_n; i++) if ((lit ^ s_lit) >> i & 1) shade(i, lit >> i & 1);
    s_lit = lit;
}
