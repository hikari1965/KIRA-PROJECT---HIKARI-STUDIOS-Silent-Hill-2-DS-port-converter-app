// HIKARI DEMAKE KIT - text layers: top-screen stats line over the 3D, bottom-screen stats and
// touch buttons.
#include <stdio.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include "hdk.h"

static PrintConsole s_top, s_bot;
static const char *const s_btn[6] = { "MODE", "LIGHT", "FOG", "<ROOM", "ROOM>", "CULL" };
static const char *const s_modes[CAM_COUNT] = { "ROOM camera", "FLY (viewer)", "WALK follow", "WALK fixed" };


// ---- game layout of the touch screen ----------------------------------------------------------
// nitro:/map/map.hkp = 'HKP1', u16 w, h, ncolors, first palette index (16..), u16 palette[ncolors] (RGB555), w*h pixels.
// nitro:/map/marks.txt: "room x y Label words" (x, y in map pixels): where the position marker sits in each room.
typedef struct { char room[24]; int x, y; char label[24]; } Mark;
static Mark s_mark[40];
static int s_nmark;
static bool s_mapOk;
static int s_mapBg = -1;

void ui_load_map(void) {
    s_nmark = 0;
    FILE *f = fopen("nitro:/map/marks.txt", "r");
    if (f) {
        char line[96];
        while (s_nmark < 40 && fgets(line, sizeof line, f)) {
            Mark *m = &s_mark[s_nmark];
            char lab[40] = "";
            if (sscanf(line, "%23s %d %d %39[^\r\n]", m->room, &m->x, &m->y, lab) >= 3) {
                strncpy(m->label, lab, sizeof m->label - 1); m->label[sizeof m->label - 1] = 0;
                s_nmark++;
            }
        }
        fclose(f);
    }
    f = fopen("nitro:/map/map.hkp", "rb");
    if (!f) return;
    struct { char magic[4]; u16 w, h, ncol, first; } h;
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, "HKP1", 4) || h.w != 128 || h.h > 128 || h.first + h.ncol > 240) { fclose(f); return; }
    u16 pal[256];
    if (fread(pal, 2, h.ncol, f) != h.ncol) { fclose(f); return; }
    for (int i = 0; i < h.ncol; i++) BG_PALETTE_SUB[h.first + i] = pal[i];
    s_mapBg = bgInitSub(3, BgType_Bmp8, BgSize_B8_128x128, 2, 0);       // base 2 = 0x8000 = bank I
    u8 *vram = (u8 *)bgGetGfxPtr(s_mapBg);
    memset(vram, h.first, 128 * 128);
    s_mapOk = fread(vram, 1, h.w * h.h, f) == (size_t)h.w * h.h;
    fclose(f);
    bgSetScale(s_mapBg, 128, 128);                                       // 2x: 128 px -> 256
    bgSetCenter(s_mapBg, 0, 0); bgSetScroll(s_mapBg, 0, 0);
    bgSetPriority(s_mapBg, 3);
    bgUpdate(); videoBgDisableSub(3);                                    // shown by ui_game_refresh, once James has it
}

static const Mark *mark_here(void) {
    for (int i = 0; i < s_nmark; i++) if (!strcmp(s_mark[i].room, g_room.name)) return &s_mark[i];
    return NULL;
}

