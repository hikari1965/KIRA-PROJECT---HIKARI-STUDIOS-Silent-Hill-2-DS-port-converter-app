// HIKARI DEMAKE KIT engine - small MPEG-1 video decoder for the ARM9 (I and P pictures, one slice row or more, default matrices).
// Tables and arithmetic follow PL_MPEG by Dominic Szablewski (https://github.com/phoboslab/pl_mpeg, MIT licence, notice below); rewritten for the DS:
// whole pictures in memory, table lookup for the coefficients, word-wide motion copies, sparse IDCT, 8-bit output through a colour cube.
// Copyright (c) 2019 Dominic Szablewski - Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge,
// publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
// following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED.
#include <stdlib.h>
#include <string.h>
#include "mpeg1.h"
#ifdef ARM9
#define HOT ITCM_CODE __attribute__((target("arm"), optimize("O2")))
#define FASTDATA DTCM_BSS
#else
#define HOT
#define FASTDATA
#endif
typedef struct { short index, value; } Vlc;
static const u8 T_ZIG_ZAG[] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const u8 T_INTRA_QUANT_MATRIX[] = { 8, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
static const u8 T_PREMULTIPLIER_MATRIX[] = { 32, 44, 42, 38, 32, 25, 17, 9, 44, 62, 58, 52, 44, 35, 24, 12, 42, 58, 55, 49, 42, 33, 23, 12, 38, 52, 49, 44, 38, 30, 20, 10, 32, 44, 42, 38, 32, 25, 17, 9, 25, 35, 33, 30, 25, 20, 14, 7, 17, 24, 23, 20, 17, 14, 9, 5, 9, 12, 12, 10, 9, 7, 5, 2};
static const Vlc T_MACROBLOCK_ADDRESS_INCREMENT[] = { {1 << 1, 0}, {0, 1}, {2 << 1, 0}, {3 << 1, 0}, {4 << 1, 0}, {5 << 1, 0}, {0, 3}, {0, 2}, {6 << 1, 0}, {7 << 1, 0}, {0, 5}, {0, 4}, {8 << 1, 0}, {9 << 1, 0}, {0, 7}, {0, 6}, {10 << 1, 0}, {11 << 1, 0}, {12 << 1, 0}, {13 << 1, 0}, {14 << 1, 0}, {15 << 1, 0}, {16 << 1, 0}, {17 << 1, 0}, {18 << 1, 0}, {19 << 1, 0}, {0, 9}, {0, 8}, {-1, 0}, {20 << 1, 0}, {-1, 0}, {21 << 1, 0}, {22 << 1, 0}, {23 << 1, 0}, {0, 15}, {0, 14}, {0, 13}, {0, 12}, {0, 11}, {0, 10}, {24 << 1, 0}, {25 << 1, 0}, {26 << 1, 0}, {27 << 1, 0}, {28 << 1, 0}, {29 << 1, 0}, {30 << 1, 0}, {31 << 1, 0}, {32 << 1, 0}, {-1, 0}, {-1, 0}, {33 << 1, 0}, {34 << 1, 0}, {35 << 1, 0}, {36 << 1, 0}, {37 << 1, 0}, {38 << 1, 0}, {39 << 1, 0}, {0, 21}, {0, 20}, {0, 19}, {0, 18}, {0, 17}, {0, 16}, {0, 35}, {-1, 0}, {-1, 0}, {0, 34}, {0, 33}, {0, 32}, {0, 31}, {0, 30}, {0, 29}, {0, 28}, {0, 27}, {0, 26}, {0, 25}, {0, 24}, {0, 23}, {0, 22},};
static const Vlc T_MACROBLOCK_TYPE_INTRA[] = { {1 << 1, 0}, {0, 0x01}, {-1, 0}, {0, 0x11},};
static const Vlc T_MACROBLOCK_TYPE_PREDICTIVE[] = { {1 << 1, 0}, {0, 0x0a}, {2 << 1, 0}, {0, 0x02}, {3 << 1, 0}, {0, 0x08}, {4 << 1, 0}, {5 << 1, 0}, {6 << 1, 0}, {0, 0x12}, {0, 0x1a}, {0, 0x01}, {-1, 0}, {0, 0x11},};
static const Vlc T_CODE_BLOCK_PATTERN[] = { {1 << 1, 0}, {2 << 1, 0}, {3 << 1, 0}, {4 << 1, 0}, {5 << 1, 0}, {6 << 1, 0}, {7 << 1, 0}, {8 << 1, 0}, {9 << 1, 0}, {10 << 1, 0}, {11 << 1, 0}, {12 << 1, 0}, {13 << 1, 0}, {0, 60}, {14 << 1, 0}, {15 << 1, 0}, {16 << 1, 0}, {17 << 1, 0}, {18 << 1, 0}, {19 << 1, 0}, {20 << 1, 0}, {21 << 1, 0}, {22 << 1, 0}, {23 << 1, 0}, {0, 32}, {0, 16}, {0, 8}, {0, 4}, {24 << 1, 0}, {25 << 1, 0}, {26 << 1, 0}, {27 << 1, 0}, {28 << 1, 0}, {29 << 1, 0}, {30 << 1, 0}, {31 << 1, 0}, {0, 62}, {0, 2}, {0, 61}, {0, 1}, {0, 56}, {0, 52}, {0, 44}, {0, 28}, {0, 40}, {0, 20}, {0, 48}, {0, 12}, {32 << 1, 0}, {33 << 1, 0}, {34 << 1, 0}, {35 << 1, 0}, {36 << 1, 0}, {37 << 1, 0}, {38 << 1, 0}, {39 << 1, 0}, {40 << 1, 0}, {41 << 1, 0}, {42 << 1, 0}, {43 << 1, 0}, {0, 63}, {0, 3}, {0, 36}, {0, 24}, {44 << 1, 0}, {45 << 1, 0}, {46 << 1, 0}, {47 << 1, 0}, {48 << 1, 0}, {49 << 1, 0}, {50 << 1, 0}, {51 << 1, 0}, {52 << 1, 0}, {53 << 1, 0}, {54 << 1, 0}, {55 << 1, 0}, {56 << 1, 0}, {57 << 1, 0}, {58 << 1, 0}, {59 << 1, 0}, {0, 34}, {0, 18}, {0, 10}, {0, 6}, {0, 33}, {0, 17}, {0, 9}, {0, 5}, {-1, 0}, {60 << 1, 0}, {61 << 1, 0}, {62 << 1, 0}, {0, 58}, {0, 54}, {0, 46}, {0, 30}, {0, 57}, {0, 53}, {0, 45}, {0, 29}, {0, 38}, {0, 26}, {0, 37}, {0, 25}, {0, 43}, {0, 23}, {0, 51}, {0, 15}, {0, 42}, {0, 22}, {0, 50}, {0, 14}, {0, 41}, {0, 21}, {0, 49}, {0, 13}, {0, 35}, {0, 19}, {0, 11}, {0, 7}, {0, 39}, {0, 27}, {0, 59}, {0, 55}, {0, 47}, {0, 31},};
static const Vlc T_MOTION[] = { {1 << 1, 0}, {0, 0}, {2 << 1, 0}, {3 << 1, 0}, {4 << 1, 0}, {5 << 1, 0}, {0, 1}, {0, -1}, {6 << 1, 0}, {7 << 1, 0}, {0, 2}, {0, -2}, {8 << 1, 0}, {9 << 1, 0}, {0, 3}, {0, -3}, {10 << 1, 0}, {11 << 1, 0}, {12 << 1, 0}, {13 << 1, 0}, {-1, 0}, {14 << 1, 0}, {15 << 1, 0}, {16 << 1, 0}, {17 << 1, 0}, {18 << 1, 0}, {0, 4}, {0, -4}, {-1, 0}, {19 << 1, 0}, {20 << 1, 0}, {21 << 1, 0}, {0, 7}, {0, -7}, {0, 6}, {0, -6}, {0, 5}, {0, -5}, {22 << 1, 0}, {23 << 1, 0}, {24 << 1, 0}, {25 << 1, 0}, {26 << 1, 0}, {27 << 1, 0}, {28 << 1, 0}, {29 << 1, 0}, {30 << 1, 0}, {31 << 1, 0}, {32 << 1, 0}, {33 << 1, 0}, {0, 10}, {0, -10}, {0, 9}, {0, -9}, {0, 8}, {0, -8}, {0, 16}, {0, -16}, {0, 15}, {0, -15}, {0, 14}, {0, -14}, {0, 13}, {0, -13}, {0, 12}, {0, -12}, {0, 11}, {0, -11},};
static const Vlc T_DCT_SIZE_LUMINANCE[] = { {1 << 1, 0}, {2 << 1, 0}, {0, 1}, {0, 2}, {3 << 1, 0}, {4 << 1, 0}, {0, 0}, {0, 3}, {0, 4}, {5 << 1, 0}, {0, 5}, {6 << 1, 0}, {0, 6}, {7 << 1, 0}, {0, 7}, {8 << 1, 0}, {0, 8}, {-1, 0},};
static const Vlc T_DCT_SIZE_CHROMINANCE[] = { {1 << 1, 0}, {2 << 1, 0}, {0, 0}, {0, 1}, {0, 2}, {3 << 1, 0}, {0, 3}, {4 << 1, 0}, {0, 4}, {5 << 1, 0}, {0, 5}, {6 << 1, 0}, {0, 6}, {7 << 1, 0}, {0, 7}, {8 << 1, 0}, {0, 8}, {-1, 0},};
static const Vlc T_DCT_COEFF[] = { {1 << 1, 0}, {0, 0x0001}, {2 << 1, 0}, {3 << 1, 0}, {4 << 1, 0}, {5 << 1, 0}, {6 << 1, 0}, {0, 0x0101}, {7 << 1, 0}, {8 << 1, 0}, {9 << 1, 0}, {10 << 1, 0}, {0, 0x0002}, {0, 0x0201}, {11 << 1, 0}, {12 << 1, 0}, {13 << 1, 0}, {14 << 1, 0}, {15 << 1, 0}, {0, 0x0003}, {0, 0x0401}, {0, 0x0301}, {16 << 1, 0}, {0, 0xffff}, {17 << 1, 0}, {18 << 1, 0}, {0, 0x0701}, {0, 0x0601}, {0, 0x0102}, {0, 0x0501}, {19 << 1, 0}, {20 << 1, 0}, {21 << 1, 0}, {22 << 1, 0}, {0, 0x0202}, {0, 0x0901}, {0, 0x0004}, {0, 0x0801}, {23 << 1, 0}, {24 << 1, 0}, {25 << 1, 0}, {26 << 1, 0}, {27 << 1, 0}, {28 << 1, 0}, {29 << 1, 0}, {30 << 1, 0}, {0, 0x0d01}, {0, 0x0006}, {0, 0x0c01}, {0, 0x0b01}, {0, 0x0302}, {0, 0x0103}, {0, 0x0005}, {0, 0x0a01}, {31 << 1, 0}, {32 << 1, 0}, {33 << 1, 0}, {34 << 1, 0}, {35 << 1, 0}, {36 << 1, 0}, {37 << 1, 0}, {38 << 1, 0}, {39 << 1, 0}, {40 << 1, 0}, {41 << 1, 0}, {42 << 1, 0}, {43 << 1, 0}, {44 << 1, 0}, {45 << 1, 0}, {46 << 1, 0}, {0, 0x1001}, {0, 0x0502}, {0, 0x0007}, {0, 0x0203}, {0, 0x0104}, {0, 0x0f01}, {0, 0x0e01}, {0, 0x0402}, {47 << 1, 0}, {48 << 1, 0}, {49 << 1, 0}, {50 << 1, 0}, {51 << 1, 0}, {52 << 1, 0}, {53 << 1, 0}, {54 << 1, 0}, {55 << 1, 0}, {56 << 1, 0}, {57 << 1, 0}, {58 << 1, 0}, {59 << 1, 0}, {60 << 1, 0}, {61 << 1, 0}, {62 << 1, 0}, {-1, 0}, {63 << 1, 0}, {64 << 1, 0}, {65 << 1, 0}, {66 << 1, 0}, {67 << 1, 0}, {68 << 1, 0}, {69 << 1, 0}, {70 << 1, 0}, {71 << 1, 0}, {72 << 1, 0}, {73 << 1, 0}, {74 << 1, 0}, {75 << 1, 0}, {76 << 1, 0}, {77 << 1, 0}, {0, 0x000b}, {0, 0x0802}, {0, 0x0403}, {0, 0x000a}, {0, 0x0204}, {0, 0x0702}, {0, 0x1501}, {0, 0x1401}, {0, 0x0009}, {0, 0x1301}, {0, 0x1201}, {0, 0x0105}, {0, 0x0303}, {0, 0x0008}, {0, 0x0602}, {0, 0x1101}, {78 << 1, 0}, {79 << 1, 0}, {80 << 1, 0}, {81 << 1, 0}, {82 << 1, 0}, {83 << 1, 0}, {84 << 1, 0}, {85 << 1, 0}, {86 << 1, 0}, {87 << 1, 0}, {88 << 1, 0}, {89 << 1, 0}, {90 << 1, 0}, {91 << 1, 0}, {0, 0x0a02}, {0, 0x0902}, {0, 0x0503}, {0, 0x0304}, {0, 0x0205}, {0, 0x0107}, {0, 0x0106}, {0, 0x000f}, {0, 0x000e}, {0, 0x000d}, {0, 0x000c}, {0, 0x1a01}, {0, 0x1901}, {0, 0x1801}, {0, 0x1701}, {0, 0x1601}, {92 << 1, 0}, {93 << 1, 0}, {94 << 1, 0}, {95 << 1, 0}, {96 << 1, 0}, {97 << 1, 0}, {98 << 1, 0}, {99 << 1, 0}, {100 << 1, 0}, {101 << 1, 0}, {102 << 1, 0}, {103 << 1, 0}, {0, 0x001f}, {0, 0x001e}, {0, 0x001d}, {0, 0x001c}, {0, 0x001b}, {0, 0x001a}, {0, 0x0019}, {0, 0x0018}, {0, 0x0017}, {0, 0x0016}, {0, 0x0015}, {0, 0x0014}, {0, 0x0013}, {0, 0x0012}, {0, 0x0011}, {0, 0x0010}, {104 << 1, 0}, {105 << 1, 0}, {106 << 1, 0}, {107 << 1, 0}, {108 << 1, 0}, {109 << 1, 0}, {110 << 1, 0}, {111 << 1, 0}, {0, 0x0028}, {0, 0x0027}, {0, 0x0026}, {0, 0x0025}, {0, 0x0024}, {0, 0x0023}, {0, 0x0022}, {0, 0x0021}, {0, 0x0020}, {0, 0x010e}, {0, 0x010d}, {0, 0x010c}, {0, 0x010b}, {0, 0x010a}, {0, 0x0109}, {0, 0x0108}, {0, 0x0112}, {0, 0x0111}, {0, 0x0110}, {0, 0x010f}, {0, 0x0603}, {0, 0x1002}, {0, 0x0f02}, {0, 0x0e02}, {0, 0x0d02}, {0, 0x0c02}, {0, 0x0b02}, {0, 0x1f01}, {0, 0x1e01}, {0, 0x1d01}, {0, 0x1c01}, {0, 0x1b01},};

static struct { u8 *y, *c[2]; } s_f[2]; static int s_cur, s_mw, s_mh, s_w, s_qs, s_ptype, s_rs, s_full, s_mvx, s_mvy; static u8 *s_mem, *s_chg;
static const u8 *s_p, *s_end; static u32 s_win; static int s_have;           // bit window, first bit on top
static int s_dc[3];
static FASTDATA s32 s_b[64]; static struct { short index; u16 value; u8 len; } s_fast[256]; static u8 s_clampT[1536];
#define CL(v) (s_clampT + 512)[v]

static inline void fill(void) { while (s_have <= 24) { if (s_p < s_end) s_win |= (u32)*s_p++ << (24 - s_have); else s_p++; s_have += 8; } }
static inline u32 bits(int n) { if (s_have < n) fill(); u32 v = s_win >> (32 - n); s_win <<= n; s_have -= n; return v; }
static inline int bit(void) { if (!s_have) fill(); int v = s_win >> 31; s_win <<= 1; s_have--; return v; }
static int vlc(const Vlc *t) { int i = 0; for (;;) { const Vlc *e = &t[i + bit()]; if (e->index <= 0) return e->value; i = e->index; } }

bool m1_open(int w, int h) {
    s_w = w; s_mw = w >> 4; s_mh = h >> 4; int y = w * h, fr = y * 3 / 2;
    s_mem = memalign(32, fr * 2 + s_mw * s_mh); if (!s_mem) return false;
    for (int i = 0; i < 2; i++) { s_f[i].y = s_mem + fr * i; s_f[i].c[0] = s_f[i].y + y; s_f[i].c[1] = s_f[i].c[0] + y / 4; memset(s_f[i].y, 16, y); memset(s_f[i].c[0], 128, y / 2); }
    s_chg = s_mem + fr * 2; memset(s_chg, 1, s_mw * s_mh); s_cur = 0; memset(s_b, 0, sizeof s_b);
    for (int i = 0; i < 1536; i++) s_clampT[i] = i < 512 ? 0 : i > 767 ? 255 : i - 512;
    for (int b = 0; b < 256; b++) {                       // the first eight bits of a coefficient code at once
        int k = 0, n = 0; const Vlc *e; do { e = &T_DCT_COEFF[k + (b >> (7 - n) & 1)]; n++; k = e->index; } while (k > 0 && n < 8);
        s_fast[b].index = k > 0 ? k : 0; s_fast[b].value = e->value; s_fast[b].len = n;
    }
    return true;
}
void m1_close(void) { free(s_mem); s_mem = NULL; }

// four pixels from any address
static inline u32 ld(const u8 *p) { int k = (uintptr_t)p & 3; const u32 *q = (const u32 *)(p - k); return k ? q[0] >> (8 * k) | q[1] << (32 - 8 * k) : q[0]; }
#define AVG(a, b) (((a) | (b)) - ((((a) ^ (b)) & 0xfefefefeu) >> 1))
HOT static void mc(const u8 *s, u8 *d, int w, int n, int hv) {               // n x n pixels, half steps: hv bit 1 = across, bit 0 = down
    u32 *o = (u32 *)d; int m = n >> 2;
    if (hv == 0) {
        int k = (uintptr_t)s & 3;
        if (!k) for (int y = n; y; y--, s += w, o += w >> 2) { const u32 *q = (const u32 *)s; for (int x = 0; x < m; x++) o[x] = q[x]; }
        else for (int y = n; y; y--, s += w, o += w >> 2) { const u32 *q = (const u32 *)(s - k); u32 a = *q++; for (int x = 0; x < m; x++) { u32 b = *q++; o[x] = a >> (8 * k) | b << (32 - 8 * k); a = b; } }
    }
    else if (hv == 1) for (int y = n; y; y--, s += w, o += w >> 2) for (int x = 0; x < m; x++) { u32 a = ld(s + 4 * x), b = ld(s + 4 * x + w); o[x] = AVG(a, b); }
    else if (hv == 2) for (int y = n; y; y--, s += w, o += w >> 2) for (int x = 0; x < m; x++) { u32 a = ld(s + 4 * x), b = ld(s + 4 * x + 1); o[x] = AVG(a, b); }
    else for (int x = 0; x < m; x++) {                                       // column by column: the sums of a line serve twice
        const u8 *p = s + 4 * x; u32 *q = o + x; u32 a = ld(p), b = ld(p + 1), l0 = (a & 0x03030303) + (b & 0x03030303), h0 = (a >> 2 & 0x3f3f3f3f) + (b >> 2 & 0x3f3f3f3f);
        for (int y = n; y; y--) { p += w; a = ld(p); b = ld(p + 1); u32 l1 = (a & 0x03030303) + (b & 0x03030303), h1 = (a >> 2 & 0x3f3f3f3f) + (b >> 2 & 0x3f3f3f3f);
            *q = h0 + h1 + ((l0 + l1 + 0x02020202) >> 2 & 0x03030303); q += w >> 2; l0 = l1; h0 = h1; }
    }
}
static void predict(int mb) {
    int c = mb % s_mw, r = mb / s_mw, h = s_mvx, v = s_mvy; if (s_full) h *= 2, v *= 2;
    int px = c * 16 + (h >> 1), py = r * 16 + (v >> 1); if (px < 0 || py < 0 || px + 16 + (h & 1) > s_w || py + 16 + (v & 1) > s_mh * 16) h = v = 0;
    int cur = s_cur, pre = cur ^ 1; if (h | v) s_chg[mb] = 1;
    mc(s_f[pre].y + (r * 16 + (v >> 1)) * s_w + c * 16 + (h >> 1), s_f[cur].y + r * 16 * s_w + c * 16, s_w, 16, (h & 1) << 1 | (v & 1));
    int ch = h / 2, cv = v / 2, w2 = s_w >> 1;
    for (int i = 0; i < 2; i++) mc(s_f[pre].c[i] + (r * 8 + (cv >> 1)) * w2 + c * 8 + (ch >> 1), s_f[cur].c[i] + r * 8 * w2 + c * 8, w2, 8, (ch & 1) << 1 | (cv & 1));
}

#define IDCT1(i0, i1, i2, i3, i4, i5, i6, i7) \
    int b1 = i4, b3 = i2 + i6, b4 = i5 - i3, t1 = i1 + i7, t2 = i3 + i5, b6 = i1 - i7, b7 = t1 + t2, m0 = i0; \
    int x4 = ((b6 * 473 - b4 * 196 + 128) >> 8) - b7, x0 = x4 - (((t1 - t2) * 362 + 128) >> 8), x1 = m0 - b1, x2 = (((i2 - i6) * 362 + 128) >> 8) - b3, x3 = m0 + b1; \
    int y3 = x1 + x2, y4 = x3 + b3, y5 = x1 - x2, y6 = x3 - b3, y7 = -x0 - ((b4 * 473 + b6 * 196 + 128) >> 8);
HOT static void idct(s32 *b, u32 cols, int low) {                             // cols: columns with a coefficient below the first line; low: only lines 0..3 used
    for (int i = 0; i < 8; i++, b++) {
        if (!(cols >> i & 1)) { int v = b[0]; if (v) b[8] = b[16] = b[24] = b[32] = b[40] = b[48] = b[56] = v; continue; }
        IDCT1(b[0], b[8], b[16], b[24], b[32], b[40], b[48], b[56])
        b[0] = b7 + y4; b[8] = x4 + y3; b[16] = y5 - x0; b[24] = y6 - y7; b[32] = y6 + y7; b[40] = x0 + y5; b[48] = y3 - x4; b[56] = y4 - b7;
    }
    (void)low;
}
HOT static void rows(s32 *b, u8 *d, int w, bool add) {                        // second half of the IDCT, straight into the picture
    const u8 *cl = s_clampT + 512;
    for (int i = 0; i < 8; i++, b += 8, d += w) {
        int r0, r1, r2, r3, r4, r5, r6, r7;
        if (!(b[1] | b[2] | b[3] | b[4] | b[5] | b[6] | b[7])) r0 = r1 = r2 = r3 = r4 = r5 = r6 = r7 = (b[0] + 128) >> 8;
        else {
            IDCT1(b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7])
            r0 = (b7 + y4 + 128) >> 8; r1 = (x4 + y3 + 128) >> 8; r2 = (y5 - x0 + 128) >> 8; r3 = (y6 - y7 + 128) >> 8; r4 = (y6 + y7 + 128) >> 8; r5 = (x0 + y5 + 128) >> 8; r6 = (y3 - x4 + 128) >> 8; r7 = (y4 - b7 + 128) >> 8;
        }
        u32 *o = (u32 *)d;
#define LIM(v) cl[(v) < -512 ? -512 : (v) > 1023 ? 1023 : (v)]
        if (add) {
            u32 p = o[0], q = o[1];
            o[0] = LIM((int)(p & 255) + r0) | LIM((int)(p >> 8 & 255) + r1) << 8 | LIM((int)(p >> 16 & 255) + r2) << 16 | (u32)LIM((int)(p >> 24) + r3) << 24;
            o[1] = LIM((int)(q & 255) + r4) | LIM((int)(q >> 8 & 255) + r5) << 8 | LIM((int)(q >> 16 & 255) + r6) << 16 | (u32)LIM((int)(q >> 24) + r7) << 24;
        } else { o[0] = LIM(r0) | LIM(r1) << 8 | LIM(r2) << 16 | (u32)LIM(r3) << 24; o[1] = LIM(r4) | LIM(r5) << 8 | LIM(r6) << 16 | (u32)LIM(r7) << 24; }
        b[0] = b[1] = b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = 0;
    }
}
HOT static void flat(u8 *d, int w, int v, bool add) {                         // one value for the whole block
    if (!add) { u32 k = (v < 0 ? 0 : v > 255 ? 255 : v) * 0x01010101u; for (int y = 0; y < 8; y++, d += w) { ((u32 *)d)[0] = k; ((u32 *)d)[1] = k; } return; }
    if (v > 255) v = 255; else if (v < -255) v = -255; if (!v) return;
    const u8 *cl = s_clampT + 512 + v;
    for (int y = 0; y < 8; y++, d += w) for (int x = 0; x < 2; x++) { u32 p = ((u32 *)d)[x]; ((u32 *)d)[x] = cl[p & 255] | cl[p >> 8 & 255] << 8 | cl[p >> 16 & 255] << 16 | (u32)cl[p >> 24] << 24; }
}

