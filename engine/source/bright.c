// HIKARI DEMAKE KIT - brightness of the 3D picture: every texture palette goes through one curve on its way into palette memory, so it costs nothing while
// playing and black stays black. The untouched colours are kept (64 KB) only while a level other than the normal one is chosen. GPL-3.0-or-later.
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hdk.h"
#define KEEP 0x10000                                                  // bank E
static u16 *s_keep; static u8 s_lut[32]; static int s_level = BRIGHT_NORMAL;
int bright_level(void) { return s_level; }
static inline u16 curve(u16 c) { return s_lut[c & 31] | s_lut[c >> 5 & 31] << 5 | s_lut[c >> 10 & 31] << 10 | (c & 0x8000); }
void bright_put(void *vram, const void *from, u32 bytes) {            // colours into palette memory (the caller has opened the bank)
    u32 at = (u32)vram - (u32)VRAM_E; if (!s_keep || at + bytes > KEEP) { memcpy(vram, from, bytes); return; }
    if (from != s_keep + at / 2) memcpy(s_keep + at / 2, from, bytes);
    const u16 *a = from; u16 *b = vram; for (u32 i = 0; i < bytes / 2; i++) b[i] = curve(a[i]);
}
bool bright_set(int level) {
    static const float ex[BRIGHT_LEVELS] = { 1.25f, 1, .8f, .66f, .54f };
    if (level < 0 || level >= BRIGHT_LEVELS || level == s_level) return true;
    u16 *tmp = malloc(8192); if (!tmp) return false;
    if (!s_keep) {
        if (!(s_keep = malloc(KEEP))) { free(tmp); return false; }
        for (u32 a = 0; a < KEEP; a += 8192) { swiWaitForVBlank(); u8 e = VRAM_E_CR; vramSetBankE(VRAM_E_LCD); memcpy((u8 *)s_keep + a, (u8 *)VRAM_E + a, 8192); VRAM_E_CR = e; }
    }
    s_level = level; for (int i = 0; i < 32; i++) s_lut[i] = (int)(31 * powf(i / 31.0f, ex[level]) + .5f);
    for (u32 a = 0; a < KEEP; a += 8192) {                                // a piece in each vertical blank: the picture on screen changes, nothing flickers
        for (int i = 0; i < 4096; i++) tmp[i] = curve(s_keep[a / 2 + i]);
        DC_FlushRange(tmp, 8192); swiWaitForVBlank(); u8 e = VRAM_E_CR; vramSetBankE(VRAM_E_LCD); dmaCopyWords(3, tmp, (u8 *)VRAM_E + a, 8192); VRAM_E_CR = e;
    }
    free(tmp); if (level == BRIGHT_NORMAL) { free(s_keep); s_keep = NULL; }
    return true;
}