// text on the touch screen for a game layer; a panel goes to the touch screen, or over the still while a picture is up
static void fine_init(void); static void font_palette(void); static bool font_open(void); static int text_px(const char *t, int len); static void fine_clear(void); static bool fine_text(int x, int row, const char *t, int len);
static void fine_main(bool on);
void ui_touch_clear(void) { consoleSelect(&s_bot); consoleClear(); fine_clear(); ui_map_show(NULL); }
// smooth text at a pixel column, two tile rows high; false: no font
bool ui_touch_fine(int x, int row, const char *t) { return fine_text(x < 0 ? -1 : x, row, t, strlen(t)); }
void ui_touch_text(int row, int col, const char *t) { consoleSelect(&s_bot); printf("\x1b[%d;%dH%.*s", row, col, 32 - col, t); }
bool pic_up(void);
static bool s_page;
void ui_page(const char *t) { void ui_panel(const char *); s_page = true; ui_panel(t); s_page = false; }     // a whole page on the 3D screen
bool g_uiPad;                                                   // the moves of a puzzle below its panel, to tap (pad_key in game.c)
void ui_panel(const char *t) {
    bool top = s_page || pic_up(); consoleSelect(top ? &s_top : &s_bot);
    static int deep = 16;                                       // rows 16 and below belong to messages; a long panel borrows them
    if (top) for (int r = 0; r < deep; r++) printf("\x1b[%d;0H%32s", r, "");
    deep = 16; int r = top ? 1 : 2;
    if (t && font_open()) {                              // columns of the text (two or more blanks) stay where they were, words between are proportional
        int lines = 0, blank = 0; for (const char *c = t; *c; c++) lines += *c == '\n';
        fine_main(top); if (!top) fine_clear();
        for (r = 1; *t && r < 23; ) {
            int n = strcspn(t, "\n"); if (!n) { t++; if (blank++ < 1 || lines < 8) r += lines < 8 ? 2 : 1; continue; } blank = 0;
            int in = strspn(t, " "), px = text_px(t + in, n - in), x = in > 2 ? in * 7 : 8;
            if (x + px > 250 && x > 6) x = px < 244 ? 250 - px : 6;
            if (px > 244) {                                      // too wide: wrapped at a blank
                int k = n; while (k > in && (t[k - 1] != ' ' || text_px(t + in, k - in) > 244)) k--;
                if (k > in) { fine_text(6, r, t + in, k - in); r += 2; t += k; continue; }
            }
            for (int i = in; i < n; ) {
                int e = i; while (e < n && !(t[e] == ' ' && (e + 1 >= n || t[e + 1] == ' ')) && !(e > i && t[e - 1] == ']')) e++;
                int w = text_px(t + i, e - i); if (x + w > 252) x = 252 - w;
                fine_text(x, r, t + i, e - i); x += w; i = e; while (i < n && t[i] == ' ') i++;
                if (i < n && i * 7 > x) x = i * 7;
            }
            r += 2; t += n; if (*t) t++;
        }
        if (top && r > 16) deep = r + 1 > 24 ? 24 : r + 1;
        if (g_uiPad && r <= 17) {
            fine_text(-1, 17, "Up", 2); fine_text(56, 19, "Left", 4); fine_text(-1, 19, "OK", 2); fine_text(170, 19, "Right", 5); fine_text(-1, 21, "Down", 4); fine_text(8, 21, "Back", 4); deep = 24;
        }
        fine_main(false); return;
    }
    while (t && *t && r < (top ? 16 : 22)) {
        int n = strcspn(t, "\n"), w = strspn(t, " "); bool wide = n > 30;
        if (wide) t += w, n -= w;                                    // made for a wider screen: no indent, wrapped at a blank
        while (n > 30 && r < 21) { int k = 30; while (k > 10 && t[k] != ' ') k--; printf("\x1b[%d;1H%.*s", r++, k, t); t += k; n -= k; while (*t == ' ') t++, n--; }
        printf("\x1b[%d;1H%.*s", r++, n > 30 ? 30 : n < 0 ? 0 : n, t); t += n > 0 ? n : 0; if (*t) t++;
    }
}
// the small area map: 32x21 tiles of 4 bit above the last text rows, tiles 352.. of the second tile block (0x6c00-0xbfff), its table at 0x5000 behind the console's letters
static bool s_mapUp;
u16 *ui_map_vram(void) { return (u16 *)0x06206C00; }
void ui_map_show(const u8 *row) {                       // the colour row of every tile, NULL: away
    videoBgDisableSub(3); s_mapUp = false; if (!row) return;
    u16 *t = (u16 *)0x06205000; for (int i = 0; i < 1024; i++) t[i] = i < 672 ? (352 + i) | row[i] << 12 : 0;
    REG_DISPCNT_SUB &= ~7u; REG_BG3CNT_SUB = BG_PRIORITY(3) | BG_MAP_BASE(10) | BG_TILE_BASE(1) | BG_COLOR_16 | BG_32x32; REG_BG3HOFS_SUB = 0; REG_BG3VOFS_SUB = 0; s_mapUp = true; videoBgEnableSub(3);
}
void ui_game_refresh(void) {
    if (g_e.debug) return;
#ifdef HDK_GAME
    if (game_on()) { game_touch_refresh(); return; }
#endif
    consoleSelect(&s_bot);
    consoleClear();
    bool map = script_flag(0) && !g_e.items && s_mapOk;
    if (map) videoBgEnableSub(3); else videoBgDisableSub(3);
    const Mark *m = mark_here();
    if (g_e.items) {
        printf("\x1b[2;2HITEMS");
        printf("\x1b[3;2H-------------------------");
#ifdef HDK_GAME
        int row = game_opening_items(5); if (script_flag(0)) printf("\x1b[%d;2HMap of Silent Hill", row);
#else
        printf("\x1b[5;2HFlashlight");
        if (script_flag(0)) printf("\x1b[6;2HMap of Silent Hill");
#endif
        printf("\x1b[21;2HX: back");
    } else if (!map) {
        if (!ui_touch_fine(8, 22, "Items")) printf("\x1b[21;2HX: items");
    } else {
        printf("\x1b[22;1H%-28.28s", m && m->label[0] ? m->label : "");
    }
}