HOT static bool block(int mb, int k, bool intra) {
    int n = 0; u32 cols = 0; const u8 *qm = T_INTRA_QUANT_MATRIX;
    if (intra) {
        int pl = k > 3 ? k - 3 : 0, sz = vlc(pl ? T_DCT_SIZE_CHROMINANCE : T_DCT_SIZE_LUMINANCE);
        if (sz) { int df = bits(sz); s_dc[pl] += df & 1 << (sz - 1) ? df : df - (1 << sz) + 1; }
        s_b[0] = s_dc[pl] << 8; n = 1;
    }
    for (;;) {
        int run, level; if (s_have < 25) fill();
        int z = s_win >> 24, ix = s_fast[z].index, co = s_fast[z].value, ln = s_fast[z].len; s_win <<= ln; s_have -= ln;
        while (ix > 0) { const Vlc *e = &T_DCT_COEFF[ix + (s_win >> 31)]; s_win <<= 1; s_have--; ix = e->index; co = (u16)e->value; }
        if (co == 1 && n > 0) { if (!bit()) break; }
        if (co == 0xffff) { run = bits(6); level = bits(8); if (level == 0) level = bits(8); else if (level == 128) level = (int)bits(8) - 256; else if (level > 128) level -= 256; }
        else { run = co >> 8; level = co & 255; if (bit()) level = -level; }
        n += run; if (n > 63) return false;
        int p = T_ZIG_ZAG[n++]; level *= 2;
        if (intra) level = (level * s_qs * qm[p]) >> 4; else { level += level < 0 ? -1 : 1; level = (level * s_qs * 16) >> 4; }
        if (!(level & 1)) level -= level > 0 ? 1 : -1;
        if (level > 2047) level = 2047; else if (level < -2048) level = -2048;
        s_b[p] = level * T_PREMULTIPLIER_MATRIX[p]; if (p > 7) cols |= 1 << (p & 7);
    }
    int c = mb % s_mw, r = mb / s_mw, w = s_w; u8 *d;
    if (k < 4) d = s_f[s_cur].y + (r * 16 + (k & 2) * 4) * w + c * 16 + (k & 1) * 8; else { w >>= 1; d = s_f[s_cur].c[k - 4] + r * 8 * w + c * 8; }
    if (n == 1) { flat(d, w, (s_b[0] + 128) >> 8, !intra); s_b[0] = 0; } else { idct(s_b, cols, 0); rows(s_b, d, w, !intra); }
    return true;
}

