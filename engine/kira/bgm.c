// Music: the page (= music file) comes from the 3DS port's own chooser (bgm_pick.h, sh23ds bgm.c); each page is one mono file
// nitro:/audio/mNN.hda with the usual layers mixed (tools/mksound.py music). GPL-3.0-or-later.
#include <stdio.h>
#include <string.h>
#include "hdk.h"
#include "events.h"
#include "prog.h"
typedef struct { u32 def, n_exact, n_block; const u16 *cells; } GlbRooms;
static GlbRooms s_glb[32]; static u32 s_nglb; static bool s_ok; static u8 *s_blob;
#include "bgm_pick.h"
static int s_page = -1, s_prog = -1, s_stage = -1; static bool s_reload = true;
bool audio_music(const char *name);
static void open_(void) {
    FILE *f = fopen("nitro:/sfx/bgm.bin", "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); s_blob = malloc(n); if (!s_blob || fread(s_blob, 1, n, f) != (size_t)n) { fclose(f); return; } fclose(f);
    u32 *h = (u32 *)s_blob; s_nglb = h[5]; u8 *p = s_blob + 24 + h[2] * 40 + h[3] * 8 + h[4] * 8;
    for (u32 i = 0; i < s_nglb && i < 32; i++) { u32 *g = (u32 *)p; s_glb[i].def = g[0]; s_glb[i].n_exact = g[1]; s_glb[i].n_block = g[2]; s_glb[i].cells = (const u16 *)(p + 12); p += 12 + 4 * (g[1] + g[2]); }
    u32 used = p - s_blob; u8 *q = realloc(s_blob, used); if (q != s_blob) { for (u32 i = 0; i < s_nglb && i < 32; i++) s_glb[i].cells = (const u16 *)((u8 *)s_glb[i].cells - s_blob + q); s_blob = q; }
    s_ok = true;
}
void bgm_set_page(int p) { s_prog = p; s_reload = true; }
bool bgm_page_pending(void) { return false; }
void bgm_set_music_box(bool on) { (void)on; }
void bgm_warped(void) { s_reload = true; }
static void set(int p) { if (p == s_page) return; s_page = p; char n[8]; snprintf(n, sizeof n, "m%02d", p); audio_music(p > 0 ? n : NULL); }
void bgm_tick(void) {
    static bool tried; if (!tried) { tried = true; open_(); }
    if (!game_on() || !s_ok) { if (!game_on()) { set(0); s_reload = true; } return; }
    int st = ev_stage(); if (st != s_stage) { s_stage = st; s_reload = true; }
    if (!s_reload) return;
    s_reload = false; float x = (tile_of(g_room.name)->ox + g_e.pl.x / 4096.0f) * 500, z = -(tile_of(g_room.name)->oz + g_e.pl.z / 4096.0f) * 500;
    int p = s_prog >= 0 ? s_prog : pick_page(st, bgm_room_id(ev_glb_crd(), x, z)); s_prog = -1; set(p);
}
