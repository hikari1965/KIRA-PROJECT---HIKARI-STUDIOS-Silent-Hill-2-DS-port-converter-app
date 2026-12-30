// HIKARI DEMAKE KIT engine - movie player (.hkm from converter/hdkmovie.py). GPL-3.0-or-later.
// Plays on the sub-screen engine as a 2x scaled RGB555 bitmap and swaps the LCDs so it shows on the top screen.
// Audio: nitro:/audio/<name>.hda (HDKA, same file the `sound` command plays) starts with the video.
// Format: 'HKM1', u16 w, u16 h, u16 fps, u16 0, u32 nframes, then nframes * (w*h u16 pixels, bit 15 set).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdk.h"
#include "mpeg1.h"

extern volatile int g_vbl;
typedef struct { char magic[4]; u16 w, h, fps, pad; u32 nframes; } HkmHeader;

void script_sub_begin(const char *name); void script_sub_tick(void); void script_sub_end(void);
// HKM4 (converter/hdkmpeg.py): MPEG-1 pictures at the full 256x192, one palette and colour cube per scene, 8-bit pixels in banks H and I
#ifdef HDK_EVLOG
int g_m1late; u32 g_m1sum[4], g_m1n; int g_m1us[4];                                         // slowest picture: read, decode, colours, copy (test builds)
#define TICK(i, t) { u32 z_ = cpuGetTiming(); int u_ = timerTicks2usec(z_ - t); if (u_ > g_m1us[i]) g_m1us[i] = u_; g_m1sum[i] += u_; t = z_; }
#else
#define TICK(i, t)
#endif
static bool movie_mpeg(FILE *f, const char *name) {
    struct { u16 w, h, fps, pad; u32 n, big; } h; if (fread(&h, sizeof h, 1, f) != 1 || h.w != 256 || h.h != 192 || !h.fps) return false;
    enum { COL = 512 + 512 + 512 + 16384 };
    u8 *col = mem_need(32, COL), *buf = mem_need(32, h.big + 32), *px = mem_need(32, 256 * 192); bool ok = col && buf && px && m1_open(256, 192);
    if (ok) {
        memset(px, 0, 256 * 192);
        { extern void fogsheet_off(void); fogsheet_off(); }
        videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE); vramSetBankH(VRAM_H_SUB_BG); vramSetBankI(VRAM_I_SUB_BG_0x06208000);
        int bg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0); bgSetPriority(bg, 0); bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
        u16 *vram = bgGetGfxPtr(bg); dmaFillHalfWords(0, vram, 256 * 192); BG_PALETTE_SUB[0] = 0x8000;
        u32 room3d = REG_DISPCNT & DISPLAY_BG0_ACTIVE; swiWaitForVBlank(); REG_DISPCNT &= ~DISPLAY_BG0_ACTIVE;      // no room behind a film
        lcdSwap(); script_sub_begin(name); audio_play(name);
        int v0 = g_vbl;
#ifdef HDK_EVLOG
        cpuStartTiming(2); g_m1late = 0; memset(g_m1us, 0, sizeof g_m1us); memset(g_m1sum, 0, sizeof g_m1sum); g_m1n = h.n;
#endif
        for (u32 i = 0; i < h.n; i++) {
            u32 r; if (fread(&r, 4, 1, f) != 1) break;
            bool cut = r >> 31; r &= 0x7fffffff; if (r > h.big) break;
            int due = v0 + (int)(i * 60 / h.fps); u32 t0 = 0;
#ifdef HDK_EVLOG
            t0 = cpuGetTiming();
#endif
            if (cut && fread(col, 1, COL, f) != COL) break;
            if (fread(buf, 1, r, f) != r) break;
            TICK(0, t0) audio_update();
            m1_frame(buf, r); if (cut) m1_all();
            TICK(1, t0)
            if (g_vbl > due + 4 && !cut) {                  // behind the sound: decode on, show the next one
#ifdef HDK_EVLOG
                g_m1late++;
#endif
                audio_update(); continue;
            }
            m1_show(px, col + 1536, (u16 *)(col + 512), (u16 *)(col + 1024)); DC_FlushRange(px, 256 * 192);
            TICK(2, t0)
            do { audio_update(); swiWaitForVBlank(); } while (g_vbl < due);
#ifdef HDK_EVLOG
            t0 = cpuGetTiming();
#endif
            if (cut) for (int k = 0; k < 256; k++) BG_PALETTE_SUB[k] = ((u16 *)col)[k];
            dmaCopyWords(3, px, vram, 256 * 192);
            TICK(3, t0)
            script_sub_tick(); scanKeys(); if (keysDown() & (KEY_A | KEY_B | KEY_START)) break;
        }
