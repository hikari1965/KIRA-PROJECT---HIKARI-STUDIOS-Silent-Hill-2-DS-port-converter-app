// The drifting fog on the DS: the game draws up to 500 soft sprites and one full-screen layer of its fog texture that scrolls with the camera and
// the wind (sh23ds fog.c, PC 0x4876c0). Here it is one 2D layer blended over the 3D picture by the display hardware: no polygons, no fill cost.
// picture = 3D * EVB/16 + sheet colour; the sheet's 16 levels carry colour x alpha in their palette, EVB takes the mean alpha off the 3D.
#include <math.h>
#include "../source/hdk.h"
static int s_bg = -1, s_level; static bool s_ok; bool g_sheetOn; int g_sheetDbg;
void fogsheet_load(void) {                              // again after its memory was lent to the text of a puzzle panel (ui.c)
    FILE *f = fopen("nitro:/pic/fogsheet.bin", "rb"); if (!f || s_bg < 0) { if (f) fclose(f); return; }
    static u8 row[128]; u16 *v = bgGetGfxPtr(s_bg);
    for (int y = 0; y < 128; y++) { if (fread(row, 1, 128, f) != 128) break; for (int x = 0; x < 128; x += 2) *v++ = (row[x] + 16) | (row[x + 1] + 16) << 8; }
    fclose(f);
}
void fogsheet_init(void) {
    FILE *f = fopen("nitro:/pic/fogsheet.bin", "rb"); if (!f) return;
    s_bg = bgInit(2, BgType_Bmp8, BgSize_B8_128x128, 1, 0); bgSetPriority(s_bg, 1); bgWrapOn(s_bg);
    fclose(f); fogsheet_load(); s_ok = true; bgHide(s_bg);
}
// Every vblank the sheet jumps by half a texel and back: the slow LCD mixes the two pictures, twice the resolution and steps for nothing.
// The fades of the story use the same blending unit. All its registers are written here, in one go and between two pictures: the sheet is never on
// screen without its transparency (it covered the picture for a moment when a fade began).
static volatile int s_x, s_y, s_alpha; static volatile bool s_want; static u16 s_pal[16]; static volatile bool s_palNew;
void fogsheet_off(void) { g_sheetOn = s_want = false; swiWaitForVBlank(); }
void fogsheet_vbl(int fade) {                           // fade 0 .. 32
    static u8 k; bool on = s_want && !fade;
    if (!on) {
        REG_DISPCNT &= ~DISPLAY_BG2_ACTIVE;
        if (fade) { REG_BLDCNT = BLEND_FADE_BLACK | BLEND_SRC_BG0 | BLEND_SRC_BACKDROP; REG_BLDY = fade / 2; } else REG_BLDCNT = 0;
        return;
    }
    if (s_palNew) { for (int i = 0; i < 16; i++) BG_PALETTE[16 + i] = s_pal[i]; s_palNew = false; }
    k ^= 1; REG_BG2PA = 128; REG_BG2PB = 0; REG_BG2PC = 0; REG_BG2PD = 128; REG_BG2X = s_x + k * 128; REG_BG2Y = s_y + k * 128;
    REG_BG0CNT = (REG_BG0CNT & ~3) | 2; REG_BLDALPHA = 4 | s_alpha << 8; REG_BLDCNT = BLEND_ALPHA | BLEND_SRC_BG2 | BLEND_DST_BG0 | BLEND_DST_BACKDROP; REG_DISPCNT |= DISPLAY_BG2_ACTIVE;
}
static float wrapf(float v) { return v - 128 * floorf(v / 128); }
void fogsheet_tick(bool show, fx ex, fx ey, fx ez, int dx, int dy, int dz, int fov) {
    static float sx, sy; static fx lx, ly, lz; static int la, lp; static int cur = -1;
    g_sheetDbg = s_ok | show << 1 | g_env.on << 2; if (!s_ok) return;
    if (!show) { if (s_level || cur >= 0) { s_level = 0; cur = -1; } g_sheetOn = s_want = false; return; }
    g_sheetOn = true; if (s_level < 32) s_level++;
    // world-fixed as far as a flat layer can be: turning moves it with the picture, side-steps a little, the wind always
    int yaw = (int)(atan2f(dx, -dz) * (32768 / 6.2831853f)), pit = (int)(asinf(dy / 4100.0f) * (32768 / 6.2831853f)), dyaw = (s16)((yaw - la) << 1) >> 1, dp = pit - lp;
    float mx = (ex - lx) / 4096.0f, my = (ey - ly) / 4096.0f, mz = (ez - lz) / 4096.0f; if (fabsf(mx) + fabsf(mz) > 2) mx = my = mz = 0, dyaw = dp = 0;
    float px = 192.0f / (fov > 0 ? fov : 5461) / 2;                           // sheet texels for one angle unit
    float side = mx * -dz / 4096 + mz * dx / 4096;
    sx = wrapf(sx + dyaw * px + side * 10 + .16f * VBL_PER_FRAME); sy = wrapf(sy - dp * px - my * 10 + .05f * VBL_PER_FRAME);
    la = yaw; lp = pit; lx = ex; ly = ey; lz = ez;
    int want = s_level * g_env.sheet / 32; if (want != cur) {
        cur = want; const u8 *c = g_room.h->fog;                                  // alpha of the thickest level = want / 31
        // the palette carries four times the colour and EVA is 4/16: the blender keeps 6 bits, so the thin fog gets twice the steps
        for (int i = 0; i < 16; i++) { int r[3]; for (int k = 0; k < 3; k++) { r[k] = (c[k] > 15 ? c[k] : 15) * want * i * 4 / 465; if (r[k] > 31) r[k] = 31; } s_pal[i] = RGB15(r[0], r[1], r[2]); }
        s_alpha = 16 - want * 16 * 3 / 8 / 31; s_palNew = true;
    }
    s_x = (int)(sx * 256); s_y = (int)(sy * 256); s_want = true;             // 2 screen pixels for a texel: the tile is as wide as the screen
}
