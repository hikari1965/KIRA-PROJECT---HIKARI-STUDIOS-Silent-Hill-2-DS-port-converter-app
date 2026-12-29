// HIKARI DEMAKE KIT - room file loading (NitroFS), texture upload, unload.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include "hdk.h"

Room g_room;
// the last room load, for tests and for the message when one fails: free heap and largest free block before it, bytes asked for, why it stopped
RoomLoadInfo g_rl;
int card_error_clear(void);
int heap_raw(void) { struct mallinfo mi = mallinfo(); return (int)(getHeapLimit() - getHeapEnd()) + (int)mi.fordblks; }
static int s_dBytes;                                      // DS: what the prepared room (below) holds: anybody who needs it gets it
int heap_free(void) { return heap_raw() + s_dBytes; }
static bool ds_give(u32 n, void *who); static bool s_probe;      // s_probe: only measuring, nobody needs the memory
void *__real_malloc(size_t n), *__real_calloc(size_t n, size_t m), *__real_memalign(size_t a, size_t n);
void *__wrap_malloc(size_t n) { void *p; while (!(p = __real_malloc(n)) && n && ds_give(n, __builtin_return_address(0))) ; return p; }
void *__wrap_calloc(size_t n, size_t m) { void *p; while (!(p = __real_calloc(n, m)) && n && m && ds_give(n * m, __builtin_return_address(0))) ; return p; }
void *__wrap_memalign(size_t a, size_t n) { void *p; while (!(p = __real_memalign(a, n)) && n && ds_give(n, __builtin_return_address(0))) ; return p; }
int heap_block(void) { s_probe = true; int lo = 0, hi = 4096; while (hi - lo > 4) { int m = (lo + hi) / 2; void *p = malloc(m * 1024); if (p) { free(p); lo = m; } else hi = m; } s_probe = false; return lo * 1024; }
extern volatile int g_vbl;

// A DS (4 MB, not a DSi): the main block of the room always lies in one place, taken before anything else. From the heap it needs up to 883 KB in one piece, and after
// some hours of rooms, figures and sounds the free memory is in pieces: an original DS stopped at cb49, 2.7 MB free, the largest piece 592 KB (AKIRA, 2026-12-26).
bool big_ram(void);
#define ARENA (904 << 10)                                  // (the largest: ca11; a larger one would still go to the heap)
static u8 *s_arena; static bool s_arenaUsed;
void room_arena(void) { if (!big_ram()) s_arena = memalign(32, ARENA); }
static u8 *block_new(u32 n) { if (s_arena && !s_arenaUsed && n <= ARENA) { s_arenaUsed = true; return s_arena; } return malloc(n); }
static void block_free(void *p) { if (p && p == s_arena) s_arenaUsed = false; else free(p); }
// What the main block leaves free of that place takes the display lists of the room, the largest first: th05 has one of 163 KB, and after some hours no free piece
// of the heap was that large any more (story test, 2026-12-27). It also leaves the heap whole for the light, the figures and the next room.
static u32 s_arenaAt;
static void *list_new(const Room *r, u32 n) { if (s_arena && r->data == s_arena && s_arenaAt + n <= ARENA) { u8 *p = s_arena + s_arenaAt; s_arenaAt += (n + 31) & ~31; return p; } return memalign(32, (n + 31) & ~31); }
static void list_free(void *p) { if (!s_arena || (u8 *)p < s_arena || (u8 *)p >= s_arena + ARENA) free(p); }

// The free end of that place goes to a big monster (the last boss wants 133 KB in one piece, the heap of a long game does not always have it: he never came in 1 of 6
// story runs, 2026-12-28). It leaves with the room: enemy_arena_drop().
static u8 *s_tail;
void *arena_give(u32 n) {
    const Room *r = &g_room; if (!s_arena || !r->data || (u8 *)r->data != s_arena || s_tail) return NULL;
    n = (n + 31) & ~31; u32 at = r->split ? s_arenaAt : (r->resident + 31) & ~31; if (at + n > ARENA) return NULL;
    return s_tail = s_arena + ARENA - n;
}
bool arena_back(void *p) { if (!p || (u8 *)p != s_tail) return false; s_tail = NULL; return true; }      // false: it is from the heap
bool arena_has(const void *p) { return p && (const u8 *)p == s_tail; }

volatile int g_veil; bool g_still; int g_photo;       // the last change: 0 in the dark, -1 with the photo, else how many pictures were in bank D
 static u32 s_mainCnt; static struct { void *to; u8 *px; u32 n; } s_later[48]; static int s_nlater;