#ifdef HDK_EVLOG
        cpuEndTiming();
#endif
        audio_stop(); script_sub_end(); lcdSwap(); REG_DISPCNT |= room3d;
    }
    m1_close(); free(px); free(buf); free(col); if (ok) ui_init();
#ifdef HDK_EVLOG
    { char l[40]; if (!g_m1n) g_m1n = 1; snprintf(l, sizeof l, "M1 n%lu late%d rd%d dec%d", g_m1n, g_m1late, g_m1us[0], g_m1us[1]); ui_touch_text(16, 0, l);
      snprintf(l, sizeof l, "col%d cp%d av %lu %lu %lu", g_m1us[2], g_m1us[3], g_m1sum[0] / g_m1n, g_m1sum[1] / g_m1n, g_m1sum[2] / g_m1n); ui_touch_text(17, 0, l); }
#endif
    return ok;
}
bool movie_play(const char *name) {
#ifdef HDK_GAME
    loading_stop();
#endif
    still_drop();
#ifdef HDK_GAME
    sfx_ds_stop(SE_START);                              // a film ends the sound of the start (as on the PC)
#endif
#ifdef HDK_PT
    return true;                                       // the automatic player skips films
#endif
    char path[64];
    const char *film = name;                             // the four endings: one film, each with its own song (audio/<name>.hda)
    if (!strcmp(name, "end_mria") || !strcmp(name, "end_rbrt") || !strcmp(name, "end_scde") || !strcmp(name, "ending")) film = "end";
    snprintf(path, sizeof path, "nitro:/movie/%s.hkm", film);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    setvbuf(f, NULL, _IOFBF, 16 * 1024);
    { char m[4]; if (fread(m, 4, 1, f) == 1 && !memcmp(m, "HKM4", 4)) { bool r = movie_mpeg(f, name); fclose(f); return r; } fseek(f, 0, SEEK_SET); }
    HkmHeader h;
    if (fread(&h, sizeof h, 1, f) != 1 || (memcmp(h.magic, "HKM1", 4) && memcmp(h.magic, "HKM2", 4)) || h.w > 128 || h.h > 128 || !h.fps || !h.nframes) { fclose(f); return false; }
    bool pal8 = !memcmp(h.magic, "HKM2", 4);              // HKM2: 256-colour palette after the header, 8-bit frames (half the size)
    static u16 pal[256];
    if (pal8 && fread(pal, 2, 256, f) != 256) { fclose(f); return false; }
    size_t fsz = (size_t)h.w * h.h * (pal8 ? 1 : 2);
    u16 *buf = mem_need(4, fsz);
    if (!buf) { fclose(f); return false; }

    { extern void fogsheet_off(void); fogsheet_off(); }
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
    vramSetBankH(VRAM_H_SUB_BG);
    int bg = pal8 ? bgInitSub(3, BgType_Bmp8, BgSize_B8_128x128, 0, 0) : bgInitSub(3, BgType_Bmp16, BgSize_B16_128x128, 0, 0);
    if (pal8) dmaCopy(pal, BG_PALETTE_SUB, 512);
    bgSetScale(bg, h.w, h.w);                           // zoom = 256 / width (128 -> 2x, 64 -> 4x)
    bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0);
    u16 *vram = bgGetGfxPtr(bg);
    memset(vram, 0, 128 * 128 * (pal8 ? 1 : 2));
    lcdSwap();                                           // sub engine on the top screen
    script_sub_begin(name);
    audio_play(name);

    int v0 = g_vbl;
    for (u32 i = 0; i < h.nframes; i++) {
        if (fread(buf, 1, fsz, f) != fsz) break;
        int due = v0 + (int)(i * 60 / h.fps);
        while (g_vbl < due) { audio_update(); swiWaitForVBlank(); }   // wait for the frame's time (stays in step)
        if (pal8) for (int y = 0; y < h.h; y++) dmaCopy((u8 *)buf + y * h.w, (u8 *)vram + y * 128, h.w);
        else for (int y = 0; y < h.h; y++) dmaCopy(buf + y * h.w, vram + y * 128, h.w * 2);
        bgUpdate();
        audio_update();
        script_sub_tick();
        scanKeys();
        if (keysDown() & (KEY_A | KEY_B | KEY_START)) break;
    }
    audio_stop();
    script_sub_end();
    lcdSwap();
    free(buf); fclose(f);
    ui_init();                                           // text consoles back
    return true;
}

