// The loading screen: steps walk off over a black screen, as in the original (its own boot print, laid out as the PS2 game does it: tools/mksteps.py).
// It is drawn on the text layer of the upper screen by the vertical blank alone, so it keeps walking while the card is read and the processor is busy.
// Where it stands: going into the town and out of it, into a building and out of it (AKIRA 2026-12-27). It stays until the place is complete: its pieces, the
// figures, the light, the room behind the next door. 5 seconds at least, 10 at most. A door inside a building shows it only when the way takes longer than a second.
#include <string.h>
#include "../source/hdk.h"
#include "game.h"
#define TILE0 256                                           // tiles 256.. and the map at 0x3000: free on the text layer (the font lies below, the fine letters above)
#define MAP ((vu16 *)0x06003000)
#define GAP 45                                              // vertical blanks from one step to the next
#define NEWEST 21                                           // brightness of a new print; one sixteenth goes with each step
extern volatile int g_vbl; int g_loadMin = 300, g_loadMax = 600;      // (the tests make it shorter)
static u8 *s_f; static int s_n; static struct { u8 walk, cells; const u16 *c; } s_p[16];
static volatile int s_on;                                   // 0 no, 1 armed: comes when it takes long, 2 on the screen
static volatile int s_t0; static int s_min, s_first, s_last; static u16 s_cnt, s_pal[8 * 16];
static u8 s_order[16]; static int s_nord;

void loading_init(void) {
    FILE *f = fopen("nitro:/ui/steps.bin", "rb"); if (!f) return; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    s_f = malloc(n); if (!s_f || (long)fread(s_f, 1, n, f) != n || memcmp(s_f, "HKS1", 4)) { free(s_f); s_f = NULL; fclose(f); return; } fclose(f);
    const u16 *h = (const u16 *)s_f; const u8 *p = s_f + 8 + h[2] * 32; s_n = h[3] > 16 ? 16 : h[3];
    for (int i = 0; i < s_n; i++) { s_p[i].walk = p[0]; s_p[i].cells = p[1]; s_p[i].c = (const u16 *)(p + 2); p += 2 + 4 * p[1]; }
}
static void show(void) {                                    // (in the vertical blank)
    const u16 *t = (const u16 *)(s_f + 8); vu16 *g = (vu16 *)0x06000000 + TILE0 * 16; for (int i = ((const u16 *)s_f)[2] * 16; i--;) *g++ = *t++;
    for (int i = 0; i < 768; i++) MAP[i] = 0; for (int i = 0; i < 128; i++) s_pal[i] = BG_PALETTE[32 + i];
    s_cnt = REG_BG1CNT; REG_BG1CNT = (s_cnt & 0xE0FF & ~0x3F) | BG_MAP_BASE(6); s_last = -1; s_t0 = g_vbl; s_on = 2;
}
void loading_vbl(void) {
    if (s_on == 1 && g_vbl - s_t0 >= 60) { if (REG_VCOUNT >= 192) show(); }
    if (s_on != 2) return;
    int t = g_vbl - s_t0, k = t / GAP;
    if (k > s_last) {                                       // the next print, with the palette of the one that has gone
        s_last = k; int b = k & 7; for (int i = 0; i < 768; i++) if (MAP[i] >> 12 == b + 2) MAP[i] = 0;
        int q = s_order[k % s_nord]; for (int i = 0; i < s_p[q].cells; i++) MAP[s_p[q].c[2 * i]] = (TILE0 + s_p[q].c[2 * i + 1]) | (b + 2) << 12;
    }
    for (int a = 0; a < 8 && a <= k; a++) {
        int b = (k - a) & 7, age = t - (k - a) * GAP, m = NEWEST * 16 - age * NEWEST * 2 / GAP; if (m < 0) m = 0;
        for (int i = 1; i < 15; i++) { int v = (m * i / 14 + 8) >> 4; BG_PALETTE[32 + b * 16 + i] = RGB15(v, v, v); }
    }
}
bool loading_on(void) { return s_on == 2; }
void loading_stop(void) {
    if (s_on == 2) { swiWaitForVBlank(); s_on = 0; REG_BG1CNT = s_cnt; for (int i = 0; i < 128; i++) BG_PALETTE[32 + i] = s_pal[i]; } else s_on = 0;
}
// long_: a place of its own. Otherwise it is only armed.
void loading_start(int least) {
    if (!s_f || s_on) return;
    s_first ^= 1; s_nord = 0; for (int w = 0; w < 2; w++) for (int i = 0; i < s_n; i++) if (s_p[i].walk == (s_first ? w : 1 - w)) s_order[s_nord++] = i;
    s_min = least; s_t0 = g_vbl; if (least) { s_t0 -= 60; s_on = 1; swiWaitForVBlank(); if (s_on == 1) { show(); } } else s_on = 1;
}
// after the room is in: true while the screen must still stand. all: nothing is left to load
bool loading_more(bool all) {
    if (s_on == 1) { s_on = 0; return false; }              // it was quick
    if (s_on != 2) return false;
    int t = g_vbl - s_t0, least = s_min ? s_min * g_loadMin / 300 : 90; return t < least || (!all && t < (s_min ? g_loadMax : 180));
}
// Is the way from one room to another one into another place? The number of vertical blanks for it, or 0.
int loading_way(const char *from, const char *to) {
    if (!from[0]) return 300;
    if (!strncmp(from, to, 2)) return 0;
    return !strncmp(to, "er", 2) ? 150 : 300;              // the small lavatories of the streets
}