static int in_d(const Room *r) { int n = 0; for (int i = 0; i < r->ntex; i++) { glBindTexture(GL_TEXTURE_2D, r->texName[i]); u8 *p = glGetTexturePointer(r->texName[i]); int z = r->tex[i].w * r->tex[i].h; if (p && p + z / 4 > (u8 *)VRAM_D) n++; } glBindTexture(GL_TEXTURE_2D, 0); return n; }
// The 3D chip keeps drawing its last picture while the next room loads, with texture memory changing under it: rubbish on screen.
// So the last picture is photographed into bank D (display capture) and shown until the first picture of the new room is there: no flash between two pieces of a street.
// The street rooms and James therefore keep to banks A-C (texfit.py, 290 KB). Where the old room has pictures in bank D, or in a fade, the 3D layer goes off instead and the
// room's fog colour (black in a fade) stands in.
static void veil(void) {
    if (g_veil || !g_room.h) return;
    bool dark = false;
#ifdef HDK_GAME
    dark = game_fading() || loading_on();
#endif
    const HdkHeader *h = g_room.h; int nd = in_d(&g_room) + actor_in_d(); bool photo = !dark && !nd; g_photo = dark ? 0 : photo ? -1 : nd; swiWaitForVBlank();
    if (photo) {
        vramSetBankD(VRAM_D_LCD); REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_COMPOSITED) | DCAP_SIZE(DCAP_SIZE_256x192) | DCAP_BANK(DCAP_BANK_VRAM_D) | DCAP_A(16) | DCAP_B(0);
        swiWaitForVBlank(); for (int i = 0; i < 2 && (REG_DISPCAPCNT & DCAP_ENABLE); i++) swiWaitForVBlank();
        s_mainCnt = REG_DISPCNT; REG_DISPCNT = (s_mainCnt & ~(3u << 16 | 3u << 18)) | 2u << 16 | 3u << 18; g_still = true; g_veil = 1; return;
    }
    BG_PALETTE[0] = dark ? 0 : RGB15(h->fog[0], h->fog[1], h->fog[2]); REG_DISPCNT &= ~DISPLAY_BG0_ACTIVE; g_veil = 1;
}
// the pictures that waited go to their place in bank D
static void later_write(void) {
    if (s_nlater) { DC_FlushAll(); u32 cr = VRAM_CR; vramSetBankC(VRAM_C_LCD); vramSetBankD(VRAM_D_LCD); for (int i = 0; i < s_nlater; i++) dmaCopyWords(3, s_later[i].px, s_later[i].to, s_later[i].n); VRAM_CR = cr; }
    while (s_nlater) free(s_later[--s_nlater].px);
}
// The picture on the 3D screen as w x h grey values 0..31 (the small view of the item screen): a capture into bank D, whose pictures wait in RAM meanwhile. false: no memory
bool view_grab(u8 *out, int w, int h) {
    if (g_still || g_veil || heap_raw() < 200 << 10) return false;
    u32 *keep = in_d(&g_room) + actor_in_d() ? memalign(32, 96 << 10) : NULL; if (in_d(&g_room) + actor_in_d() && !keep) return false;
    swiWaitForVBlank(); u32 cr = VRAM_CR; vramSetBankD(VRAM_D_LCD); if (keep) { DC_FlushRange(keep, 96 << 10); dmaCopyWords(3, VRAM_D, keep, 96 << 10); DC_InvalidateRange(keep, 96 << 10); }
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_COMPOSITED) | DCAP_SIZE(DCAP_SIZE_256x192) | DCAP_BANK(DCAP_BANK_VRAM_D) | DCAP_A(16) | DCAP_B(0);
    swiWaitForVBlank(); for (int i = 0; i < 2 && (REG_DISPCAPCNT & DCAP_ENABLE); i++) swiWaitForVBlank();
    const vu16 *v = VRAM_D; int cx, cy, W = 132, H = W * h / w, sx = W * 256 / w, sy = H * 256 / h;       // the part round James
    if (!render_project(g_e.pl.x, g_e.pl.y + FX(1.15), g_e.pl.z, &cx, &cy)) cx = 128, cy = 96;
    cx -= W / 2; cy -= H / 2; if (cx < 0) cx = 0; if (cx > 254 - W) cx = 254 - W; if (cy < 0) cy = 0; if (cy > 190 - H) cy = 190 - H;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int c = v[(cy + (y * sy >> 8)) * 256 + cx + (x * sx >> 8)], c2 = v[(cy + 1 + (y * sy >> 8)) * 256 + cx + 1 + (x * sx >> 8)]; *out++ = ((c & 31) * 5 + (c >> 5 & 31) * 9 + (c >> 10 & 31) * 2 + (c2 & 31) * 5 + (c2 >> 5 & 31) * 9 + (c2 >> 10 & 31) * 2) >> 5; }
    if (keep) { DC_FlushRange(keep, 96 << 10); dmaCopyWords(3, keep, VRAM_D, 96 << 10); free(keep); } swiWaitForVBlank(); VRAM_CR = cr; return true;
}
// bank D as a bitmap on the 3D screen without a photo (intro.c), and the end of it
void still_begin(void) { swiWaitForVBlank(); vramSetBankD(VRAM_D_LCD); s_mainCnt = REG_DISPCNT; REG_DISPCNT = (s_mainCnt & ~(3u << 16 | 3u << 18)) | 2u << 16 | 3u << 18; g_still = true; g_veil = 1; }
void still_end(void) { if (!g_still) return; swiWaitForVBlank(); vramSetBankD(VRAM_D_LCD); later_write(); vramSetBankD(VRAM_D_TEXTURE); REG_DISPCNT = (REG_DISPCNT & ~(3u << 16 | 3u << 18)) | (s_mainCnt & (3u << 16 | 3u << 18)); g_still = false; g_veil = 0; }
// libnds_videoGL.c: a picture for bank D while the photo is shown from there waits. false: write it now
bool still_later(void *to, const void *px, u32 n) {
    if (!g_still || (u8 *)to + n <= (u8 *)VRAM_D) return false;
    u8 *c = s_nlater < 48 ? memalign(32, (n + 31) & ~31u) : NULL; if (!c) { g_still = false; g_veil = 0; later_write(); vramSetBankD(VRAM_D_TEXTURE); REG_DISPCNT = (REG_DISPCNT & ~(3u << 16 | 3u << 18)) | (s_mainCnt & (3u << 16 | 3u << 18)); return false; }      // no memory (a DS): the photo ends early, everything goes to its place now
    memcpy(c, px, n); DC_FlushRange(c, n); s_later[s_nlater].to = to; s_later[s_nlater].px = c; s_later[s_nlater++].n = n; return true;
}
// right after glFlush of the new room's first picture (render.c): from the next vertical blank on the chip draws it
#ifdef HDK_EVLOG
struct { char name[8]; int lines, kb, had, px; char want[8], from[8]; int x, z, a, step, fr, need; } g_ldh[64]; int g_ldhN; static int s_ldT, s_ldK, s_ldHad, s_ldPx; static bool s_ldOpen; static int now_l(void);      // tests: every change of room up to its first picture
#endif
void still_show(void) {
#ifdef HDK_EVLOG
    if (s_ldOpen && g_room.h) { s_ldOpen = false; int k = g_ldhN++ & 63; memcpy(g_ldh[k].name, g_room.name, 8); g_ldh[k].lines = now_l() - s_ldT; g_ldh[k].kb = g_card.kb - s_ldK; g_ldh[k].had = s_ldHad; g_ldh[k].px = s_ldPx; }
#endif
    if (!g_still || !g_room.h) return;
    swiWaitForVBlank(); vramSetBankD(VRAM_D_LCD);
    if (s_nlater) { u32 cr = VRAM_CR; vramSetBankC(VRAM_C_LCD); for (int i = 0; i < s_nlater; i++) dmaCopyWords(3, s_later[i].px, s_later[i].to, s_later[i].n); VRAM_CR = cr; }
    vramSetBankD(VRAM_D_TEXTURE); REG_DISPCNT = (REG_DISPCNT & ~(3u << 16 | 3u << 18)) | (s_mainCnt & (3u << 16 | 3u << 18)); BG_PALETTE[0] = 0; g_still = false; g_veil = 0;
    while (s_nlater) free(s_later[--s_nlater].px);
}
void still_drop(void) { if (g_still) still_show(); }          // a film or a picture comes instead of the new room's first picture
static struct { int c; u32 off, done; u8 *p; } s_cl = { -1, 0, 0, NULL };      // the piece that is coming in, a slice a picture
static void slice_end(void) { free(s_cl.p); s_cl.p = NULL; s_cl.c = -1; }
void room_unload(void) {
    if (!g_room.data) return;
    veil();
    glDeleteTextures(g_room.ntex, g_room.texName); actor_tex_drop();
#ifdef HDK_GAME
    stagemdl_unload(); fx_unload();
#endif
    { void enemy_arena_drop(void); enemy_arena_drop(); }
    slice_end();
    if (g_room.clist && g_room.streaming) {
        for (u32 c = 0; c < g_room.h->chunk_count; c++) free(g_room.clist[c]);
        if (g_room.fp) fclose(g_room.fp); else card_close();
    } else if (g_room.clist && g_room.split) for (u32 c = 0; c < g_room.h->chunk_count; c++) list_free(g_room.clist[c]);
    torch_free(-1);
    free(g_room.pack);
    free(g_room.clist); free(g_room.cfirst); free(g_room.cwords);
    block_free(g_room.data);
    free(g_room.litState);
    memset(&g_room, 0, sizeof g_room);
}

#define STREAM_THRESHOLD (640 * 1024)     // list bytes above this are streamed per chunk
#define STREAM_BUDGET    (1280 * 1024)    // most list bytes kept in RAM while streaming

static void chunk_free(int c) {
    if (g_room.streaming && g_room.clist[c]) {
        free(g_room.clist[c]);
        g_room.clist[c] = NULL; torch_free(c);
        g_room.streamBytes -= g_room.cwords[c] * 4;
        HdkChunk *ch = &g_room.chunk[c];
        for (int b = 0; b < ch->batch_count; b++) g_room.litState[ch->batch_first + b] = 0;
    }
}

// ---- packed rooms (tools/hdkz.c): LZ4 blocks, unpacked straight from the file with a small input buffer
// The bytes come from card.c, whole checked blocks at a time.
static const u8 *z_p, *z_e; static u32 z_off;
static bool z_more(void) { u32 n; z_p = card_at(z_off, &n); if (!z_p) { z_e = NULL; return false; } z_e = z_p + n; z_off += n; return true; }
static bool card_copy(u32 off, void *to, u32 len) { u8 *o = to; while (len) { u32 n; const u8 *p = card_at(off, &n); if (!p) return false; if (n > len) n = len; memcpy(o, p, n); o += n; off += n; len -= n; } return true; }
// *off, *done: where it has got to; it stops after about `most` bytes and can be called again
typedef u32 __attribute__((may_alias)) w32;
// Copies between places that do not match by whole words are the rule in LZ4 data, and the library copies those byte by byte. d: how far behind the source lies.
static inline __attribute__((always_inline)) u8 *lz_copy(u8 *o, const u8 *m, int l, u32 d) {
    if (l >= 8 && (d >= 8 || d == 4)) {
        while ((uintptr_t)o & 3) *o++ = *m++, l--;
        int s = ((uintptr_t)m & 3) * 8;
        if (!s) {
            if (l >= 64 && d >= (u32)l) { int k = l & ~3; memcpy(o, m, k); o += k; m += k; l -= k; }
            for (; l >= 4; l -= 4, o += 4, m += 4) *(w32 *)o = *(const w32 *)m;
        } else {
            const w32 *w = (const w32 *)((uintptr_t)m & ~(uintptr_t)3); u32 a = *w++;
            for (; l >= 4; l -= 4, o += 4, m += 4) { u32 b = *w++; *(w32 *)o = a >> s | b << (32 - s); a = b; }
        }
    }
    while (l-- > 0) *o++ = *m++;
    return o;
}
#define Z_GET(v) { if (p == pe) { z_p = p; if (!z_more()) return false; p = z_p; pe = z_e; } v = *p++; }
ARM_CODE ITCM_CODE __attribute__((noinline)) static bool unpack_some(u32 *off, u8 *s, u32 *done, u32 raw, u32 most) {
    u8 *o = s + *done, *e = s + raw, *stop = most < raw - *done ? o + most : e; z_off = *off; z_p = z_e = NULL; const u8 *p = NULL, *pe = NULL;
    while (1) {
        if (o >= stop && o < e) { *done = o - s; *off = z_off - (pe - p); return true; }
        int t, b, c; Z_GET(t) int l = t >> 4; if (l == 15) do { Z_GET(b) l += b; } while (b == 255 && l < (int)raw);
        if (l > e - o) return false;
        while (l > 0) { if (p == pe) { z_p = p; if (!z_more()) return false; p = z_p; pe = z_e; } int k = pe - p < l ? pe - p : l; o = lz_copy(o, p, k, ~0u); p += k; l -= k; }
        if (o >= e) { *done = raw; return true; }
        Z_GET(b) Z_GET(c) int d = b | c << 8; l = (t & 15) + 4; if (l == 19) do { Z_GET(b) l += b; } while (b == 255 && l < (int)raw);
        if (!d || d > o - s || l > e - o) return false;
        o = lz_copy(o, o - d, l, d);
    }
}
static bool unpack(u32 off, u8 *o, u32 raw) { u32 done = 0; return unpack_some(&off, o, &done, raw, ~0u); }