// ---- still pictures (.pic from tools/mkpic.py): 'HPIC', u16 w, u16 h, 256 x u16 palette (RGB555), w*h 8-bit pixels
static bool s_picUp, s_picLow; static int s_picBg;        // low: on the touch screen (the main menu), the screens are not exchanged
bool pic_up(void) { return s_picUp; }
void pic_hide(void); void ui_logo(void); void ui_menu_clear(void);
static bool s_picTouch;                                 // the still lies on the touch screen (puzzles), the text above it
bool pic_low(void) { return s_picUp && s_picTouch; }
static bool touch_still(const char *n) {
    static const char *const t[] = { "apt_clock_open", "apt_p_desk_coin", "apt_p_safe_close", "hsp_p_box", "hsp_p_panel", "hsp_p_quiz", "hsp_p_h_elevator", "hsp_p_h_elevator_2", "htl_p_htl_elevator", "htl_p_htl_elevator_2", "htl_p_trank", "dls_p_panelrun", "add_p_teien" };
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(n, t[i])) return true;
    return false;
}
bool pic_show(const char *name) {
#ifdef HDK_GAME
    loading_stop();
#endif
    still_drop();
    char path[64];
    snprintf(path, sizeof path, "nitro:/pic/%s.pic", name);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    u16 pal[256];
    u16 w, h;
    char magic[4]; fseek(f, 0, SEEK_SET);
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "HPIC", 4) || fread(&w, 2, 1, f) != 1 || fread(&h, 2, 1, f) != 1 ||
        w != 256 || h > 192 || fread(pal, 2, 256, f) != 256) { fclose(f); return false; }
    if (s_picLow) { for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = 0x8000; ui_menu_clear(); s_picLow = false; swiWaitForVBlank(); lcdSwap(); }      // from the menu to a still on the upper screen
    { bool low = touch_still(name); if (s_picUp && low != s_picTouch) { for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = 0x8000; swiWaitForVBlank(); lcdSwap(); } s_picTouch = low; }
    u8 *px = s_picUp ? memalign(32, 256 * 192) : NULL;            // a picture is up already: read the new one first, then change it between two frames
    if (px) {
        memset(px + 256 * h, 0, 256 * (192 - h)); fread(px, 256, h, f); fclose(f); DC_FlushRange(px, 256 * 192); for (int i = 0; i < 256; i++) pal[i] |= 0x8000;
        u16 *to = bgGetGfxPtr(s_picBg); swiWaitForVBlank(); dmaCopyHalfWords(3, px, to, 256 * 192); for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = pal[i]; free(px); return true;
    }
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
    vramSetBankH(VRAM_H_SUB_BG);
    vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    int bg = s_picBg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    bgSetPriority(bg, 0);
    bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
    u8 *vram = (u8 *)bgGetGfxPtr(bg);
    static u16 row[128];
    for (int y = 0; y < 192; y++) dmaFillHalfWords(0, vram + y * 256, 256);   // VRAM takes 16/32-bit writes only
    for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = pal[i] | 0x8000;
    for (int y = 0; y < h; y++) { if (fread(row, 1, 256, f) != 256) break; for (int x = 0; x < 128; x++) ((u16 *)vram)[y * 128 + x] = row[x]; }
    fclose(f);
    if (!s_picUp) { if (!s_picTouch) lcdSwap(); s_picUp = true; }
    return true;
}

