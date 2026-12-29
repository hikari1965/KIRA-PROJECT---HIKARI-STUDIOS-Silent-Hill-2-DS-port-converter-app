// hdkz: packs converted rooms (.hdr) as LZ4 blocks: part A (all before the lists), part B (after them, up to the texture pixels), one block
// per chunk list, then one per texture and palette (h[5] of them, in rising order of place): the engine never needs one big piece of memory. usage: hdkz in.hdr out.hdr      (HIKARI DEMAKE KIT, GPL-3.0-or-later)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t u32; typedef uint8_t u8; typedef uint16_t u16;
static u32 rd(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
// LZ4 block with an optimal parse (cost in bytes)
static int pack(const u8 *s, int n, u8 *o) {
    enum { HB = 16, DEPTH = 256 };
    int *head = malloc(4 << HB), *prev = malloc(4 * (n + 1)), *ml = calloc(n + 1, 4), *mo = calloc(n + 1, 4);
    memset(head, -1, 4 << HB);
    for (int i = 0; i + 12 < n; i++) {
        u32 h = rd(s + i) * 2654435761u >> (32 - HB); int best = 3, off = 0, k = 0;
        for (int j = head[h]; j >= 0 && i - j < 65536 && k < DEPTH; j = prev[j], k++) {
            if (s[j + best] != s[i + best]) continue;
            int l = 0, m = n - 5 - i; while (l < m && s[j + l] == s[i + l]) l++;
            if (l > best) { best = l; off = i - j; if (l > 4096) break; }
        }
        ml[i] = off ? best : 0; mo[i] = off; prev[i] = head[h]; head[h] = i;
    }
    int *cost = malloc(4 * (n + 2)), *pick = calloc(n + 1, 4); cost[n] = 0;       // literals count 1 byte (length bytes ignored)
    for (int i = n - 1; i >= 0; i--) {
        cost[i] = cost[i + 1] + 1; pick[i] = 0;
        if (ml[i] >= 4) {
            int L = ml[i];
            for (int l = L > 300 ? L : 4; l <= L; l++) { int c = 3 + (l >= 19 ? 1 + (l - 19) / 255 : 0) + cost[i + l]; if (c <= cost[i]) cost[i] = c, pick[i] = l; }
        }
    }
    u8 *q = o; int i = 0, a = 0;
    while (1) {
        int l = i < n ? pick[i] : 0;
        if (i < n && !l) { i++; continue; }
        int lit = i - a; u8 *tok = q++; *tok = (lit < 15 ? lit : 15) << 4;
        if (lit >= 15) { int r = lit - 15; while (r >= 255) *q++ = 255, r -= 255; *q++ = r; }
        memcpy(q, s + a, lit); q += lit;
        if (i >= n) break;
        *q++ = mo[i] & 255; *q++ = mo[i] >> 8; int m = l - 4; *tok |= m < 15 ? m : 15;
        if (m >= 15) { int r = m - 15; while (r >= 255) *q++ = 255, r -= 255; *q++ = r; }
        i += l; a = i;
    }
    free(head); free(prev); free(ml); free(mo); free(cost); free(pick); return q - o;
}
static int up(const void *a, const void *b) { u32 x = *(u32 *)a, y = *(u32 *)b; return x < y ? -1 : x > y; }
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); if (!f) return 1; fseek(f, 0, SEEK_END); int n = ftell(f); rewind(f);
    u8 *d = calloc(1, n + 16); if (fread(d, 1, n, f) != (size_t)n) return 1; fclose(f);
    // argument order of the offsets inside HdkHeader comes from the converter (see hdk.h)
    u32 chunk_off = rd(d + CHUNK_OFF), batch_off = rd(d + BATCH_OFF), list_off = rd(d + LIST_OFF), base_off = rd(d + BASE_OFF), nc = rd(d + CHUNK_COUNT);
    u32 to = rd(d + 68), tc = rd(d + 72), px = rd(d + 132), *g = malloc(tc * 8 + 8), ng = 0;       // HdkHeader tex_off, tex_count, pixel_off
    for (u32 i = 0; i < tc; i++) { u32 a = rd(d + to + i * 16 + 8), b = rd(d + to + i * 16 + 12); if (a < px || b < px) return 2; g[ng++] = a; g[ng++] = b; }
    qsort(g, ng, 4, up); u32 k = 0; for (u32 i = 0; i < ng; i++) if (!k || g[k - 1] != g[i]) g[k++] = g[i];
    ng = k; if (ng && g[0] != px) return 3; g[ng] = n; if (!ng) px = n;
    u8 *o = malloc(n * 2 + 65536), *t = o + 24 + (nc + 2 + ng) * 8, *q = t; u32 *h = (u32 *)o;
    memcpy(h, "HDKZ", 4); h[1] = n; h[2] = list_off; h[3] = base_off; h[4] = nc; h[5] = ng; u32 *e = h + 6;
    e[0] = q - o; e[1] = pack(d, list_off, q); q += e[1]; e += 2;
    e[0] = q - o; e[1] = pack(d + base_off, px - base_off, q); q += e[1]; e += 2;
    for (u32 i = 0; i < nc; i++, e += 2) {
        const u8 *ch = d + chunk_off + i * 16; u16 bf, bn; memcpy(&bf, ch + 8, 2); memcpy(&bn, ch + 10, 2);
        const u8 *b0 = d + batch_off + bf * 16, *b1 = d + batch_off + (bf + bn - 1) * 16;
        u32 a = rd(b0 + 4), z = rd(b1 + 4) + rd(b1 + 8);
        e[0] = q - o; e[1] = pack(d + list_off + a * 4, (z - a) * 4, q); q += e[1];
    }
    for (u32 i = 0; i < ng; i++, e += 2) { int l = pack(d + g[i], g[i + 1] - g[i], q); e[0] = q - o; e[1] = g[i]; q += l; }        // entry: place in the pack, place in the room file
    f = fopen(v[2], "wb"); fwrite(o, 1, q - o, f); fclose(f); return 0;
}