static void chunk_put(Room *r, int c, u32 *p, u32 n);
// places for all the lists of a room that is held complete, the largest first
static bool ls_give(void);
static bool lists_place(Room *r) {
    int nc = r->h->chunk_count; s_arenaAt = (r->resident + 31) & ~31;
    for (;;) {
        int b = -1; for (int c = 0; c < nc; c++) if (!r->clist[c] && r->cwords[c] && (b < 0 || r->cwords[c] > r->cwords[b])) b = c;
        if (b < 0) return true;
        while (!(r->clist[b] = list_new(r, r->cwords[b] * 4)) && ls_give()) ;
        if (!r->clist[b]) { g_rl.want = r->cwords[b] * 4; return false; }
    }
}
static bool chunk_load(Room *r, int c) {
    u32 n = r->cwords[c] * 4;
    if (s_cl.c == c) slice_end();
    if (r->split && r->clist[c]) { if (!unpack(r->pack[4 + 2 * c], (u8 *)r->clist[c], n)) return false; chunk_put(r, c, r->clist[c], n); return true; }      // (its place was chosen before: lists_place)
    u32 *p = malloc(n);
    if (!p) return false;
    if (r->pack) { if (!unpack(r->pack[4 + 2 * c], (u8 *)p, n)) { free(p); return false; } }
    else {
    fseek(r->fp, r->h->list_off + r->cfirst[c] * 4, SEEK_SET);
    if (fread(p, 1, n, r->fp) != n) { free(p); return false; }
    }
    chunk_put(r, c, p, n); return true;
}
static void chunk_put(Room *r, int c, u32 *p, u32 n) {
    DC_FlushRange(p, n); r->clist[c] = p;
    r->streamBytes += n;
    r->streamLoads++;
    HdkChunk *ch = &r->chunk[c];
    for (int b = 0; b < ch->batch_count; b++) r->litState[ch->batch_first + b] = 0;
}
static int now_l(void) { int a = g_vbl, b = vline(); if (a != g_vbl) { a = g_vbl; b = 0; } return a * 263 + b; }

// Is the piece in front of the camera? From above only: height plays no part. margin: some degrees more, for a camera that moves on
static float s_vx, s_vz, s_vh; static int s_vex, s_vez;      // direction of view, half angle; the camera (cm)
static void view_now(void) {
    s_vex = g_e.ex * 100 >> 12; s_vez = g_e.ez * 100 >> 12; s_vx = g_e.tx - g_e.ex; s_vz = g_e.tz - g_e.ez; float l = sqrtf(s_vx * s_vx + s_vz * s_vz); if (l < 1) l = 1, s_vx = 0, s_vz = 0; s_vx /= l; s_vz /= l;
    float up = fabsf((g_e.ty - g_e.ey) / l); s_vh = up > 1.2f ? 4 : atanf(tanf((g_e.fovy > DEG(10) ? g_e.fovy : DEG(60)) * (6.2831853f / 65536)) * 1.34f * (1 + up * up)) + .14f;      // looking steeply down (or up): everything
}
static bool in_view(const HdkChunk *ch) {
    float x = ch->c[0] - s_vex, z = ch->c[2] - s_vez, d = sqrtf(x * x + z * z), r = ch->radius + 60; if (d <= r || s_vh > 3) return true;
    float a = s_vh + asinf(r / d); return a > 3.1f || x * s_vx + z * s_vz >= d * cosf(a);
}
bool g_streamLater;
static fx s_ax, s_az;                                     // round this place the pieces are kept
// pieces the fog hides from there: their memory is worth more to the next room
static void stream_trim(void) {
    Room *r = &g_room; if (!r->streaming || !r->clist) return;
    extern int g_fogExtraCm; const int R = r->h->fog_end_cm + 300 + g_fogExtraCm;
    for (u32 c = 0; c < r->h->chunk_count; c++) if (r->clist[c]) { const HdkChunk *ch = &r->chunk[c]; if (abs(ch->c[0] - (int)(s_ax * 100 >> 12)) + abs(ch->c[2] - (int)(s_az * 100 >> 12)) - ch->radius > R) { chunk_free(c); r->streamEvict++; } }
}
void room_stream_view(fx x, fx z) {
    Room *r = &g_room; if (!r->streaming) return;
    s_ax = x; s_az = z;
    extern int g_fogExtraCm; const int R = r->h->fog_end_cm + 200 + g_fogExtraCm, n = r->h->chunk_count; view_now();
    static u8 want[1024]; if (n > 1024) { room_stream_update(x, z, 400, 0); return; }
    memset(want, 0, n); u32 sum = 0;
    while (1) {                                       // nearest first, as many as the memory for them takes
        int best = -1, bd = 0;
        for (int c = 0; c < n; c++) {
            const HdkChunk *ch = &r->chunk[c]; if (want[c]) continue;
            int d = abs(ch->c[0] - (x * 100 >> 12)) + abs(ch->c[2] - (z * 100 >> 12)) - ch->radius; if (d > R || (best >= 0 && d >= bd)) continue;
            int jx = ch->c[0] - (g_e.pl.x * 100 >> 12), jz = ch->c[2] - (g_e.pl.z * 100 >> 12); if (abs(jx) + abs(jz) - ch->radius > 150 && !in_view(ch)) { want[c] = 2; continue; }
            best = c; bd = d;
        }
        if (best < 0 || sum + r->cwords[best] * 4 > STREAM_BUDGET) break;
        want[best] = 1; sum += r->cwords[best] * 4;
    }
    u32 miss = 0; for (int c = 0; c < n; c++) if (want[c] == 1 && !r->clist[c]) miss += r->cwords[c] * 4;
    if (!miss) return;
    for (int c = 0; c < n && r->streamBytes + miss > STREAM_BUDGET; c++) if (want[c] != 1 && r->clist[c]) { chunk_free(c); r->streamEvict++; }
    for (int c = 0; c < n; c++) if (want[c] == 1 && !r->clist[c] && !chunk_load(r, c)) break;
}
// Is every piece within sight of the fog here, or as many as the memory takes? (Nothing new for a second and a half counts as well.)
bool room_all_in(fx x, fx z) {
    Room *r = &g_room; static u32 last; static int t; if (!r->streaming) return true;
    if (r->streamLoads != last) { last = r->streamLoads; t = g_vbl; } else if (g_vbl - t > 90) return true;
    extern int g_fogExtraCm; const int R = r->h->fog_end_cm + 200 + g_fogExtraCm;
    for (u32 c = 0; c < r->h->chunk_count; c++) { const HdkChunk *ch = &r->chunk[c]; if (!r->clist[c] && abs(ch->c[0] - (x * 100 >> 12)) + abs(ch->c[2] - (z * 100 >> 12)) - ch->radius <= R) return false; }
    return true;
}
// Keep the chunks near (x,z) resident: load up to maxLoads missing ones (nearest first) and
// drop far ones when over the budget. Radius = fog end + 4 m (beyond that, fog hides all).
// lines > 0: a walk; the pieces are read in slices for about that much of the picture's time (one a picture came in whole, up to a third of a picture
// on a real DS: AKIRA's R4 log of 2026-12-26, 15 % late pictures in cb11). A piece nearer than 4 m is read at once.
// a piece the camera does not see is not worth the room that was made ready: only what is behind the fog goes for it
static u8 *piece_mem(u32 n, bool seen) {
    s_probe = true; u8 *p = malloc(n); if (!p) { stream_trim(); p = malloc(n); } s_probe = false;
    return p || !seen ? p : malloc(n);
}
void room_stream_update(fx x, fx z, int maxLoads, int lines) {
    Room *r = &g_room;
    if (!r->streaming) return;
    s_ax = x; s_az = z;
    extern int g_fogExtraCm;
    int R = r->h->fog_end_cm + 200 + g_fogExtraCm;   // fog hides everything past fog end
    const int t0 = now_l(); if (!r->pack) lines = 0; else view_now();
    for (int k = 0; k < maxLoads; k++) {
        if (lines && s_cl.c >= 0) {
            const HdkChunk *ch = &r->chunk[s_cl.c]; const u32 n = r->cwords[s_cl.c] * 4; int dx = ch->c[0] - (x * 100 >> 12), dz = ch->c[2] - (z * 100 >> 12); const bool near = abs(dx) + abs(dz) - ch->radius < 400;
            while (s_cl.done < n && (near || now_l() - t0 < lines)) if (!unpack_some(&s_cl.off, s_cl.p, &s_cl.done, n, 4096)) { slice_end(); return; }
            if (s_cl.done < n) return;
            int c = s_cl.c; u32 *p = (u32 *)s_cl.p; s_cl.p = NULL; s_cl.c = -1; chunk_put(r, c, p, n); if (now_l() - t0 >= lines) return;
        }
        int best = -1, bd = 0;
        for (u32 c = 0; c < r->h->chunk_count; c++) {
            if (r->clist[c]) continue;
            int dx = r->chunk[c].c[0] - (x * 100 >> 12), dz = r->chunk[c].c[2] - (z * 100 >> 12);
            int d = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz) - r->chunk[c].radius;
            if (d > R) continue;
            if (lines && !in_view(&r->chunk[c])) d += 100000;      // what the camera sees comes first
            if (best < 0 || d < bd) { best = c; bd = d; }
        }
        if (best < 0) break;
        while (r->streamBytes + r->cwords[best] * 4 > STREAM_BUDGET) {   // evict the farthest
            int far = -1, fd = -100000;
            for (u32 c = 0; c < r->h->chunk_count; c++) {
                if (!r->clist[c]) continue;
                int dx = r->chunk[c].c[0] - (x * 100 >> 12), dz = r->chunk[c].c[2] - (z * 100 >> 12);
                int d = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz) - r->chunk[c].radius;     // the same measure as above, or the two would swap for ever
                if (d > fd) { fd = d; far = c; }
            }
            if (far < 0 || fd <= (bd > 50000 ? bd - 100000 : bd)) break;
            chunk_free(far);
            r->streamEvict++;
        }
        if (r->streamBytes + r->cwords[best] * 4 > STREAM_BUDGET) break;
        if (lines) { if (!(s_cl.p = piece_mem(r->cwords[best] * 4, bd < 50000))) break; s_cl.c = best; s_cl.off = r->pack[4 + 2 * best]; s_cl.done = 0; k--; continue; }
        if (!chunk_load(r, best)) break;
    }
}