static int motion(int m) {
    int f = 1 << s_rs, c = vlc(T_MOTION), d = c;
    if (c && f != 1) { int r = bits(s_rs); d = (((c < 0 ? -c : c) - 1) << s_rs) + r + 1; if (c < 0) d = -d; }
    m += d; if (m > (f << 4) - 1) m -= f << 5; else if (m < -(f << 4)) m += f << 5; return m;
}
static void slice(int row) {
    int mb = row * s_mw - 1; bool first = true; s_mvx = s_mvy = 0; s_dc[0] = s_dc[1] = s_dc[2] = 128;
    s_qs = bits(5); while (bit()) bits(8);
    do {
        int inc = 0, t; while ((t = vlc(T_MACROBLOCK_ADDRESS_INCREMENT)) >= 34) if (t == 35) inc += 33;
        if (t <= 0) return; inc += t;
        if (first) { first = false; mb += inc; }
        else {
            if (mb + inc >= s_mw * s_mh) return;
            if (inc > 1) { s_dc[0] = s_dc[1] = s_dc[2] = 128; s_mvx = s_mvy = 0; }
            while (inc-- > 1) predict(++mb);
            mb++;
        }
        if (mb < 0 || mb >= s_mw * s_mh) return;
        int ty = vlc(s_ptype == 1 ? T_MACROBLOCK_TYPE_INTRA : T_MACROBLOCK_TYPE_PREDICTIVE); bool intra = ty & 1;
        if (ty & 16) s_qs = bits(5);
        if (intra) s_mvx = s_mvy = 0;
        else { s_dc[0] = s_dc[1] = s_dc[2] = 128; if (ty & 8) { s_mvx = motion(s_mvx); s_mvy = motion(s_mvy); } else s_mvx = s_mvy = 0; predict(mb); }
        int cbp = ty & 2 ? vlc(T_CODE_BLOCK_PATTERN) : intra ? 63 : 0; if (cbp) s_chg[mb] = 1;
        for (int k = 0; k < 6; k++) if (cbp & 32 >> k && !block(mb, k, intra)) return;
        fill();
    } while (mb < s_mw * s_mh - 1 && s_win >> 9);                             // 23 zero bits: the next start code
}
void m1_frame(const u8 *d, int n) {                                           // one picture, from its start code (00 00 01 00) on
    s_end = d + n; s_cur ^= 1;
    for (const u8 *p = d; p + 4 < s_end; p++) {
        if (p[0] | p[1] || p[2] != 1) continue;
        int c = p[3]; s_p = p + 4; s_win = 0; s_have = 0;
        if (c == 0) { bits(10); s_ptype = bits(3); bits(16); if (s_ptype == 2) { s_full = bit(); s_rs = (int)bits(3) - 1; } }
        else if (c < 0xb0) { slice(c - 1); p = s_p - (s_have >> 3) - 4; if (p < d) p = d; }
        else p += 3;
    }
}
// the parts that changed since the last call -> 8-bit pixels. cube[u16][v16][y64], ut/vt: chroma value -> its offset in the cube
HOT void m1_show(u8 *out, const u8 *cube, const u16 *ut, const u16 *vt) {
    static const u8 dit[4][4] = { { 0, 4, 1, 5 }, { 6, 2, 7, 3 }, { 1, 5, 0, 4 }, { 7, 3, 6, 2 } };
    int w = s_w, w2 = w >> 1;
    for (int r = 0, mb = 0; r < s_mh; r++) for (int c = 0; c < s_mw; c++, mb++) {
        if (!s_chg[mb]) continue; s_chg[mb] = 0;
        const u8 *Y = s_f[s_cur].y + r * 16 * w + c * 16, *U = s_f[s_cur].c[0] + r * 8 * w2 + c * 8, *V = s_f[s_cur].c[1] + r * 8 * w2 + c * 8; u8 *o = out + r * 16 * w + c * 16;
        for (int y = 0; y < 8; y++, Y += 2 * w, U += w2, V += w2, o += 2 * w) {
            const u8 *e0 = dit[(y & 1) * 2], *e1 = dit[(y & 1) * 2 + 1];
            for (int x = 0; x < 4; x++) {
                const u8 *a = cube + ut[U[2 * x]] + vt[V[2 * x]], *b = cube + ut[U[2 * x + 1]] + vt[V[2 * x + 1]]; u32 p = ((const u32 *)Y)[x], q = ((const u32 *)(Y + w))[x];
                ((u32 *)o)[x] = a[((p & 255) + e0[0]) >> 2] | a[((p >> 8 & 255) + e0[1]) >> 2] << 8 | b[((p >> 16 & 255) + e0[2]) >> 2] << 16 | (u32)b[((p >> 24) + e0[3]) >> 2] << 24;
                ((u32 *)(o + w))[x] = a[((q & 255) + e1[0]) >> 2] | a[((q >> 8 & 255) + e1[1]) >> 2] << 8 | b[((q >> 16 & 255) + e1[2]) >> 2] << 16 | (u32)b[((q >> 24) + e1[3]) >> 2] << 24;
            }
        }
    }
}
void m1_all(void) { memset(s_chg, 1, s_mw * s_mh); }                          // new colours: draw everything again
const u8 *m1_yuv(void) { return s_f[s_cur].y; }