void ui_game_tick(int frame) {
#ifdef HDK_POSLOG   // diagnostic build: show the walker position (script cm) on the touch screen
    if (!g_e.debug && (frame & 3) == 0) {
        consoleSelect(&s_bot);
        printf("\x1b[0;0H%s %ld %ld a%d    ", g_room.name, (long)((int64_t)g_e.pl.x * 100 >> 12),
               (long)((int64_t)g_e.pl.z * 100 >> 12), (int)(((g_e.pl.angle) & 0x7FFF) * 360 / 32768));
    }
#endif
    #ifdef HDK_GAME
    if (game_on()) return;
#endif
    if (g_e.debug || g_e.items || !s_mapOk || !script_flag(0)) return;
    const Mark *m = mark_here();
    if (!m) return;
    consoleSelect(&s_bot);
    printf("\x1b[%d;%dH%c", (m->y * 2) / 8, (m->x * 2) / 8, (frame & 32) ? ' ' : 'x');
}

void ui_set_debug(bool on) {
    g_e.debug = on;
    if (script_active()) g_e.stats = on;
    consoleSelect(&s_bot);
    consoleClear();
    if (on) videoBgDisableSub(3); else ui_game_refresh();
}

void ui_init(void) {
    videoSetMode(MODE_5_3D);                    // top: 3D on BG0, text on BG1, the drifting fog on BG2 (fogsheet.c)
    videoSetModeSub(MODE_5_2D);                 // sub: text console on BG0, optional 8-bit map bitmap on BG3
    vramSetBankA(VRAM_A_TEXTURE);
    vramSetBankB(VRAM_B_TEXTURE);
    vramSetBankC(VRAM_C_TEXTURE);
    vramSetBankD(VRAM_D_TEXTURE);
    // texture palettes get bank E (64 KB): 4x4 compressed textures carry big block palettes. The
    // top-screen text layer lives in bank G (16 KB: font tiles at 0, map at 14 KB).
    vramSetBankE(VRAM_E_TEX_PALETTE);
    vramSetBankG(VRAM_G_MAIN_BG);
    vramSetBankF(VRAM_F_MAIN_BG_0x06004000);
    vramSetBankH(VRAM_H_SUB_BG);
    vramSetBankI(VRAM_I_SUB_BG_0x06208000);     // map bitmap (128x128, 8 bit)
    consoleInit(&s_top, 1, BgType_Text4bpp, BgSize_T_256x256, 7, 0, true, true);
    bgSetPriority(s_top.bgId, 0);
    bgSetPriority(0, 1);
    consoleInit(&s_bot, 0, BgType_Text4bpp, BgSize_T_256x256, 0, 1, false, true);
    bgSetPriority(s_bot.bgId, 0);
    videoBgDisableSub(3); fine_init();
    s_mapOk = false; ui_load_map();
    if (script_active() && !g_e.debug) ui_game_refresh();
}

void ui_top(const char *line) {
    consoleSelect(&s_top);
    printf("\x1b[0;0H%-32.32s", line);
}

static void button(int i, bool on) {
    int col = (i % 3) * 10 + 1, row = 17 + (i / 3) * 3;
    printf("\x1b[%d;%dH+--------+", row, col);
    printf("\x1b[%d;%dH|%s%-7s|", row + 1, col, on ? "*" : " ", s_btn[i]);
    printf("\x1b[%d;%dH+--------+", row + 2, col);
}