// one texture or palette of a packed room, in memory of its own
static u8 *piece(const u32 *zh, const u32 *pk, u32 off, u32 end) {
    const u32 *e = pk + 2 * (zh[4] + 2); u32 n = zh[5], i = 0; while (i < n && e[2 * i + 1] != off) i++;
    if (i == n) { g_rl.why = 9; return NULL; }
    u32 len = (i + 1 < n ? e[2 * i + 3] : end) - off; u8 *p = memalign(32, (len + 31) & ~31u);
    if (!p) { g_rl.why = 10; g_rl.want = len; return NULL; }
    if (!unpack(e[2 * i], p, len)) { free(p); g_rl.why = 11; return NULL; }
    return p;
}
// no place left for a texture: the DS draws its surfaces plain white. The converter must prevent that (tools/texfit.py); here it is at least written down
static void tex_bad(Room *r, int i, int what) {
    log_add("  %s: texture %d (%d x %d, format %d) has no %s\n", r->name, i, r->tex[i].w, r->tex[i].h, r->tex[i].fmt, what == 1 ? "place" : "colours");
#ifdef HDK_EVLOG
    extern int g_camDbg[4]; g_camDbg[1] += what == 1 ? 1000 : 100000;
#endif
}
// a panorama that fills a whole bank (the parking lot) finds no room once James lies in front of the others: there he comes after the pictures
static bool wide_room(const Room *r) { int b = r->h->bd_tex; return b >= 0 && b < r->ntex && r->tex[b].w * r->tex[b].h > 65536 * 2; }
static void tex_up(Room *r, int i, const u8 *px) {
    HdkTex *t = &r->tex[i]; glBindTexture(GL_TEXTURE_2D, r->texName[i]);
    int param = GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T | TEXGEN_OFF; if (t->flags & 1) param |= GL_TEXTURE_COLOR0_TRANSPARENT;
    if (glTexImage2D(0, 0, (GL_TEXTURE_TYPE_ENUM)t->fmt, t->w, t->h, 0, param, px))
        r->texBytes += t->fmt == GL_COMPRESSED ? t->w * t->h * 3 / 8 : t->w * t->h * (t->fmt == GL_RGB16 ? 1 : 2) / 2;
    else tex_bad(r, i, 1);
}
static void pal_up(Room *r, int i, const u8 *px) { if (glColorTableEXT(0, 0, r->tex[i].pal_colors, 0, 0, px)) r->palBytes += r->tex[i].pal_colors * 2; else { r->palFail++; tex_bad(r, i, 2); } }
// the pointers into the block of a room (tables, collision, cameras)
static void room_tables(Room *r, const char *name, u8 *d, u32 size, u32 gap, bool stream, bool packed) {
    HdkHeader *h = (HdkHeader *)d;
    r->data = d; r->size = size; r->h = h; r->streaming = stream; r->split = packed && !stream;
    // file offsets past the list blob move down by `gap` in RAM
#define AT(o) (d + ((o) >= h->base_off ? (o) - gap : (o)))
    snprintf(r->name, sizeof r->name, "%s", name);
    r->mat = (HdkMat *)AT(h->mat_off);
    r->chunk = (HdkChunk *)AT(h->chunk_off);
    r->batch = (HdkBatch *)AT(h->batch_off);
    r->list = stream || packed ? NULL : (u32 *)(d + h->list_off);
    r->base = (u16 *)AT(h->base_off);
    r->nrm = (u32 *)AT((h->base_off + h->vtx_count * 2 + 3) & ~3u);   // s8 normals after the base colours
    r->col = (HdkColHdr *)AT(h->col_off);
    r->cell = (HdkCell *)(AT(h->col_off) + sizeof(HdkColHdr));
    r->pool = (s16 *)(AT(h->col_off) + sizeof(HdkColHdr) + sizeof(HdkCell) * r->col->nx * r->col->nz);
    r->cam = (HdkCam *)AT(h->cam_off);
    r->stats = (u32 *)AT(h->stats_off);
    r->road = h->road_count ? (HdkRoad *)AT(h->road_off) : NULL;
    r->mask = h->road_count ? (u32 *)AT(h->mask_off) : NULL;
    r->litState = calloc(h->batch_count, 2);              // (the second half: what kind of piece each batch is, render_room_setup)
    r->tex = (HdkTex *)AT(h->tex_off); r->panel = h->bd_count ? (HdkPanel *)AT(h->bd_off) : NULL; r->ntex = h->tex_count > 64 ? 64 : (int)h->tex_count;
#undef AT
}
#ifdef HDK_EVLOG
struct { int n; char name[8]; int l[20], kb[20], free; } g_ld;               // tests: the steps of the last change of room, in lines and KB of the card
static int now_l(void);
void ld_mark(int k) { if (k < 20) { g_ld.l[k] = now_l(); g_ld.kb[k] = g_card.kb; } }
#define LD(k) ld_mark(k)
#else
#define LD(k)
#endif
// ---- a DS prepares the next room too, as far as its memory goes (AKIRA, 2026-12-26: the waits on the roads into the town). Tables, collision, then the pictures one by one;
// load() takes what is there and reads the rest. The lists of a street are not among them: those near the border are few and quickly read.
// Memory in one piece for something that must come (a monster, a still): free memory lies about in small pieces after a while (hp137: 326 KB free, the largest 99 KB, and the
// hunter of 104 KB never came). What can be made again goes first: the room made ready (malloc does that), pieces behind the fog, the light at the corners, then the farthest pieces.
void torch_rest(void);
void *mem_need(u32 align, u32 n) {
    void *p = memalign(align, n); if (p || !n) return p;
    slice_end(); stream_trim(); if ((p = memalign(align, n))) return p;
    log_add("  %s: room is made for %lu KB, %d KB free\n", g_room.name, n >> 10, heap_raw() >> 10);
    torch_rest(); if ((p = memalign(align, n))) return p;
    Room *r = &g_room; if (!r->streaming || !r->clist) return NULL;
    for (;;) {
        int far = -1, fd = -100000;
        for (u32 c = 0; c < r->h->chunk_count; c++) if (r->clist[c]) { const HdkChunk *ch = &r->chunk[c]; int d = abs(ch->c[0] - (int)(s_ax * 100 >> 12)) + abs(ch->c[2] - (int)(s_az * 100 >> 12)) - ch->radius; if (d > fd) fd = d, far = c; }
        if (far < 0) return NULL;
        chunk_free(far); r->streamEvict++; if ((p = memalign(align, n))) return p;
    }
}
#ifndef DS_SPARE
#define DS_SPARE (320 << 10)                               // so much stays free
#endif
void card_alt(void), card_alt_end(void), file_ahead_drop(void); bool card_ok(void); int file_ahead(const char *path);
static struct { char name[12]; u32 zh[6], *pk, gap, size, off, done, len; HdkHeader hd; u8 *head, *page[32], *px[128], **ls; HdkTex tx[64]; int step, i, again; bool on, in, shut; int ph, l, m, d; } s_d;      // tables: the first part, the rest in pages of 32 KB (after an hour of play 1.2 MB are free, but nowhere 500 KB in one place)
#define PG 32768
#ifdef HDK_NOLS
#define NOLS 1                                             // tests: the lists as before, at the door
#else
#define NOLS 0
#endif
static char s_dNo[12]; static int s_dNoT;      // s_dNo: there was no memory for this one; asked again after two seconds
static bool ds_room(int n) { if (heap_raw() >= n + DS_SPARE) return true; stream_trim(); return heap_raw() >= n + DS_SPARE; }
static void ds_drop(void) {
    if (!s_d.on) return;
    free(s_d.pk); free(s_d.head); for (int i = 0; i < 32; i++) free(s_d.page[i]);
    for (int i = 0; i < 128; i++) free(s_d.px[i]);
    if (s_d.ls) for (u32 c = 0; c < s_d.hd.chunk_count; c++) free(s_d.ls[c]);
    free(s_d.ls); card_alt_end(); file_ahead_drop(); memset(&s_d, 0, sizeof s_d); s_dBytes = 0;
}
static u32 ls_raw(int c) {                                 // bytes of one drawing list, from the tables that came first
    const HdkChunk *ch = (const HdkChunk *)(s_d.head + s_d.hd.chunk_off) + c; const HdkBatch *b = (const HdkBatch *)(s_d.head + s_d.hd.batch_off) + ch->batch_first, *e = b + ch->batch_count - 1;
    return ch->batch_count ? (e->list_word + e->list_words - b->list_word) * 4 : 0;
}
static bool ls_give(void) {                                // the last list that is ready gives its memory back
    if (s_d.ls) for (int c = s_d.hd.chunk_count - 1; c >= 0; c--) if (s_d.ls[c]) { free(s_d.ls[c]); s_d.ls[c] = NULL; s_dBytes -= ls_raw(c); return true; }
    return false;
}
static u32 s_dLen[128];                                    // bytes of each picture
// first the drawing lists go, then the last pictures, as many as are wanted (the tables and the other pictures still save half a second), then all of it
static bool ds_give(u32 n, void *who) {
    if (!s_d.on || s_d.in || s_probe) return false;
    if (s_d.step >= 3) {
        u32 got = 0; for (int was = s_dBytes; got < n + 16384 && ls_give(); ) got = was - s_dBytes;
        for (int i = 127; i >= 0 && got < n + 16384; i--) if (s_d.px[i]) { free(s_d.px[i]); s_d.px[i] = NULL; got += s_dLen[i]; s_dBytes -= s_dLen[i]; }
#ifdef HDK_NOAGAIN
        if (got) { if (s_d.step < 5) card_alt_end(); s_d.step = 5; return true; }
#else
        if (got) {                                         // it goes on later with the first one that is missing
            const int np = 2 * (int)s_d.hd.tex_count; int i = 0; while (i < np && i < s_d.i && s_d.px[i]) i++;
            if (i == np && s_d.ls) while (i < s_d.i && (s_d.ls[i - np] || !ls_raw(i - np))) i++;
            if (s_d.step < 5) card_alt_end();
            s_d.shut = true; s_d.i = i; s_d.step = i < np ? 3 : 4; s_d.again = g_vbl + 180; return true;
        }
#endif
    }
    snprintf(s_dNo, sizeof s_dNo, "%s", s_d.name); s_dNoT = g_vbl + 480; log_add("  (%s gives its memory back, step %d: %lu bytes for %lx)\n", s_d.name, s_d.step, n, (u32)who); ds_drop(); return true;
}
// so much must be free now: the room made ready gives back what it has taken (objects in the picture come before a quicker door)
void room_spare(int n) { int h = heap_raw(); if (h < n) ds_give(n - h, NULL); }
void ds_want(const char *name) {
    if (s_d.on && !strcmp(s_d.name, name)) return;
    ds_drop(); if (!strcmp(name, g_room.name) || (!strcmp(name, s_dNo) && g_vbl - s_dNoT < 120)) return;
    snprintf(s_d.name, sizeof s_d.name, "%s", name); s_d.on = true;
}
const char *ds_name(void) { return s_d.on ? s_d.name : NULL; }
#ifdef HDK_NOAGAIN
#define DS_WAIT(t) { s_d.step = 5; return 1; }
#else
#define DS_WAIT(t) { s_d.again = g_vbl + (t); return 0; }  // no memory just now (a monster, the light): goes on a moment later. One refusal used to end it: 14 of 71 doors (2026-12-28)
#endif
static bool ds_busy(void) { return s_d.on && s_d.step < 5 && g_vbl - s_d.again >= 0; }
// LZ4 into the pages: stops anywhere, also in the middle of a run (unpack_some() needs its target in one piece and goes on to the end of a run)
ARM_CODE static bool unpack_pages(u32 raw, u32 most) {
    z_off = s_d.off; z_p = z_e = NULL; const u8 *p = NULL, *pe = NULL; u32 o = s_d.done, stop = raw - o < most ? raw : o + most; int ph = s_d.ph, l = s_d.l, m = s_d.m, d = s_d.d, b, c;
    while (o < stop) {
        if (ph == 0) { int t; Z_GET(t) l = t >> 4; m = t & 15; if (l == 15) do { Z_GET(b) l += b; } while (b == 255 && l < (int)raw); if (l > (int)(raw - o)) return false; ph = 1; }
        u8 **pg = &s_d.page[o / PG]; u32 at = o % PG; if (!*pg) { if (!(*pg = memalign(32, PG))) return false; s_dBytes += PG; }
        if (ph == 1) {
            if (l) { if (p == pe) { z_p = p; if (!z_more()) return false; p = z_p; pe = z_e; } int k = l; if (k > pe - p) k = pe - p; if (k > (int)(PG - at)) k = PG - at; lz_copy(*pg + at, p, k, ~0u); p += k; l -= k; o += k; if (l) continue; }
            if (o >= raw) break;
            Z_GET(b) Z_GET(c) d = b | c << 8; if (m == 15) do { Z_GET(b) m += b; } while (b == 255 && m < (int)raw); m += 4; if (!d || d > (int)o || m > (int)(raw - o)) return false;
            ph = 2; continue;
        }
        u32 q = o - d; const u8 *f = s_d.page[q / PG]; u32 fa = q % PG; int k = m; bool same = f == *pg; if (k > (int)(PG - at)) k = PG - at; if (k > (int)(PG - fa)) k = PG - fa; if (!same && k > d) k = d;
        lz_copy(*pg + at, f + fa, k, same ? d : ~0u); o += k; m -= k; if (!m) ph = 0;
    }
    s_d.ph = ph; s_d.l = l; s_d.m = m; s_d.d = d; s_d.done = o; s_d.off = z_off - (pe - p); return true;
}
static int ds_step1(void) {                                // 0 more to do, 1 done, -1 it cannot be done
    if (!card_ok()) return -1;
    if (s_d.shut) { if (!card_open(s_d.name)) return -1; s_d.shut = false; }
    switch (s_d.step) {
    case 0: {
        if (!card_open(s_d.name) || !card_copy(0, s_d.zh, sizeof s_d.zh) || memcmp(s_d.zh, "HDKZ", 4)) return -1;
        u32 nt = (s_d.zh[4] + 2 + s_d.zh[5]) * 8; if (!(s_d.pk = malloc(nt)) || !card_copy(sizeof s_d.zh, s_d.pk, nt)) return -1;
        u8 *a = malloc(s_d.zh[2]); if (!a || !unpack(s_d.pk[0], a, s_d.zh[2])) { free(a); return -1; }
        memcpy(&s_d.hd, a, sizeof s_d.hd); s_d.gap = s_d.hd.base_off - s_d.hd.list_off; s_d.size = s_d.hd.pixel_off - s_d.gap;
        if (s_d.hd.tex_count > 64 || s_d.size > 31 * PG || !ds_room(s_d.size)) { free(a); return -1; }
        s_d.head = a; s_d.off = s_d.pk[2]; s_dBytes += nt + s_d.zh[2]; s_d.step = 1; return 0;
    }
    case 1: {
        u32 n = s_d.hd.pixel_off - s_d.hd.base_off; if (!unpack_pages(n, 12 * 1024)) return -1;
        if (s_d.done >= n) { u8 *o = (u8 *)s_d.tx; u32 at = s_d.hd.tex_off - s_d.hd.base_off, k = s_d.hd.tex_count * sizeof(HdkTex); while (k--) *o++ = s_d.page[at / PG][at % PG], at++; s_d.step = 2; }
        return 0;
    }
    case 2: { char p[40]; snprintf(p, sizeof p, "nitro:/col/%s.kcl", s_d.name); if (!ds_room(160 << 10) || file_ahead(p)) s_d.step = 3; return 0; }
    case 3: {                                              // one picture or its colours, in slices
        const HdkTex *t = s_d.tx; if (s_d.i >= 2 * (int)s_d.hd.tex_count) { s_d.step = 4; return 0; }
        u32 at = s_d.i & 1 ? t[s_d.i / 2].pal_off : t[s_d.i / 2].data_off; const u32 *e = s_d.pk + 2 * (s_d.zh[4] + 2); u32 n = s_d.zh[5], k = 0; while (k < n && e[2 * k + 1] != at) k++;
        if (k == n) return -1;
        if (!s_d.px[s_d.i]) { s_d.len = (k + 1 < n ? e[2 * k + 3] : s_d.hd.file_size) - at; if (!ds_room(s_d.len) || !(s_d.px[s_d.i] = memalign(32, (s_d.len + 31) & ~31u))) DS_WAIT(60) s_d.off = e[2 * k]; s_d.done = 0; s_dBytes += s_d.len; s_dLen[s_d.i] = s_d.len; }
        if (!unpack_some(&s_d.off, s_d.px[s_d.i], &s_d.done, s_d.len, 12 * 1024)) return -1;
        if (s_d.done >= s_d.len) s_d.i++;
        return 0;
    }
    case 4: {                                              // the drawing lists of a room that is held complete: 200-360 KB, the longest part of a door (2026-12-28)
        int c = s_d.i - 2 * (int)s_d.hd.tex_count, nc = s_d.hd.chunk_count; if (c < 0 || c >= nc || s_d.hd.list_words * 4 > STREAM_THRESHOLD || NOLS) { s_d.step = 5; return 1; }
        if (!s_d.ls && !(s_d.ls = calloc(nc, sizeof(u8 *)))) { s_d.step = 5; return 1; }
        u32 n = ls_raw(c); if (!n) { s_d.i++; return 0; }
        if (!s_d.ls[c]) { if (!ds_room(n) || !(s_d.ls[c] = memalign(32, (n + 31) & ~31u))) DS_WAIT(60) s_d.off = s_d.pk[4 + 2 * c]; s_d.done = 0; s_dBytes += n; }
        if (!unpack_some(&s_d.off, s_d.ls[c], &s_d.done, n, 12 * 1024)) return -1;
        if (s_d.done >= n) s_d.i++;
        return 0;
    }
    }
    return 1;
}
static void ds_step(void) {
    s_d.in = true; card_alt(); int r = ds_step1(); card_alt(); s_d.in = false;
    if (r > 0) card_alt_end();
    if (r < 0) { if (strcmp(s_dNo, s_d.name)) log_add("  %s could not be prepared (step %d, %d KB free)\n", s_d.name, s_d.step, heap_raw() >> 10); snprintf(s_dNo, sizeof s_dNo, "%s", s_d.name); s_dNoT = g_vbl;
#ifdef HDK_EVLOG
        g_ldh[g_ldhN & 63].fr = heap_raw() >> 10; g_ldh[g_ldhN & 63].need = s_d.size >> 10;
#endif
        ds_drop(); }
}
static bool load(const char *name) {
    LD(0); room_unload(); LD(1);
    int v0 = g_vbl;
    Room *r = &g_room;
    HdkHeader hd; u32 zh[6], *pk = NULL; FILE *f = NULL;
    bool pre = s_d.on && s_d.step > 0 && !strcmp(s_d.name, name);
    if (pre) {                                             // what is begun is finished: the tables, or one picture
        card_alt(); int r_ = 0; if (s_d.step == 1) while (s_d.step == 1 && (r_ = ds_step1()) >= 0) ; else if (s_d.step == 3 && s_d.px[s_d.i]) for (int i0 = s_d.i; s_d.step == 3 && s_d.i == i0 && (r_ = ds_step1()) >= 0; ) ;
        else if (s_d.step == 4 && s_d.ls && s_d.i - 2 * (int)s_d.hd.tex_count < (int)s_d.hd.chunk_count) for (int i0 = s_d.i; s_d.step == 4 && s_d.i == i0 && s_d.ls[i0 - 2 * s_d.hd.tex_count] && (r_ = ds_step1()) >= 0; ) ;
        card_alt(); card_alt_end(); if (r_ < 0 || s_d.step < 2) { ds_drop(); pre = false; }
    }
    if (pre && card_open(name)) { memcpy(zh, s_d.zh, sizeof zh); pk = s_d.pk; s_d.pk = NULL; hd = s_d.hd; }
    else if (card_open(name)) {
        if (!card_copy(0, zh, sizeof zh) || memcmp(zh, "HDKZ", 4)) { g_rl.why = 2; return false; }
        u32 nt = (zh[4] + 2 + zh[5]) * 8; pk = malloc(nt);
        if (!pk || !card_copy(sizeof zh, pk, nt)) { g_rl.why = pk ? 2 : 3; free(pk); return false; }
        u8 *a = malloc(zh[2]);                        // header, materials, chunk and batch tables
        if (!a || !unpack(pk[0], a, zh[2])) { g_rl.why = a ? 4 : 5; free(a); free(pk); return false; }
        memcpy(&hd, a, sizeof hd); free(a);
    } else {                                          // a room that is not packed (scene viewer)
        char path[64]; snprintf(path, sizeof path, "nitro:/rooms/%s.hdr", name); f = fopen(path, "rb"); if (!f) { g_rl.why = 1; return false; }
        if (fread(&hd, 1, sizeof hd, f) != sizeof hd || memcmp(hd.magic, "HDKR", 4) || hd.version != 3 || hd.header_size != sizeof(HdkHeader)) { fclose(f); return false; }
    }
    u32 listBytes = hd.list_words * 4;
    bool stream = listBytes > (pk && big_ram() ? 4096 * 1024 : STREAM_THRESHOLD);
    bool apart = stream || pk;                            // the lists are not in the block: single chunks from the card, or (packed) every chunk in a piece of its own
    u32 gap = apart ? hd.base_off - hd.list_off : 0;
    u32 size = (pk ? hd.pixel_off : hd.file_size) - gap;  // packed: the texture pixels come one by one
    g_rl.want = size; u8 *d = block_new(size); 
    if (!d) { g_rl.why = 6; free(pk); if (f) fclose(f); return false; }
    if (f) fseek(f, 0, SEEK_SET);
    if (pk) {
        bool ok = true; if (pre) { memcpy(d, s_d.head, hd.list_off); u8 *o = d + hd.list_off; u32 n = hd.pixel_off - hd.base_off; for (int k = 0; n; k++) { u32 q = n < PG ? n : PG; memcpy(o, s_d.page[k], q); o += q; n -= q; free(s_d.page[k]); s_d.page[k] = NULL; } } else ok = unpack(pk[0], d, hd.list_off) && unpack(pk[2], d + hd.base_off - gap, hd.pixel_off - hd.base_off);
        if (!ok) { g_rl.why = 7; block_free(d); free(pk); return false; }
        r->pack = pk;
    } else if (stream) {
        fread(d, 1, hd.list_off, f);
        fseek(f, hd.base_off, SEEK_SET);
        fread(d + hd.list_off, 1, hd.file_size - hd.base_off, f);
        r->fp = f;
    } else {
        fread(d, 1, size, f);
        fclose(f);
    }
    LD(2); room_tables(r, name, d, size, gap, stream, pk != NULL); HdkHeader *h = r->h;
#define AT(o) (d + ((o) >= h->base_off ? (o) - gap : (o)))
    // textures -> VRAM (banks A-D), palettes -> texture palette VRAM
    HdkTex *t = r->tex;
    if (!wide_room(r)) actor_first();
    glGenTextures(r->ntex, r->texName);
    // 4x4 compressed textures first: their texels must go to slot 0/2 and their palette indices to
    // the matching half of slot 1, which other textures could otherwise fill
    for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < r->ntex; i++) {
        if ((t[i].fmt == GL_COMPRESSED) != (pass == 0)) continue;
        u8 *px = pre && s_d.px[2 * i] ? s_d.px[2 * i] : pk ? piece(zh, pk, t[i].data_off, hd.file_size) : AT(t[i].data_off); if (!px) return false;
        tex_up(r, i, px);
        if (pre && s_d.px[2 * i] == px) s_d.px[2 * i] = NULL;
        if (pre && s_d.px[2 * i + 1]) { free(px); px = s_d.px[2 * i + 1]; s_d.px[2 * i + 1] = NULL; }
        else if (pk) { free(px); if (!(px = piece(zh, pk, t[i].pal_off, hd.file_size))) return false; } else px = AT(t[i].pal_off);
        pal_up(r, i, px); if (pk) free(px);
    }
    if (wide_room(r)) actor_first();
    LD(3);
    // the pixel blob sits at the end of the file: give it back to the heap
    u32 keep = h->pixel_off - gap;
    r->resident = keep;
    u8 *nd = pk || d == s_arena ? d : realloc(d, keep);
    if (nd && nd != d) {   // moved (unusual): rebase pointers
        int delta = nd - d;
        r->data = nd; r->h = (HdkHeader *)nd;
        r->mat = (HdkMat *)((u8 *)r->mat + delta); r->chunk = (HdkChunk *)((u8 *)r->chunk + delta);
        r->batch = (HdkBatch *)((u8 *)r->batch + delta);
        r->base = (u16 *)((u8 *)r->base + delta); r->nrm = (u32 *)((u8 *)r->nrm + delta); r->col = (HdkColHdr *)((u8 *)r->col + delta);
        r->cell = (HdkCell *)((u8 *)r->cell + delta); r->pool = (s16 *)((u8 *)r->pool + delta);
        r->cam = (HdkCam *)((u8 *)r->cam + delta); r->stats = (u32 *)((u8 *)r->stats + delta);
        if (r->list) r->list = (u32 *)((u8 *)r->list + delta);
        r->tex = (HdkTex *)((u8 *)r->tex + delta);
        if (r->panel) r->panel = (HdkPanel *)((u8 *)r->panel + delta);
        if (r->road) { r->road = (HdkRoad *)((u8 *)r->road + delta); r->mask = (u32 *)((u8 *)r->mask + delta); }
    }
    h = r->h;
    int nc = h->chunk_count;
    r->clist = calloc(nc, sizeof(u32 *));
    r->cfirst = malloc(nc * 4);
    r->cwords = malloc(nc * 4);
    for (int c = 0; c < nc; c++) {
        HdkChunk *ch = &r->chunk[c];
        HdkBatch *b0 = &r->batch[ch->batch_first], *b1 = &r->batch[ch->batch_first + ch->batch_count - 1];
        r->cfirst[c] = b0->list_word;
        r->cwords[c] = b1->list_word + b1->list_words - b0->list_word;
        if (!r->split && !r->streaming) { r->clist[c] = r->list + r->cfirst[c]; DC_FlushRange(r->clist[c], r->cwords[c] * 4); }
    }
    if (r->split) {
        if (!lists_place(r)) { g_rl.why = 12; return false; }
        for (int c = 0; c < nc; c++) {
            if (pre && s_d.ls && s_d.ls[c] && r->clist[c]) { u32 n = r->cwords[c] * 4; memcpy(r->clist[c], s_d.ls[c], n); free(s_d.ls[c]); s_d.ls[c] = NULL; s_dBytes -= n; chunk_put(r, c, r->clist[c], n); }
            else if (!chunk_load(r, c)) { g_rl.why = 8; return false; }
        }
        card_close(); free(r->pack); r->pack = NULL;
    }
    if (r->streaming && !g_streamLater) room_stream_update(CM2FX(h->spawn[0]), CM2FX(h->spawn[2]), 10000, 0);
    LD(4); actor_tex_all(); LD(5);
    r->loadMs = (g_vbl - v0) * 1000 / 60;
    return true;
}

