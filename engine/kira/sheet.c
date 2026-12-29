// Puzzle sprites over a still: the port's prog_overlay.c hands quads (still units -256..256, sheet texels); they are drawn in
// software into the 8-bit picture on the sub engine, in the still's own palette. GPL-3.0-or-later.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdk.h"
typedef struct { float xy[4][2], uv[4]; } Spr;
static u8 *s_px, *s_base, *s_work; static int s_w, s_h; static u8 s_map[256];
static Spr s_l[2][48]; static int s_n[2], s_c; static bool s_drawn;
static void sheet_free(void) { free(s_px); free(s_base); free(s_work); s_px = s_base = s_work = NULL; s_n[0] = s_n[1] = 0; s_drawn = false; }
static u8 *vram(void) { return (u8 *)BG_BMP_RAM_SUB(0); }
bool h_sheet(const char *name) {
    sheet_free(); if (!name) return false;
    char path[64]; snprintf(path, sizeof path, "nitro:/sheet/%s", name); char *sl = strchr(path + 13, '/'); if (sl) *sl = '_'; strcat(path, ".hss");
    FILE *f = fopen(path, "rb"); if (!f) return false;
    char m[4]; u16 wh[2], pal[256]; bool ok = fread(m, 4, 1, f) == 1 && !memcmp(m, "HSS1", 4) && fread(wh, 2, 2, f) == 2 && fread(pal, 2, 256, f) == 256;
    if (ok) { s_w = wh[0]; s_h = wh[1]; s_px = mem_need(4, s_w * s_h); ok = s_px && fread(s_px, 1, s_w * s_h, f) == (size_t)(s_w * s_h); }
    fclose(f); if (!ok) { sheet_free(); return false; }
    for (int i = 1; i < 256; i++) {                           // nearest colour of the still's palette
        int r = pal[i] & 31, g = pal[i] >> 5 & 31, b = pal[i] >> 10 & 31, best = 1, bd = 1 << 30;
        for (int k = 1; k < 256; k++) { int c = BG_PALETTE_SUB[k], dr = (c & 31) - r, dg = (c >> 5 & 31) - g, db = (c >> 10 & 31) - b, d = dr * dr * 3 + dg * dg * 4 + db * db * 2; if (d < bd) { bd = d; best = k; } }
        s_map[i] = best;
    }
    s_base = mem_need(4, 256 * 192); s_work = mem_need(32, 256 * 192); if (!s_base || !s_work) { sheet_free(); return false; }
    memcpy(s_base, vram(), 256 * 192); return true;
}
void h_sprite(const float xy[4][2], const float uv[4], float alpha) {
    if (!xy) { s_n[s_c] = 0; return; }
    if (!s_px || alpha < .4f || s_n[s_c] >= 48) return;
    Spr *s = &s_l[s_c][s_n[s_c]++]; memcpy(s->xy, xy, sizeof s->xy); memcpy(s->uv, uv, sizeof s->uv);
}
static void blit(const Spr *s) {                              // corners: top left, top right, bottom left (a parallelogram)
    float x[4], y[4], x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; i++) { x[i] = (s->xy[i][0] + 256) * .5f; y[i] = (s->xy[i][1] + 256) * .375f; if (x[i] < x0) x0 = x[i]; if (x[i] > x1) x1 = x[i]; if (y[i] < y0) y0 = y[i]; if (y[i] > y1) y1 = y[i]; }
    float ax = x[1] - x[0], ay = y[1] - y[0], bx = x[2] - x[0], by = y[2] - y[0], det = ax * by - ay * bx; if (det > -.01f && det < .01f) return;
    int X0 = x0 < 0 ? 0 : (int)x0, X1 = x1 > 255 ? 255 : (int)x1, Y0 = y0 < 0 ? 0 : (int)y0, Y1 = y1 > 191 ? 191 : (int)y1;
    float du = s->uv[2] - s->uv[0], dv = s->uv[3] - s->uv[1];
    int ux = (int)(by / det * du * 65536), uy = (int)(-bx / det * du * 65536), vx = (int)(-ay / det * dv * 65536), vy = (int)(ax / det * dv * 65536);
    int sxx = (int)(-ay / det * 65536), sxy = (int)(ax / det * 65536), rxx = (int)(by / det * 65536), rxy = (int)(-bx / det * 65536);
    float fx_ = X0 + .5f - x[0];
    for (int Y = Y0; Y <= Y1; Y++) {
        float fy_ = Y + .5f - y[0];
        int u = (int)(s->uv[0] * 65536 + ux * fx_ + uy * fy_), v = (int)(s->uv[1] * 65536 + vx * fx_ + vy * fy_);
        int p = (int)(rxx * fx_ + rxy * fy_), q = (int)(sxx * fx_ + sxy * fy_); u8 *o = s_work + Y * 256 + X0;
        for (int X = X0; X <= X1; X++, o++, u += ux, v += vx, p += rxx, q += sxx) {
            if ((unsigned)p > 65536 || (unsigned)q > 65536) continue;
            int U = u >> 16, V = v >> 16; if ((unsigned)U >= (unsigned)s_w || (unsigned)V >= (unsigned)s_h) continue;
            int c = s_px[V * s_w + U]; if (c) *o = s_map[c];
        }
    }
}
void sheet_flush(void) {
    if (!s_px || !pic_up()) return;
    int a = s_c, b = s_c ^ 1;
    if (s_drawn && s_n[a] == s_n[b] && !memcmp(s_l[a], s_l[b], s_n[a] * sizeof(Spr))) return;
    memcpy(s_work, s_base, 256 * 192); for (int i = 0; i < s_n[a]; i++) blit(&s_l[a][i]);
    DC_FlushRange(s_work, 256 * 192); dmaCopy(s_work, vram(), 256 * 192);
    memcpy(s_l[b], s_l[a], s_n[a] * sizeof(Spr)); s_n[b] = s_n[a]; s_drawn = true;
}
// a word on the still itself, in the nearest colours of its palette (the way out of a puzzle, to tap)
int ui_glyph(unsigned char c, const u8 **bmp, int *h);
void still_text(int x, int y, const char *t) {
    int best = 1, mid = 1, bv = -1, md = 999; for (int k = 0; k < 256; k++) { int c = BG_PALETTE_SUB[k], v = (c & 31) + (c >> 5 & 31) + (c >> 10 & 31); if (v > bv) bv = v, best = k; if (abs(v - 40) < md) md = abs(v - 40), mid = k; }
    u16 *o = (u16 *)vram();
    for (; *t; t++) {
        const u8 *b; int h, a = ui_glyph(*t, &b, &h); if (!a) continue;
        for (int j = 0; j < h; j++) for (int i = 0; i < a; i++) {
            int v = b[j * a + i], X = x + i, Y = y + j; if (v < 70 || X < 0 || X > 255 || Y < 0 || Y > 191) continue;
            int c = v > 150 ? best : mid; u16 *p = o + Y * 128 + (X >> 1); *p = X & 1 ? (*p & 0x00FF) | c << 8 : (*p & 0xFF00) | c; if (s_base) s_base[Y * 256 + X] = c;
        }
        x += a;
    }
}