// a 256x192 picture that is already in RAM (the area maps)
void pic_raw(const u8 *px, const u16 *pal) {
    still_drop();
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE); vramSetBankH(VRAM_H_SUB_BG); vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    int bg = s_picBg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0); bgSetPriority(bg, 0);
    bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
    u16 *v = (u16 *)bgGetGfxPtr(bg); const u16 *q = (const u16 *)px;
    for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = pal[i] | 0x8000;
    for (int i = 0; i < 128 * 192; i++) v[i] = q[i];
    if (!s_picUp || s_picTouch) { lcdSwap(); s_picUp = true; } s_picTouch = false;
}

// ---- the main menu (tools/mkmenu.py): the logo on the upper screen, one page of rows on the touch screen. Each row has its own colours, two sets of them:
// moving the cursor writes 57 colours a row and nothing else
static u16 s_mnPal[2][256]; static struct { u16 n, top, dy, col; } s_mn;
void menu_page_mark(int cur) { swiWaitForVBlank(); for (int i = 0; i < s_mn.n; i++) { const u16 *p = s_mnPal[i != cur]; for (int k = 24 + i * s_mn.col, e = k + s_mn.col; k < e; k++) BG_PALETTE_SUB[k] = p[k]; } }
int menu_page_touch(int x, int y, bool back) { if (back && y >= 168 && x < 90) return -1; int r = y < s_mn.top ? -9 : (y - s_mn.top) / s_mn.dy; return r < s_mn.n ? r : -9; }
bool menu_page(const char *name, int cur) {
    char path[48]; snprintf(path, sizeof path, "nitro:/pic/%s.mnu", name); FILE *f = fopen(path, "rb"); if (!f) return false;
    char m[4]; if (fread(m, 4, 1, f) != 1 || memcmp(m, "HMNU", 4) || fread(&s_mn, 8, 1, f) != 1 || fread(s_mnPal, 512, 2, f) != 2) { fclose(f); return false; }
    if (s_picUp && !s_picLow) pic_hide();
    for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = 0;
    ui_menu_clear(); ui_logo();
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE); vramSetBankH(VRAM_H_SUB_BG); vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    int bg = s_picBg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0); bgSetPriority(bg, 0); bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
    static u16 row[128]; u16 *v = (u16 *)bgGetGfxPtr(bg); for (int y = 0; y < 192; y++) { fread(row, 1, 256, f); for (int x = 0; x < 128; x++) *v++ = row[x]; }
    fclose(f); s_picUp = s_picLow = true; swiWaitForVBlank(); for (int i = 0; i < 24; i++) BG_PALETTE_SUB[i] = s_mnPal[1][i]; menu_page_mark(cur); return true;
}
// an empty 256x192 picture on the touch screen, the room stays on the upper one: its pixels (the caller sets the colours)
u16 *pic_blank_low(void) {
    if (s_picUp) pic_hide();
    for (int i = 0; i < 256; i++) BG_PALETTE_SUB[i] = 0;
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE); vramSetBankH(VRAM_H_SUB_BG); vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    int bg = s_picBg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0); bgSetPriority(bg, 0); bgSetScale(bg, 256, 256); bgSetCenter(bg, 0, 0); bgSetScroll(bg, 0, 0); bgUpdate();
    s_picUp = s_picLow = true; return (u16 *)bgGetGfxPtr(bg);
}

void ui_panel_end(void);
void pic_hide(void) {
    if (!s_picUp) return;
    s_picUp = false;
    ui_panel_end();
    if (!s_picLow && !s_picTouch) lcdSwap();
    s_picLow = s_picTouch = false;
    ui_init();
}