// ---- the next piece of a street, made ready while the old one is still on screen (DSi: it has the memory). One small step a picture:
// tables, one list, one picture ...; the change itself then only copies pictures into texture memory.
#ifdef HDK_KEEPTEST
#define READY_SPARE (200 << 10)
#else
#define READY_SPARE (1 << 20)                              // so much stays free for everything else
#endif
#define READY_SECOND (256 << 10)                              // and this much more when it is the second one
static char s_no[2][12], s_top[12]; static bool s_noAlone[2]; static int s_topN; // (s_top: the one he is closest to; s_noAlone: it failed with all the memory there is)
//                                     // those that could not be done: not asked for again until the room changes
// TWO rooms can be ready (2026-12-25): with one, a fork or a gate beside the road meant up to 1.5 s of fog on a DSi. Only one of them is being worked on at a time (one open file).
static struct { Room r; char name[12]; u32 zh[6], *pk, end, gap, off, done; u8 *px[128]; int step, i, t0; bool on, ready; } s_pp[2]; static int s_pi;
#define s_p s_pp[s_pi]                                        // the one that is meant
static void ready_drop1(void) {
    if (!s_p.on) return;
    if (!s_p.ready) card_close();
    if (s_p.r.clist) for (u32 c = 0; c < s_p.r.h->chunk_count; c++) free(s_p.r.clist[c]);
    for (int i = 0; i < 128; i++) free(s_p.px[i]);
    free(s_p.r.clist); free(s_p.r.cfirst); free(s_p.r.cwords); free(s_p.r.litState); free(s_p.r.data); free(s_p.pk); memset(&s_p, 0, sizeof s_p);
}
void room_ready_drop(void) { ds_drop(); for (s_pi = 1; s_pi >= 0; s_pi--) ready_drop1(); s_pi = 0; }
const char *room_ready_name(int k) { return s_pp[k].on ? s_pp[k].name : NULL; }
bool room_ready_busy(void) { if (!big_ram()) return ds_busy(); for (int k = 0; k < 2; k++) if (s_pp[k].on && !s_pp[k].ready) { s_pi = k; return true; } return false; }
int room_ready_kind(void) { if (!big_ram()) return s_d.step > 4 ? 4 : s_d.step; return s_p.step > 4 ? 4 : s_p.step; }
// The rooms he may enter next, the likeliest first (their files must be in memory already: card_has). What is complete stays as long as it is wanted; what is no longer
// wanted only goes when the same other room was missing four times running (where three pieces meet the answer changes from step to step).
void room_ready_want(const char *const *w, int n) {
    static char miss[12]; static int missN; if (!big_ram() || g_room.streaming || !g_room.data) return;
    static char last[12]; snprintf(last, sizeof last, "%s", s_top); s_top[0] = 0; for (int i = 0; i < n && !s_top[0]; i++) if (strcmp(w[i], g_room.name)) snprintf(s_top, sizeof s_top, "%s", w[i]);
    s_topN = strcmp(last, s_top) ? 0 : s_topN + 1;
    for (int q = 0; q < 2; q++) if (s_no[q][0] && !s_noAlone[q] && !strcmp(s_no[q], s_top)) s_no[q][0] = 0;      // there was no room for it as the second one: now it is the first
    int k = -1, m = 0; const char *t = NULL; bool want[2] = { false, false };
    for (int i = 0; i < n && i < 3 && m < 2; i++) {
        if (!strcmp(w[i], g_room.name) || !strcmp(w[i], s_no[0]) || !strcmp(w[i], s_no[1])) continue;
        m++; int q = 0; while (q < 2 && !(s_pp[q].on && !strcmp(s_pp[q].name, w[i]))) q++;
        if (q < 2) want[q] = true; else if (!t) t = w[i];
    }
    if (!t) { missN = 0; return; }
    for (int q = 0; q < 2; q++) if (!s_pp[q].on) k = q;
    for (int q = 0; q < 2; q++) if (s_pp[q].on && !s_pp[q].ready) { if (want[q]) return; k = q; }       // the file in work: finished first if he may need it
    if (k < 0) k = !want[0] ? 0 : !want[1] ? 1 : -1;
    if (k < 0) return;
    if (s_pp[k].on) { if (strcmp(miss, t)) { snprintf(miss, sizeof miss, "%s", t); missN = 0; } if (++missN < 4) return; }
    missN = 0; s_pi = k; ready_drop1(); if (!card_open(t)) return;
    s_p.on = true; s_p.t0 = g_vbl; snprintf(s_p.name, sizeof s_p.name, "%s", t);
}
static int ready_step(void) {                                  // -1 it cannot be done, 0 more to do, 1 done
    Room *r = &s_p.r; HdkHeader *h = r->h;
    switch (s_p.step) {
    case 0: {
        HdkHeader hd; if (!card_copy(0, s_p.zh, sizeof s_p.zh) || memcmp(s_p.zh, "HDKZ", 4)) return -1;
        u32 nt = (s_p.zh[4] + 2 + s_p.zh[5]) * 8; s_p.pk = malloc(nt); if (!s_p.pk || !card_copy(sizeof s_p.zh, s_p.pk, nt)) return -1;
        u8 *a = malloc(s_p.zh[2]); if (!a) return -1; if (!unpack(s_p.pk[0], a, s_p.zh[2])) { free(a); return -1; } memcpy(&hd, a, sizeof hd);
        s_p.gap = hd.base_off - hd.list_off; s_p.end = hd.file_size; u32 size = hd.pixel_off - s_p.gap; u8 *d = malloc(size);
        if (!d || hd.tex_count > 64 || hd.list_words * 4 > 4096 * 1024 || heap_free() < (int)(hd.file_size - size) + READY_SPARE + (s_pp[1 - s_pi].on ? READY_SECOND : 0)) { free(a); free(d); return -1; }
        memcpy(d, a, hd.list_off); free(a); r->data = d; r->h = (HdkHeader *)d; r->size = r->resident = size; s_p.off = s_p.pk[2]; s_p.done = 0; s_p.step = 1; return 0;
    }
    case 1: {
        if (!unpack_some(&s_p.off, r->data + h->base_off - s_p.gap, &s_p.done, h->pixel_off - h->base_off, 24 * 1024)) return -1;
        if (s_p.done < h->pixel_off - h->base_off) return 0;
        room_tables(r, s_p.name, r->data, r->size, s_p.gap, false, true);      // (reads the size of the collision grid: only now is it there)
        int nc = h->chunk_count; r->clist = calloc(nc, sizeof(u32 *)); r->cfirst = malloc(nc * 4); r->cwords = malloc(nc * 4); if (!r->clist || !r->cfirst || !r->cwords) return -1;
        r->pack = s_p.pk; s_p.step = 2; return 0;
    }
    case 2: {
        for (int n = 0; n < 12 * 1024 && s_p.i < (int)h->chunk_count; s_p.i++) {
            int c = s_p.i; HdkChunk *ch = &r->chunk[c]; HdkBatch *b0 = &r->batch[ch->batch_first], *b1 = b0 + ch->batch_count - 1;
            r->cfirst[c] = b0->list_word; r->cwords[c] = b1->list_word + b1->list_words - b0->list_word; if (!chunk_load(r, c)) return -1; n += r->cwords[c] * 4;
        }
        if (s_p.i == (int)h->chunk_count) { r->pack = NULL; s_p.i = 0; s_p.step = 3; } return 0;
    }
    case 3: {
        HdkTex *t = r->tex; if (s_p.i == 2 * r->ntex) { free(s_p.pk); s_p.pk = NULL; card_close(); s_p.step = 4; return 0; }
        int i = s_p.i / 2; u8 *p = piece(s_p.zh, s_p.pk, s_p.i & 1 ? t[i].pal_off : t[i].data_off, s_p.end); if (!p) return -1; s_p.px[s_p.i++] = p; return 0;
    }
    case 4: { char p[40]; snprintf(p, sizeof p, "nitro:/col/%s.kcl", s_p.name); FILE *f = fopen(p, "rb"); if (f) fclose(f); s_p.step = 5; s_p.ready = true; return 1; }       // (stays in memory: card.c)
    }
    return 1;
}
#ifdef HDK_KEEPTEST
#define LN() (g_vbl * 263 + vline())
#endif
void room_ready_step(void) {
    if (!big_ram()) { ds_step(); return; }
#ifdef HDK_KEEPTEST
    int l0 = LN(), st = s_p.step, si = s_p.i; bool was = s_p.on && !s_p.ready;
#endif
    if (room_ready_busy() && ready_step() < 0) {
        int o = 1 - s_pi; bool other = s_pp[o].on;
        if (other && !strcmp(s_p.name, s_top) && s_topN >= 2) { log_add("  %s needs the memory of %s (%d KB free)\n", s_p.name, s_pp[o].name, heap_free() >> 10); room_ready_drop(); return; }      // the closest one wins
        log_add("  %s could not be made ready (step %d, %d KB free)\n", s_p.name, s_p.step, heap_free() >> 10);
        strcpy(s_no[1], s_no[0]); s_noAlone[1] = s_noAlone[0]; strcpy(s_no[0], s_p.name); s_noAlone[0] = !other; ready_drop1();
    }
#ifdef HDK_KEEPTEST
    if (was) log_add("  step %d.%d: %d lines\n", st, si, LN() - l0);
#endif
}
static bool ready_take(const char *name) {                     // the prepared room becomes the room
    int k = 0; while (k < 2 && !(s_pp[k].on && !strcmp(s_pp[k].name, name))) k++;
    if (k == 2) { for (k = 0; k < 2; k++) if (s_pp[k].on) log_add("  (%s was being made ready, step %d)\n", s_pp[k].name, s_pp[k].step); room_ready_drop(); return false; }
    s_pi = 1 - k; if (s_p.on && !s_p.ready) ready_drop1();     // the other one stays if it is complete
    s_pi = k;
    int left = 0, r_ = 0; while (!s_p.ready && (r_ = ready_step()) >= 0) left++;
    if (r_ < 0) { room_ready_drop(); return false; }
    room_unload(); int v0 = g_vbl; g_room = s_p.r; Room *r = &g_room;
    if (!wide_room(r)) actor_first();
    glGenTextures(r->ntex, r->texName);
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < r->ntex; i++) { if ((r->tex[i].fmt == GL_COMPRESSED) != (pass == 0)) continue; tex_up(r, i, s_p.px[2 * i]); pal_up(r, i, s_p.px[2 * i + 1]); }
    if (wide_room(r)) actor_first();
    for (int i = 0; i < 128; i++) free(s_p.px[i]);
    actor_tex_all(); r->loadMs = (g_vbl - v0) * 1000 / 60;
    log_add("room %-6s %4d ms, was ready (%d steps left)\n", name, r->loadMs, left); memset(&s_p, 0, sizeof s_p); return true;
}

