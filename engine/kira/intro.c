// The start of the game: HIKARI's sun and lettering ("HIKARI STUDIOS PRESENTS", black on white), the publisher's logo, then black until the main
// menu is drawn. Everything the game has to read is read while a finished picture stands; nothing of it is seen. Pictures: tools/mkintro.py.
// The frames go into bank D as a bitmap shown directly (like the photo of a room change), so the 3D screen and its text stay untouched. GPL-3.0-or-later.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdk.h"

extern volatile int g_vbl; void still_begin(void); void still_end(void);
#define DARK(n)  ((2 << 14) | (n))
#define LIGHT(n) ((1 << 14) | (n))
static bool s_cover, s_on, s_skip; static u8 *s_film; static int s_t0, s_shown;

static u8 *film_load(const char *p) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); u8 *b = malloc(n);
    if (b && (fread(b, 1, n, f) != (size_t)n || memcmp(b, "HIN1", 4))) { free(b); b = NULL; }
    fclose(f); return b;
}
static void film_show(const u8 *b, int i) {
    const u32 *off = (const u32 *)(b + 8); const u8 *p = b + off[i], *e = b + off[i + 1]; const u16 *pal = (const u16 *)p; p += 32;
    u16 *d = VRAM_D, *end = d + 256 * 192;
    while (p < e && d < end) {
        int c = *p >> 4, n = *p & 15; p++; if (n == 15) n = 15 + *p++; else if (!n) { if (p + 2 > e) break; n = p[0] | p[1] << 8; p += 2; if (!n) break; }
        if (n > end - d) n = end - d;
        u16 v = pal[c]; if (((u32)d & 2) && n) { *d++ = v; n--; }
        u32 w = v | (u32)v << 16, *q = (u32 *)d; int k = n >> 1; d += n; while (k >= 4) { q[0] = q[1] = q[2] = q[3] = w; q += 4; k -= 4; } while (k--) *q++ = w; if (n & 1) d[-1] = v;
    }
}
// Only a new press of A, B or START skips. The button that started the game in the flashcart's menu is often still down here, and the first look at the
// keys counts it as a press: on AKIRA's R4 the sun was skipped (2026-12-26). The touch screen of an old DS may report touches nobody made: not used.
static int s_key, s_keyAt = -1;          // for the log: which key skipped, at which picture
static bool key(void) {
    static int free_; scanKeys(); int k = KEY_A | KEY_B | KEY_START;
    if (free_ < 6) { free_ = keysHeld() & k ? 0 : free_ + 1; return s_skip; }        // first all of them up for a tenth of a second
    if (keysDown() & k) { s_skip = true; if (!s_key) s_key = keysDown() & k; } return s_skip;
}
static void fade(int a, int b, int frames, bool sub) {               // darkness 0..16
    for (int i = 1; i <= frames; i++) { int v = DARK(a + (b - a) * i / frames); swiWaitForVBlank(); REG_MASTER_BRIGHT = v; if (sub) REG_MASTER_BRIGHT_SUB = v; if (key()) i += 3; }
    REG_MASTER_BRIGHT = DARK(b); if (sub) REG_MASTER_BRIGHT_SUB = DARK(b);
}
static bool hold(int t0, int frames) { while (g_vbl - t0 < frames && !key()) swiWaitForVBlank(); return s_skip; }

void intro_cover(bool white) { s_cover = true; REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = white ? LIGHT(16) : DARK(16); }      // first thing of all: nothing of the start is seen
void screens_on(void) { if (!s_cover) return; s_cover = false; swiWaitForVBlank(); REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 0; }     // the first picture of the menu (or of the game) stands
// 1: the sun and the words; returns with the phrase standing, for the reading
void intro_play(void) {
#ifndef HDK_NOINTRO
    s_film = film_load("nitro:/pic/intro.hin");
#endif
    if (!s_film) { intro_cover(false); return; }
    still_begin(); s_on = true; int n = *(u16 *)(s_film + 4), fps = *(u16 *)(s_film + 6), last = 0; film_show(s_film, 0); swiWaitForVBlank(); REG_MASTER_BRIGHT = 0; s_t0 = g_vbl;
    while (last < n - 1 && !key()) {
        int i = (g_vbl - s_t0) * fps / 60; if (i > last + 1) { i = last + 1; s_t0 = g_vbl - i * 60 / fps; }      // late: the rest moves back, no picture is left out
        if (i == last) { swiWaitForVBlank(); continue; }
        swiWaitForVBlank(); film_show(s_film, i); last = i;
    }
    s_keyAt = last; if (last < n - 1) film_show(s_film, n - 1);
    free(s_film); s_film = NULL; s_shown = g_vbl;
}
// 2: the logo; the phrase has stood at least a second and a half. Returns with the logo standing
void intro_logo(void) {
    if (!s_on) return;
    s_skip = false; hold(s_shown, 100); int sb = REG_MASTER_BRIGHT_SUB; (void)sb;
    for (int i = 1; i <= 24; i++) { swiWaitForVBlank(); REG_MASTER_BRIGHT = DARK(i * 16 / 24); REG_MASTER_BRIGHT_SUB = i < 12 ? LIGHT(16) : DARK(16); }
    s_skip = false; u8 *l = film_load("nitro:/pic/logo.hin"); if (!l) return;
    film_show(l, 0); free(l); s_t0 = g_vbl; fade(16, 0, 60, false); s_shown = g_vbl;
}
// 3: out again (the original: on screen until two seconds after its start, then a second of fading), black until screens_on
void intro_end(void) {
    if (s_keyAt >= 0) log_add("  intro: %d pictures of the sun shown, skipped by key %x\n", s_keyAt + 1, s_key);
    if (s_on) { hold(s_shown, 75); fade(0, 16, 60, false); still_end(); s_on = false; }
    intro_cover(false);
}