// The text console is slow (a full redraw can take more than a frame), so the bottom screen is
// redrawn one group of lines per call; main calls this every frame.
void ui_bottom(int fps, int cpuLines, int roomIndex, int roomCount) {
    static int step;
    consoleSelect(&s_bot);
    HdkHeader *h = g_room.h;
    u32 *st = g_room.stats;
    switch (step++ % 8) {
    case 0:
        printf("\x1b[0;0HHIKARI DEMAKE KIT %s viewer", HDK_VERSION);
        printf("\x1b[1;0HRoom %d/%d: %-18.18s", roomIndex + 1, roomCount, g_room.name);
        printf("\x1b[2;0HMode: %-12s load %4dms", s_modes[g_e.mode], g_room.loadMs);
        if (g_e.mode == CAM_ROOM) printf("\x1b[2;18Hr%-2d %s", g_e.road, g_e.ctl2d ? "2D" : "  ");
        printf("\x1b[3;0H------------------------------");
        break;
    case 1:
        printf("\x1b[4;0Hfps %2d   cpu %3d/263 lines   ", fps, cpuLines);
        printf("\x1b[5;0Hpolys hw %4d/2048 sent %4d ", g_rs.hwPolys, g_rs.drawTris);
        break;
    case 2:
        printf("\x1b[6;0Hverts hw %4d/6144 lit%5d/%3d", g_rs.hwVerts, g_rs.litVerts, g_rs.lightLines);
        printf("\x1b[7;0Hchunks drawn %3d view-cut %3d", g_rs.visChunks, g_rs.frustumCut);
        break;
    case 3:
        printf("\x1b[8;0H  budget-cut %3d  budget %4d ", g_rs.budgetCut, g_rs.budget);
        printf("\x1b[9;0Htex VRAM %3luK pal %2luK (%lu)  ", (unsigned long)g_room.texBytes / 1024,
               (unsigned long)g_room.palBytes / 1024, (unsigned long)h->tex_count);
        break;
    case 4: {
        struct mallinfo mi = mallinfo();
        int heapUsed = mi.uordblks / 1024;
        int heapFree = ((getHeapLimit() - getHeapEnd()) + mi.fordblks) / 1024;
        printf("\x1b[10;0HRAM rm%4luK hp%4dK free%4dK", (unsigned long)g_room.resident / 1024, heapUsed, heapFree);
        if (g_room.streaming)
            printf("\x1b[11;0Hstream %4luK in %4lu ld %3lu out", (unsigned long)g_room.streamBytes / 1024,
                   (unsigned long)g_room.streamLoads, (unsigned long)g_room.streamEvict);
        else
            printf("\x1b[11;0Hlists resident (no streaming)  ");
        break;
    }
    case 5:
        printf("\x1b[12;0Hsrc %6lu tris -> DS %5lu   ", (unsigned long)st[ST_ORIG_TRIS], (unsigned long)st[ST_DS_TRIS]);
        printf("\x1b[13;0Hsrc tex %5luK -> DS %4luK  ", (unsigned long)st[ST_ORIG_TEXB] / 1024,
               (unsigned long)(st[ST_DS_TEXB] + st[ST_DS_PALB]) / 1024);
        printf("\x1b[14;0Hpos%5ld %5ld %5ld a%3d",
               (long)((g_e.mode == CAM_FLY ? g_e.fly.x : g_e.pl.x) * 100 >> 12),
               (long)((g_e.mode == CAM_FLY ? g_e.fly.y : g_e.pl.y) * 100 >> 12),
               (long)((g_e.mode == CAM_FLY ? g_e.fly.z : g_e.pl.z) * 100 >> 12),
               (int)(((g_e.mode == CAM_FLY ? g_e.fly.angle : g_e.pl.angle) & 0x7FFF) * 360 / 32768));
        break;
    case 6:
#ifdef HDK_STATBAR
    {   // machine-readable stats for the test harness: rows 15-16, '#' = 1 bit, LSB first:
        // fps 7, hw polys 12, hw verts 13, VRAM KB 10, room RAM KB 12, load ms/8 10
        u32 v[6] = { (u32)fps, (u32)g_rs.hwPolys, (u32)g_rs.hwVerts, (g_room.texBytes + g_room.palBytes) / 1024,
                     (g_room.resident + g_room.streamBytes) / 1024, (u32)g_room.loadMs / 8 };
        const int bits[6] = { 7, 12, 13, 10, 12, 10 };
        char bits64[65];
        int p = 0;
        for (int i = 0; i < 6; i++)
            for (int b = 0; b < bits[i]; b++, p++) bits64[p] = ((v[i] >> b) & 1) ? '#' : '.';
        bits64[64] = 0;
        // 31 per row so the console never wraps: bits 0-30 row 15, 31-61 row 16, 62-63 row 23
        printf("\x1b[15;0H%.31s", bits64);
        printf("\x1b[16;0H%.31s", bits64 + 31);
        printf("\x1b[23;0H%.2s", bits64 + 62);
    }
#endif
        break;
    default:
        button(BTN_MODE, false);
        button(BTN_LIGHT, g_e.light);
        button(BTN_FOG, g_e.fog);
        button(BTN_PREV, false);
        button(BTN_NEXT, false);
        button(BTN_CULL, g_e.cull);
        break;
    }
}

int ui_touch(int px, int py) {
    int col = px / 8, row = py / 8;
    if (row < 17 || row > 22) return -1;
    int bx = (col - 1) / 10;
    if (col < 1 || bx > 2) return -1;
    return bx + ((row - 17) / 3) * 3;
}

// ---- proportional caption font (nitro:/font/sub.fnt from tools/mkfont.py), drawn as custom tiles -------
// Each text line is 16 px high = 2 tile rows x 32 tiles, rendered into 4-bit tiles in the free part of the
// text layer's tile memory (tiles 256..447, palette 14: 0 clear, 1 black .. 15 cream) and put on the map.
#define POOL_TILE 256
static u8 *s_fnt; static int s_fh, s_fbase, s_ffirst, s_fcount;
static const u8 *s_fadv; static const u8 *s_fbmp[96];