bool room_load(const char *name) {
    s_no[0][0] = s_no[1][0] = 0; s_dNo[0] = 0; 
#ifdef HDK_EVLOG
    { int k = g_ldhN & 63; memcpy(g_ldh[k].want, s_d.name, 8); if (g_room.data) memcpy(g_ldh[k].from, g_room.name, 8); const Tile *t = tile_of(g_ldh[k].from); g_ldh[k].x = t ? t->ox * 100 + g_e.pl.x * 100 / 4096 : 0; g_ldh[k].z = t ? t->oz * 100 + g_e.pl.z * 100 / 4096 : 0; g_ldh[k].a = g_e.pl.angle; g_ldh[k].step = s_d.step; }
#endif
    if (s_d.on && strcmp(s_d.name, name)) { log_add("  (%s was prepared, step %d)\n", s_d.name, s_d.step); ds_drop(); }
    const int had = s_d.on ? s_d.step : -1, hadPx = s_d.i / 2; s_d.in = true;
    if (big_ram() && ready_take(name)) return true;
    room_unload(); g_rl.free = heap_free(); g_rl.block = heap_block(); g_rl.why = 0; snprintf(g_rl.name, sizeof g_rl.name, "%s", name);
    CardStat was = g_card; g_card.worst = 0;
#ifdef HDK_EVLOG
    s_ldT = now_l(); s_ldK = g_card.kb; s_ldHad = had; s_ldPx = hadPx; s_ldOpen = true;
#endif
    for (g_rl.tries = 1; g_rl.tries <= 4; g_rl.tries++) {
        bool ok_ = load(name); { while (ls_give()) ; free(s_d.ls); free(s_d.pk); free(s_d.head); for (int i = 0; i < 32; i++) free(s_d.page[i]); for (int i = 0; i < 128; i++) free(s_d.px[i]); memset(&s_d, 0, sizeof s_d); s_dBytes = 0; }      // (the collision file stays: col_room() reads it next, the next prepared room replaces it)
        if (ok_) {
            if (had >= 0) log_add("  prepared: step %d, %d pictures\n", had, hadPx);
            log_add("room %-6s %4d ms, card %4d ms %4d KB, wrong %d short %d worst %d, free %d KB, block %d KB\n", name, g_room.loadMs, (g_card.wait - was.wait) * 1000 / 60, g_card.kb - was.kb, g_card.bad - was.bad, g_card.cut - was.cut, g_card.worst, g_rl.free >> 10, g_rl.block >> 10);
            return true;
        }
        FILE *f = g_room.data ? NULL : g_room.fp; if (g_room.data) { if (g_room.split) card_close(); room_unload(); } else { if (f) fclose(f); card_close(); memset(&g_room, 0, sizeof g_room); }
        int e = card_error_clear(); if (e) g_rl.err = e;
        log_add("room %-6s NOT loaded: reason %d, error %d, wrong %d, short %d, free %d KB, wanted %d KB\n", name, g_rl.why, g_card.err, g_card.bad - was.bad, g_card.cut - was.cut, g_rl.free >> 10, g_rl.want >> 10);
        if (g_rl.why == 3 || g_rl.why == 5 || g_rl.why == 6 || g_rl.why == 10 || g_rl.why == 12) card_give();     // no memory: the kept files give theirs back
        for (int i = 0; i < 10; i++) swiWaitForVBlank();
    }
    log_write(); return false;
}