static bool font_open(void) {
    if (s_fnt) return true;
    static bool tried;
    if (tried) return false;
    tried = true;
    FILE *f = fopen("nitro:/font/sub.fnt", "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    s_fnt = malloc(n);
    if (!s_fnt || fread(s_fnt, 1, n, f) != (size_t)n || memcmp(s_fnt, "HFNT", 4)) { fclose(f); free(s_fnt); s_fnt = NULL; return false; }
    fclose(f);
    s_fh = s_fnt[4]; s_fbase = s_fnt[5]; s_ffirst = s_fnt[6]; s_fcount = s_fnt[7];
    s_fadv = s_fnt + 8;
    const u8 *g = s_fnt + 8 + s_fcount;
    for (int i = 0; i < s_fcount && i < 96; i++) { s_fbmp[i] = g; g += s_fadv[i] * s_fh; }
    return true;
}

static int glyph_of(unsigned char c) { return (c >= s_ffirst && c < s_ffirst + s_fcount) ? c - s_ffirst : '?' - s_ffirst; }
static int text_px(const char *t, int len) { int w = 0; for (int i = 0; i < len; i++) w += s_fadv[glyph_of((unsigned char)t[i])]; return w; }

int ui_glyph(unsigned char c, const u8 **bmp, int *h) { if (!font_open()) return 0; int g = glyph_of(c); *bmp = s_fbmp[g]; *h = s_fh; return s_fadv[g]; }
static void font_palette(void) {
    for (int i = 1; i < 16; i++) {
        int k = (i - 1) * 255 / 14;                    // black -> cream
        BG_PALETTE[14 * 16 + i] = RGB15(k * 31 / 255, k * 30 / 255, k * 27 / 255);
    }
    BG_PALETTE[14 * 16] = 0;
}

// the same font on the touch screen: text layer BG1 of its own (map at 0x800, tiles 128..511 and 768..1023 of the 32 KB bank H; the console keeps its
// map at 0 and its letters at tile 512); tiles are only spent where there is ink. Colours: sub palette 0 (the maps use 16..239).
static int s_fineTileOf[2] = { 1024, 512 };          // sub, main
#define s_fineTile s_fineTileOf[s_fineMain]
static bool s_fineMain; static u16 *s_fineMap;
// over a picture the panel goes to the main text layer: its tiles 512..1023 are the fog sheet's memory, given back when the picture closes
static bool s_lent; void fogsheet_load(void);
static void fine_main(bool on) { s_fineMain = on; if (on) { font_palette(); s_fineTile = 512; s_lent = true; } }
void ui_panel_end(void) {
    if (!s_lent) return;
    consoleSelect(&s_top); for (int r = 0; r < 24; r++) printf("\x1b[%d;0H%32s", r, "");
    s_lent = false; fogsheet_load();
}
void ui_logo(void) {                                    // the title's lettering on the upper screen: tiles 512.. of the text layer, colours 10 and 11
    FILE *f = fopen("nitro:/pic/title.lgo", "rb"); if (!f) return;
    char m[4]; u32 n = 0; u16 pal[32]; static u16 map[768]; fread(m, 4, 1, f); fread(&n, 4, 1, f); fread(pal, 2, 32, f); fread(map, 2, 768, f);
    vu16 *g = (vu16 *)s_top.fontBgGfx + 512 * 16; for (u32 i = 0; i < n && i < 512; i++) { u16 t[16]; if (fread(t, 32, 1, f) != 1) break; for (int k = 0; k < 16; k++) *g++ = t[k]; }
    fclose(f); s_lent = true; swiWaitForVBlank(); for (int i = 0; i < 32; i++) BG_PALETTE[160 + i] = pal[i];
    for (int i = 0; i < 768; i++) ((u16 *)s_top.fontBgMap)[i] = 512 + (map[i] & 511) + (map[i] & 0x8000 ? 11 << 12 : 10 << 12);
}
static void fine_clear(void) {
    if (!s_fineMap) return;
    dmaFillHalfWords(128, s_fineMap, 2048); s_fineTile = 129;
}
static void fine_init(void) {
    int bg = bgInitSub(1, BgType_Text4bpp, BgSize_T_256x256, 1, 0); bgSetPriority(bg, 0); s_fineMap = bgGetMapPtr(bg);
    dmaFillHalfWords(0, bgGetGfxPtr(bg) + 128 * 16, 32); fine_clear();
    for (int i = 1; i < 16; i++) { int k = (i - 1) * 31 / 14; BG_PALETTE_SUB[i] = RGB15(k, k * 30 / 31, k * 27 / 31); }
}
static bool fine_text(int x0, int row, const char *t, int len) {
    if ((!s_fineMain && !s_fineMap) || !font_open() || row < 0 || row > 22) return false;
    static u8 px[16][256]; memset(px, 0, sizeof px); if (x0 < 0) x0 = (256 - text_px(t, len)) / 2;
    for (int pass = 0; pass < 2; pass++) for (int i = 0, x = x0; i < len; i++) {
        int g = glyph_of((unsigned char)t[i]), adv = s_fadv[g]; const u8 *b = s_fbmp[g];
        for (int gy = 0; gy < s_fh; gy++) for (int gx = 0; gx < adv; gx++) {
            int a = b[gy * adv + gx], X = x + gx + !pass, Y = gy + 1 + !pass; if (a < 16 || X < 0 || X > 255 || Y > 15) continue;
            int lv = pass ? 1 + (a * 14 + 127) / 255 : 1; if (px[Y][X] < lv) px[Y][X] = lv;
        }
        x += adv;
    }
    vu32 *gfx = s_fineMain ? (vu32 *)s_top.fontBgGfx : (vu32 *)BG_TILE_RAM_SUB(0); u16 *map = s_fineMain ? (u16 *)s_top.fontBgMap : s_fineMap; int pal = s_fineMain ? 14 << 12 : 0;
    for (int tr = 0; tr < 2; tr++) for (int tc = 0; tc < 32; tc++) {
        u32 v[8], any = 0; for (int y = 0; y < 8; y++) { v[y] = 0; for (int x = 0; x < 8; x++) v[y] |= (u32)px[tr * 8 + y][tc * 8 + x] << (4 * x); any |= v[y]; }
        if (!any) continue;
        u16 *m = &map[(row + tr) * 32 + tc]; int n = *m & 1023; if (s_fineMain ? n < 512 : n == 128) { if (!s_fineMain && s_fineTile == 512) s_fineTile = 768; if (s_fineTile > (s_mapUp && !s_fineMain ? 863 : 1023)) return true; n = s_fineTile++; *m = n | pal; for (int y = 0; y < 8; y++) gfx[n * 8 + y] = v[y]; }
        else for (int y = 0; y < 8; y++) { u32 o = gfx[n * 8 + y]; for (int x = 0; x < 32; x += 4) if (!(o >> x & 15)) o |= v[y] & 15u << x; gfx[n * 8 + y] = o; }      // two words share a tile
    }
    return true;
}

// draw one line (t, len) as tile row pair `line` (0..2, rows 18+2*line) ; solid = black box behind
static int s_solidIdx = 1;                      // palette level of the box behind a line (1 = black; menus use a grey bar)
static void draw_line_px(const char *t, int len, int line, bool center, bool solid, int row0) {
    static u8 px[16][256];
    memset(px, solid ? s_solidIdx : 0, sizeof px);
    int w = text_px(t, len);
    int x0 = center ? (256 - w) / 2 : 6;
    for (int pass = 0; pass < 2; pass++) {
        int x = x0;
        for (int i = 0; i < len; i++) {
            int g = glyph_of((unsigned char)t[i]), adv = s_fadv[g];
            const u8 *b = s_fbmp[g];
            for (int gy = 0; gy < s_fh; gy++) for (int gx = 0; gx < adv; gx++) {
                int a = b[gy * adv + gx];
                if (a < 16) continue;
                int X = x + gx + (pass == 0 ? 1 : 0), Y = gy + 1 + (pass == 0 ? 1 : 0);
                if (X < 0 || X > 255 || Y > 15) continue;
                if (pass == 0) { if (px[Y][X] < 1) px[Y][X] = 1; }
                else { int lv = 1 + (a * 14 + 127) / 255; if (lv < 8 && solid) lv = lv + s_solidIdx; if (px[Y][X] < lv) px[Y][X] = lv; }
            }
            x += adv;
        }
    }
    u32 *tiles = (u32 *)s_top.fontBgGfx;
    u16 *map = (u16 *)s_top.fontBgMap;
    for (int tr = 0; tr < 2; tr++) for (int tc = 0; tc < 32; tc++) {
        int tile = POOL_TILE + line * 64 + tr * 32 + tc;
        for (int y = 0; y < 8; y++) {
            u32 v = 0;
            for (int x = 0; x < 8; x++) v |= (u32)(px[tr * 8 + y][tc * 8 + x] & 15) << (4 * x);
            tiles[tile * 8 + y] = v;
        }
        map[(row0 + tr) * 32 + tc] = (u16)(tile | (14 << 12));
    }
}

// wrap `text` ('|' = new line) into lines of at most maxpx; fills up to 3 lines; *rest = what did not fit (or NULL)
static int wrap_px(const char *text, int maxpx, const char *ls[3], int ll[3], int first, const char **rest) {
    int n = first;
    const char *p = text;
    while (*p && n < 3) {
        const char *ls0 = p, *end = p, *q = p;
        bool forced = false;
        for (;;) {
            const char *w = q; while (*w && *w != ' ' && *w != '|') w++;
            if (end > ls0 && text_px(ls0, (int)(w - ls0)) > maxpx) break;      // next word does not fit
            end = w; q = w;
            if (*q == '|') { forced = true; break; }
            if (!*q) break;
            q++;                                                            // skip the space
        }
        ls[n] = ls0; ll[n] = (int)(end - ls0); n++;
        p = end;
        if (forced) p++;
        else while (*p == ' ') p++;
    }
    *rest = *p ? p : NULL;
    return n;
}

// dialogue box / captions: bottom of the top-screen text layer (over the 3D)
static const char *dialog_draw(const char *speaker, const char *text, bool prompt) {
    consoleSelect(&s_top);
    for (int r = 16; r < 24; r++) printf("\x1b[%d;0H%32s", r, "");
    if (font_open()) {
        font_palette();
        const char *ls[3]; int ll[3]; int n = 0;
        char spk[40];
        bool hasSpk = prompt && speaker && *speaker;
        if (hasSpk) { snprintf(spk, sizeof spk, "%.30s:", speaker); ls[0] = spk; ll[0] = (int)strlen(spk); n = 1; }
        const char *rest = NULL;
        n = wrap_px(text, 236, ls, ll, n, &rest);
        int top = 3 - n;                                   // lines are bottom aligned (rows 18..23)
        for (int i = 0; i < n; i++) draw_line_px(ls[i], ll[i], i, !prompt, prompt, 18 + (top + i) * 2);
        if (prompt) printf("\x1b[%d;29H%s", 23, rest ? "..." : "(A)");
        return rest;
    }
    printf("\x1b[17;0H--------------------------------");
    int row = 18;
    if (speaker && *speaker && prompt) printf("\x1b[%d;0H%.30s:", row++, speaker);
    char line[33];
    int n = 0;
    const char *p = text;
    while (*p && row < 23) {
        const char *w = p;                       // next word
        while (*w && *w != ' ' && *w != '|') w++;
        int len = (int)(w - p);
        if (n && n + 1 + len > 32) { line[n] = 0; printf("\x1b[%d;0H%s", row++, line); n = 0; }
        if (row >= 23) break;
        if (n) line[n++] = ' ';
        for (int i = 0; i < len && n < 32; i++) line[n++] = p[i];
        p = w;
        if (*p == '|') { line[n] = 0; printf("\x1b[%d;0H%s", row++, line); n = 0; p++; }
        else if (*p == ' ') p++;
    }
    if (n && row < 23) { line[n] = 0; printf("\x1b[%d;0H%s", row, line); }
    if (prompt) printf("\x1b[23;29H(A)");
    return NULL;
}

const char *ui_dialog(const char *speaker, const char *text) { return dialog_draw(speaker, text, true); }
void ui_caption(const char *speaker, const char *text) { dialog_draw(speaker, text, false); }

int ui_caption_rest(const char *text, const char **rest) { *rest = dialog_draw(NULL, text, false); return 0; }

// menu helpers: whole top screen as a text page
void ui_menu_clear(void) {
    consoleSelect(&s_top); s_fineTileOf[1] = 512;
    for (int r = 0; r < 24; r++) printf("\x1b[%d;0H%32s", r, "");
    if (pic_up()) return;                         // a picture lies over the console's memory: clearing would draw a stripe into it
    consoleSelect(&s_bot);
    consoleClear(); fine_clear();
}
// a list of options on the touch screen (a picture is on the other one): drawn once, afterwards only the colours of the rows change
static int s_listN, s_listStep;
void ui_list_mark(int cur) {
    u16 *map = (u16 *)s_top.fontBgMap; consoleSelect(&s_top);
    for (int i = 0; i < s_listN; i++) {
        int r = 5 + i * s_listStep;
        for (int k = 0; k < 64; k++) { u16 *m = &map[r * 32 + k]; if ((*m & 1023) >= 512) *m = (*m & 0x0fff) | (i == cur ? 14 : (k & 31) < 2 ? 12 : 13) << 12; }
    }
}
void ui_list_draw(const char *title, const char *const *lab, int n, int cur, const char *left, const char *right) {
    ui_menu_clear(); s_listN = n; s_listStep = n > 5 ? 2 : n > 3 ? 3 : 4; if (!font_open()) return;
    fine_main(true); fine_text(-1, 1, title, strlen(title)); s_lent = true;
    for (int i = 0; i < n; i++) { fine_text(5, 5 + i * s_listStep, ">", 1); fine_text(18, 5 + i * s_listStep, lab[i], strlen(lab[i])); }      // the marker is always there: black (palette 12) on the rows not chosen
    if (left && *left) fine_text(10, 21, left, strlen(left));
    if (right && *right) fine_text(246 - text_px(right, strlen(right)), 21, right, strlen(right));
    fine_main(false); s_fineTileOf[1] = 1024;
    for (int i = 1; i < 16; i++) { int k = (i - 1) * 13 / 14; BG_PALETTE[13 * 16 + i] = RGB15(k, k, k * 27 / 31); BG_PALETTE[12 * 16 + i] = 0; }
    ui_list_mark(cur);
}
// what a tap means: 0..n-1 a row, -1 the word below left, -2 the word below right, -9 nothing
int ui_list_touch(int x, int y) {
    if (y >= 160) return x < 100 ? -1 : x > 156 ? -2 : -9;
    int y0 = s_listStep == 2 ? 40 : 34, r = (y - y0) / (s_listStep * 8); return y >= y0 && r < s_listN ? r : -9;
}
// the same kind of list on the touch screen while the 3D picture stays on the other one (pause). Palette 15 (dim) of the touch screen is borrowed from
// the console and given back by ui_pause_end; the marker's cells of the rows not chosen are taken out of the map
static u16 s_palKeep[16], s_markCell[8][4]; static bool s_palLent;
void ui_pause_mark(int cur) {
    if (!s_fineMap) return;
    for (int i = 0; i < s_listN && i < 8; i++) for (int k = 0; k < 64; k++) {
        u16 *m = &s_fineMap[(5 + i * 2) * 32 + k];
        if ((k & 31) < 2) *m = i == cur ? s_markCell[i][(k & 31) + k / 32 * 2] : 128;
        else if ((*m & 1023) >= 129) *m = (*m & 0x0fff) | (i == cur ? 0 : 15) << 12;
    }
}
void ui_pause_draw(const char *title, const char *const *lab, int n, int cur) {
    ui_touch_clear(); s_listN = n; s_listStep = 2; if (!s_fineMap) return;
    if (!s_palLent) { s_palLent = true; for (int i = 0; i < 16; i++) s_palKeep[i] = BG_PALETTE_SUB[240 + i]; }
    for (int i = 1; i < 16; i++) { int k = (i - 1) * 13 / 14; BG_PALETTE_SUB[240 + i] = RGB15(k, k, k * 27 / 31); }
    fine_text(-1, 1, title, strlen(title));
    for (int i = 0; i < n && i < 8; i++) {
        fine_text(5, 5 + i * 2, ">", 1); fine_text(18, 5 + i * 2, lab[i], strlen(lab[i]));
        for (int k = 0; k < 4; k++) s_markCell[i][k] = s_fineMap[(5 + i * 2 + k / 2) * 32 + (k & 1)];
    }
    ui_pause_mark(cur);
}
void ui_pause_end(void) { ui_touch_clear(); if (s_palLent) { s_palLent = false; for (int i = 0; i < 16; i++) BG_PALETTE_SUB[240 + i] = s_palKeep[i]; } }
static int s_typeBudget = 100000;      // typewriter reveal: characters still allowed to appear
void ui_type_set(int chars) { s_typeBudget = chars; }
// paper = cream sheet with dark ink on the touch screen (save-file typewriter)
void ui_paper(bool on) {
    BG_PALETTE[0] = on ? RGB15(28, 26, 20) : 0;
    BG_PALETTE[255] = on ? RGB15(4, 2, 1) : RGB15(31, 31, 31);
    if (on) { glClearFogEnable(false); glClearColor(28, 26, 20, 31); }
}
void ui_menu_print(int row, int col, const char *text, bool center) {
    consoleSelect(&s_top);
    if (s_typeBudget >= 10000 && row < 23 && font_open()) {
        for (int r = row; r < row + 2; r++) printf("\x1b[%d;0H%32s", r, "");
        int keep = s_fineTileOf[1]; fine_main(true); s_fineTile = keep > 900 ? 512 : keep; fine_text(center ? -1 : col * 8, row, text, strlen(text)); fine_main(false); return;
    }
    int n = (int)strlen(text); if (n > 32) n = 32;
    if (center) col = (32 - n) / 2;
    int m = n < s_typeBudget ? n : s_typeBudget; if (m < 0) m = 0;
    s_typeBudget -= n;
    if (m > 0) printf("\x1b[%d;%dH%.*s", row, col, m, text);
}

// serif menu line (pool lines 0..2): text at tile rows row0..row0+1, optional highlight bar (selected file)
bool ui_menu_line(int line, int row0, const char *text, bool center, bool solid) {
    if (!font_open()) return false;
    consoleSelect(&s_top);
    font_palette();
    s_solidIdx = 4; draw_line_px(text, (int)strlen(text), line, center, solid, row0); s_solidIdx = 1;
    return true;
}

void ui_dialog_clear(void) {
    consoleSelect(&s_top);
    for (int r = 17; r < 24; r++) printf("\x1b[%d;0H%32s", r, "");
}
