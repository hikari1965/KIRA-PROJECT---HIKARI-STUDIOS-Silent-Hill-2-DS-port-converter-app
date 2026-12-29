// HIKARI DEMAKE KIT - reading room files from the card. GPL-3.0-or-later.
// - Whole blocks of 16 KB, at places that are multiples of 16 KB, straight into aligned memory: one command for the card instead of thirty-two, and no
//   buffer of the C library in between (it asks for 512 bytes at a time: 5 seconds for a street piece on a DSi).
// - Every block has a check word (nitro:/rooms/sums.bin, tools/mksums.py). The SD driver of a DSi can hand over a block that is not right without
//   reporting an error (seen 2026-12-24); such a block is read again, every third time to an odd address, which makes the driver copy by hand
//   instead of by DMA.
// - A DSi has 12 MB to spare: files stay in memory after their first use, and the neighbours of the place James is in are read ahead, one block a picture.
// - KIRA_LOG.txt beside the game: what loading and drawing really cost on the console.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <malloc.h>
#include <fcntl.h>
#include <unistd.h>
#include "hdk.h"
#define BLK 16384
int card_error_clear(void);
CardStat g_card;
#ifdef HDK_KEEPTEST
bool big_ram(void) { return true; }                    // test only: the DSi's ways on a DS, with 1.1 MB
#else
bool big_ram(void) { return isDSiMode(); }
#endif
typedef struct { char name[8]; u32 first, size; } SumRoom;
typedef struct { u32 key, none, first, size; } SumFile;                    // key: check word of the path
static SumRoom *s_sr; static u32 s_nsr; static SumFile *s_sf; static u32 s_nsf; static u32 *s_sum;
typedef struct { const SumRoom *r; u8 *p; u32 have, stamp; } Keep;       // have = blocks read so far
#define NKEEP 64
static Keep s_keep[NKEEP]; static u32 s_keepBytes, s_stamp, s_keepMax;
static u8 *s_raw, *s_blk; static int s_fd = -1; static const SumRoom *s_cur; static int s_at = -1; static Keep *s_ram;
static struct { int fd, at; const SumRoom *cur; u8 *blk; } s_alt = { -1, -1, NULL, NULL };      // a DS: the second open file (card_alt)
static int s_pfd = -1; static Keep *s_pk;                                // the file being read ahead
extern volatile int g_vbl;

ARM_CODE static u32 sum32(const u32 *p, u32 n) { u32 h = 0x811c9dc5; while (n >= 4) { h = (h ^ p[0]) * 0x01000193; h = (h ^ p[1]) * 0x01000193; h = (h ^ p[2]) * 0x01000193; h = (h ^ p[3]) * 0x01000193; p += 4; n -= 4; } while (n--) h = (h ^ *p++) * 0x01000193; return h; }
void card_init(void) {
    s_raw = memalign(32, BLK + 64); s_blk = s_raw;
    for (int t = 0; t < 6 && !s_nsr; t++) {                                // the table has a check word of its own at the end
        int f = open("nitro:/rooms/sums.bin", O_RDONLY); if (f < 0) return;
        long n = lseek(f, 0, SEEK_END); lseek(f, 0, SEEK_SET); u32 *p = memalign(32, (n + 31) & ~31); if (!p) { close(f); return; }
        if (read(f, p, n) == n && !memcmp(p, "HSM2", 4) && sum32(p, n / 4 - 1) == p[n / 4 - 1]) { s_sr = (SumRoom *)(p + 4); s_nsr = p[1]; s_sf = (SumFile *)(s_sr + s_nsr); s_nsf = p[3]; s_sum = (u32 *)(s_sf + s_nsf); }
        else { free(p); g_card.bad++; }
        close(f);
    }
    if (big_ram()) s_keepMax = 5632 << 10;      // (7 MB until two rooms could be ready: the second one needs the space)
#ifdef HDK_KEEPTEST
    s_keepMax = HDK_KEEPTEST << 10;
#endif
}
static const SumRoom *find(const char *name) { for (u32 i = 0; i < s_nsr; i++) if (!strncmp(s_sr[i].name, name, 8)) return &s_sr[i]; return NULL; }
static bool block(int fd, const SumRoom *r, u32 b, u8 *to) {              // to: 32-byte aligned
    u32 len = r->size - b * BLK; if (len > BLK) len = BLK;
    u32 was = 0; int same = 0;
    for (int t = 0; t < 12; t++) {
        bool odd = t % 3 == 2; u8 *d = odd ? s_raw + 1 : to; int v = g_vbl;
        lseek(fd, b * BLK, SEEK_SET); int n = read(fd, d, len); g_card.wait += g_vbl - v; g_card.kb += len >> 10;
#ifdef HDK_BADCARD                               // test only: one block in HDK_BADCARD arrives with old bytes in it
        { static u32 rnd = 7; rnd = rnd * 1103515245 + 12345; if ((rnd >> 16) % HDK_BADCARD == 0) memset(d + (rnd >> 8) % (len > 600 ? len - 512 : 1), 0x5a, len > 600 ? 512 : 1); }
#endif
        if (n == (int)len) {
            if (odd) { memmove(to, d, len); if (s_blk == s_raw) s_at = -1; else if (s_alt.blk == s_raw) s_alt.at = -1; }
            for (u32 k = len; k & 3; k++) to[k] = 0;
            u32 h = sum32((u32 *)to, (len + 3) >> 2);
#ifdef HDK_BADSUM                                // test only: the check itself is wrong for one block of every file
            if (b == 2) h ^= 1;
#endif
            if (h == s_sum[r->first + b]) { if (t > g_card.worst) g_card.worst = t; return true; }
            g_card.bad++; same = t && h == was ? same + 1 : 0; was = h;
            if (same >= 3) {                      // four full reads, one of them by another way, all the same: the card is steady, so it is the check that is wrong; never stop the game for that
                static int told; if (told++ < 10) log_add("  %.8s block %lu: sum %08lx, not %08lx, but four equal reads: used\n", r->name[0] >= 'a' && r->name[0] <= 'z' && b < 4096 && s_sr && r >= s_sr && r < s_sr + s_nsr ? r->name : "(file)", (unsigned long)b, (unsigned long)h, (unsigned long)s_sum[r->first + b]);
                return true;
            }
        } else g_card.cut++;
#ifdef HDK_CHECK
        { static int seen; if (seen++ < 40) { u32 w0 = ((u32 *)to)[0], got = sum32((u32 *)to, (len + 3) >> 2); log_add("  CHECK read %.8s block %lu try %d: %d of %lu, to %p, sum %08lx not %08lx, first %08lx\n", r->name, (unsigned long)b, t, n, (unsigned long)len, to, (unsigned long)got, (unsigned long)s_sum[r->first + b], (unsigned long)w0);
          if (t == 0) { u8 *q = memalign(32, BLK); char pn[40]; snprintf(pn, sizeof pn, "nitro:/rooms/%.8s.hdr", r->name); int f2 = open(pn, O_RDONLY); lseek(f2, b * BLK, SEEK_SET); int n2 = q ? read(f2, q, len) : -9; int bad = 0, first = -1; for (u32 k = 0; q && k < len / 4; k++) if (((u32 *)q)[k] != ((u32 *)to)[k]) { bad++; if (first < 0) first = k * 4; }
              log_add("     again: fd %d, %d bytes to %p, sum %08lx, %d words differ, first at %d, last of the file at %ld\n", f2, n2, q, q ? (unsigned long)sum32((u32 *)q, (len + 3) >> 2) : 0, bad, first, (long)lseek(f2, 0, SEEK_END)); close(f2); free(q); } } }
#endif
        int e = card_error_clear(); if (e) g_card.err = e;
        if (t) swiWaitForVBlank();
    }
    return false;
}
static Keep *kept(const SumRoom *r) { for (int i = 0; i < NKEEP; i++) if (s_keep[i].p && s_keep[i].r == r) return &s_keep[i]; return NULL; }
// Kept files live in memory of their own, taken once at the start. (In the general heap they broke it into small pieces: after an hour of play 6.9 MB were free and
// no room fitted, because the largest piece had 556 KB. Found by the story run, 2026-12-24.)
// window(): where do `need` bytes go in such a memory? Every place at the start or behind a piece is tried; the one whose pieces were used longest ago wins, and those go.
typedef struct { u8 *p; u32 size, stamp; bool pin; } Spot;
static int window(u32 cap, u8 *pool, u32 need, const Spot *s, int n) {     // offset, or -1
    int best = -1; u32 cost = 0xffffffff;
    for (int c = -1; c < n; c++) {
        if (c >= 0 && !s[c].p) continue;
        u32 a = c < 0 ? 0 : s[c].p - pool + s[c].size, m = 0; if (a + need > cap) continue;
        bool ok = true; for (int i = 0; i < n && ok; i++) if (s[i].p) { u32 b = s[i].p - pool; if (b < a + need && b + s[i].size > a) { if (s[i].pin) ok = false; if (s[i].stamp > m) m = s[i].stamp; } }
        if (ok && m < cost) { cost = m; best = a; if (!m) break; }
    }
    return best;
}
static u8 *s_pool; int heap_free(void); int heap_block(void);
static u32 kept_size(const Keep *k) { return (k->r->size + 63) & ~31u; }
static Keep *keep_new(const SumRoom *r) {
    u32 need = (r->size + 63) & ~31u; if (!s_keepMax || need > s_keepMax * 2 / 3) return NULL;
    if (!s_pool) { static int wait; if (wait > 0) { wait--; return NULL; } wait = 8; if (heap_free() < (int)s_keepMax + (4 << 20) || !(s_pool = memalign(32, s_keepMax))) return NULL; }
    Spot sp[NKEEP]; int fr = -1; for (int i = 0; i < NKEEP; i++) { Keep *k = &s_keep[i]; sp[i].p = k->p; if (!k->p) { fr = i; continue; } sp[i].size = kept_size(k); sp[i].stamp = k->stamp; sp[i].pin = k == s_ram || k == s_pk; }
    int a = window(s_keepMax, s_pool, need, sp, NKEEP); if (a < 0) return NULL;
    for (int i = 0; i < NKEEP; i++) if (s_keep[i].p) { u32 b = s_keep[i].p - s_pool; if (b < a + need && b + sp[i].size > (u32)a) { s_keepBytes -= sp[i].size; s_keep[i].p = NULL; fr = i; } }
    if (fr < 0) return NULL;
    Keep *k = &s_keep[fr]; k->p = s_pool + a; k->r = r; k->have = 0; k->stamp = ++s_stamp; s_keepBytes += need; return k;
}
static int blocks(const SumRoom *r) { return (r->size + BLK - 1) / BLK; }
static int room_fd(const SumRoom *r) { char p[40]; snprintf(p, sizeof p, "nitro:/rooms/%.8s.hdr", r->name); return open(p, O_RDONLY); }
static void ahead_stop(void) { if (s_pfd >= 0) close(s_pfd); s_pfd = -1; s_pk = NULL; }

// DS: a street keeps its own file open for its pieces while the next room is prepared from another. This changes over between the two (and back).
void card_alt(void) {
    int fd = s_fd, at = s_at; const SumRoom *c = s_cur; u8 *b = s_blk; s_fd = s_alt.fd; s_at = s_alt.at; s_cur = s_alt.cur; s_blk = s_alt.blk; s_alt.fd = fd; s_alt.at = at; s_alt.cur = c; s_alt.blk = b;
    if (!s_blk) s_blk = memalign(32, BLK + 64), s_at = -1;
}
void card_alt_end(void) { if (s_alt.fd >= 0) close(s_alt.fd); s_alt.fd = -1; s_alt.at = -1; s_alt.cur = NULL; free(s_alt.blk); s_alt.blk = NULL; }
bool card_ok(void) { return s_blk != NULL; }
static int s_smallBytes;
bool card_open(const char *name) {                                        // false: no check words for this file, or no such file
    card_close(); s_cur = find(name); if (!s_cur) return false;
    Keep *k = kept(s_cur); if (k && k == s_pk) ahead_stop();
    if (!k) k = keep_new(s_cur);
    if (k) k->stamp = ++s_stamp;
#ifdef HDK_CHECK                                         // test: is what lies in memory still what was read?
    { static int n; n++; int nb = 0; for (int i = 0; i < NKEEP; i++) if (s_keep[i].p) { nb++; const SumRoom *q = s_keep[i].r; for (u32 b = 0; b < s_keep[i].have && b < (u32)blocks(q); b++) { u32 len = q->size - b * BLK; if (len > BLK) len = BLK; if (sum32((u32 *)(s_keep[i].p + b * BLK), (len + 3) >> 2) != s_sum[q->first + b]) { log_add("  CHECK %d open %s: %.8s block %lu of %d is damaged in memory\n", n, name, q->name, (unsigned long)b, blocks(q)); break; } } }
      log_add("  open %d %s kept %d have %lu/%d pieces %d %lu KB heap %d block %d small %d KB\n", n, name, k != NULL, k ? (unsigned long)k->have : 0, blocks(s_cur), nb, (unsigned long)(s_keepBytes >> 10), heap_free() >> 10, heap_block() >> 10, s_smallBytes >> 10); }
#endif
    if (!k || (int)k->have < blocks(s_cur)) { s_fd = room_fd(s_cur); if (s_fd < 0) { s_cur = NULL; return false; } }
    s_ram = k; s_at = -1; return true;
}
void card_close(void) { if (s_fd >= 0) close(s_fd); s_fd = -1; s_cur = NULL; s_ram = NULL; s_at = -1; }
void card_give(void) {                                    // a room does not fit: the memory of the kept files goes back (it is taken again later, when there is room)
    card_close(); ahead_stop(); for (int i = 0; i < NKEEP; i++) s_keep[i].p = NULL; s_keepBytes = 0; free(s_pool); s_pool = NULL;
}
// the bytes at a place of the open file: how many follow in one piece goes to *n; NULL = cannot be read
const u8 *card_at(u32 off, u32 *n) {
    if (!s_cur || off >= s_cur->size) return NULL;
    u32 b = off / BLK, i = off % BLK, len = s_cur->size - b * BLK; if (len > BLK) len = BLK;
    if (s_ram) {
        while (s_ram->have <= b) { if (!block(s_fd, s_cur, s_ram->have, s_ram->p + s_ram->have * BLK)) return NULL; s_ram->have++; }
        *n = s_ram->have * BLK < s_cur->size ? s_ram->have * BLK - off : s_cur->size - off; return s_ram->p + off;
    }
    if ((int)b != s_at) { s_at = -1; if (!block(s_fd, s_cur, b, s_blk)) return NULL; s_at = b; }
    *n = len - i; return s_blk + i;
}
#ifdef HDK_CHECK
// test: finds who writes into memory that is not his. A copy of the table of check words is compared at many places of the main loop.
void card_table_check(int where) {
    static u32 *copy; static u32 n; static int hits; u32 *t = (u32 *)s_sr; if (!t || hits > 12) return;
    if (!copy) { SumRoom *l = &s_sr[s_nsr - 1]; (void)l; u32 m = 0; for (u32 i = 0; i < s_nsr; i++) if (s_sr[i].first + (s_sr[i].size + BLK - 1) / BLK > m) m = s_sr[i].first + (s_sr[i].size + BLK - 1) / BLK; for (u32 i = 0; i < s_nsf; i++) if (s_sf[i].first + (s_sf[i].size + BLK - 1) / BLK > m) m = s_sf[i].first + (s_sf[i].size + BLK - 1) / BLK;
        n = (s_sum + m) - t; copy = malloc(n * 4); if (copy) memcpy(copy, t, n * 4); log_add("  CHECK table at %p, %lu words\n", t, (unsigned long)n); return; }
    if (!memcmp(copy, t, n * 4)) return;
    for (u32 i = 0; i < n; i++) if (copy[i] != t[i]) { if (hits++ < 12) log_add("  CHECK WRITE at place %d, room %s, time %d: %p was %08lx is %08lx\n", where, g_room.name, g_vbl, &t[i], (unsigned long)copy[i], (unsigned long)t[i]); copy[i] = t[i]; }
}
#endif
// a room that will be needed soon; one block of it is read each time card_ahead_step is called. true = busy or full
bool card_ahead(const char *name) {
    if (!s_keepMax || s_pk) return true;
    const SumRoom *r = find(name); if (!r) return false;
    Keep *k = kept(r); if (k) { k->stamp = ++s_stamp; if ((int)k->have >= blocks(r) || k == s_ram) return false; } else if (!(k = keep_new(r))) return true;
    s_pfd = room_fd(r); if (s_pfd < 0) return false; s_pk = k; return true;
}
#ifdef HDK_TOPTEST                                      // test: does a read arrive at every address of the DSi's memory?
void card_top_test(void) {
    const SumRoom *r = find("cc63"); int fd = room_fd(r); log_add("top test: heap %p to %p\n", getHeapEnd(), getHeapLimit());
    u32 b = blocks(r) - 1; for (u32 a = 0x02e00000; a < 0x02ff0000; a += 0x4000) { u32 len = r->size - b * BLK, len2; u32 *q = (u32 *)a; memset(q, 0x11, 64); lseek(fd, b * BLK, SEEK_SET); len2 = read(fd, q, len); for (u32 k = len; k & 3; k++) ((u8 *)q)[k] = 0; bool ok = sum32(q, (len + 3) >> 2) == s_sum[r->first + b];
        lseek(fd, 0, SEEK_SET); int n3 = read(fd, q, BLK); bool ok2 = sum32(q, BLK / 4) == s_sum[r->first]; if (!ok || !ok2 || a % 0x40000 == 0) log_add(" %08lx: %lu of %lu %s, whole %d %s, first %08lx\n", a, len2, len, ok ? "ok" : "BAD", n3, ok2 ? "ok" : "BAD", q[0]); if (a % 0x20000 == 0) log_write(); }
    close(fd);
}
#endif
bool card_has(const char *name) { const SumRoom *r = find(name); Keep *k = r ? kept(r) : NULL; return k && (int)k->have >= blocks(r); }      // the whole file is in memory
u32 card_size(const char *name) { const SumRoom *r = find(name); return r ? r->size : 0; }
u32 card_room(void) { return s_keepMax; }
bool card_busy(void) { return s_pk != NULL; }
void card_ahead_step(void) {
    if (!s_pk) return;
    if (!block(s_pfd, s_pk->r, s_pk->have, s_pk->p + s_pk->have * BLK) || (int)++s_pk->have >= blocks(s_pk->r)) ahead_stop();
}

void card_list(void) { char l[190]; int n = 0; for (int i = 0; i < NKEEP && n < 170; i++) if (s_keep[i].p) n += snprintf(l + n, sizeof l - n, " %.6s:%lu", s_keep[i].r->name, (unsigned long)s_keep[i].have); log_add("  card has%s, %lu KB\n", l, (unsigned long)(s_keepBytes >> 10)); }
// ---- the smaller files (figures, collision, scenes, tables): the whole file at once into memory, checked like the rooms; the game reads it from there
#undef fopen
typedef struct { u8 *p; int size, at, keep; } Mem;
// DSi: tables, collision and the like (up to 96 KB each, 1.5 MB together) stay in memory after their first use: a border or a door then needs no card for them
#define NSMALL 96
#define SMALL_MAX (96 << 10)
#define SMALL_ALL (1536 << 10)
static struct { u32 key, stamp; u8 *p; int size, open; } s_small[NSMALL]; static u32 s_smallStamp;
static u8 *s_smallPool;
static int small_slot(int size) {                         // a place for a small file; the caller fills it
    if (!s_smallPool && !(s_smallPool = memalign(32, SMALL_ALL))) return -1;
    static Spot sp[NSMALL]; int fr = -1; u32 need = (size + 63) & ~31;
    for (int i = 0; i < NSMALL; i++) { sp[i].p = s_small[i].p; if (!s_small[i].p) { fr = i; continue; } sp[i].size = (s_small[i].size + 63) & ~31; sp[i].stamp = s_small[i].stamp; sp[i].pin = s_small[i].open > 0; }
    if (fr < 0) { for (int i = 0; i < NSMALL; i++) if (!sp[i].pin && (fr < 0 || sp[i].stamp < sp[fr].stamp)) fr = i; if (fr < 0) return -1; s_smallBytes -= s_small[fr].size; s_small[fr].p = sp[fr].p = NULL; }
    int a = window(SMALL_ALL, s_smallPool, need, sp, NSMALL); if (a < 0) return -1;
    for (int i = 0; i < NSMALL; i++) if (s_small[i].p) { u32 b = s_small[i].p - s_smallPool; if (b < a + need && b + sp[i].size > (u32)a) { s_smallBytes -= s_small[i].size; s_small[i].p = NULL; } }
    s_small[fr].p = s_smallPool + a; s_small[fr].size = size; s_small[fr].key = 0; s_small[fr].open = 1; s_small[fr].stamp = ++s_smallStamp; s_smallBytes += size; return fr;
}
static FILE *small_file(int i);
static ssize_t m_read(void *c, void *to, size_t n) { Mem *m = c; if ((int)n > m->size - m->at) n = m->size - m->at; memcpy(to, m->p + m->at, n); m->at += n; return n; }
static __off_t m_seek(void *c, __off_t o, int wh) { Mem *m = c; long a = wh == SEEK_SET ? o : wh == SEEK_CUR ? m->at + o : m->size + o; if (a < 0 || a > m->size) return -1; return m->at = a; }
static int m_close(void *c) { Mem *m = c; if (m->keep < 0) ; else if (m->keep) s_small[m->keep - 1].open--; else free(m->p); free(m); return 0; }
static FILE *small_file(int i) {
    Mem *m = malloc(sizeof *m); if (!m) return NULL;
    m->p = s_small[i].p; m->size = s_small[i].size; m->at = 0; m->keep = i + 1; FILE *f = funopen(m, m_read, NULL, m_seek, m_close); if (!f) { free(m); return NULL; }
    s_small[i].open++; s_small[i].stamp = ++s_smallStamp; return f;
}
int heap_free(void);
static int sum_file(const char *path, u32 *key) {
    u32 k = 0x811c9dc5; for (const u8 *c = (const u8 *)path + 7; *c; c++) k = (k ^ *c) * 0x01000193; *key = k;
    int lo = 0, hi = s_nsf - 1; while (lo <= hi) { int m = (lo + hi) / 2; if (s_sf[m].key == k) return m; if (s_sf[m].key < k) lo = m + 1; else hi = m - 1; } return -1;
}
// DS: one small file read ahead, a block at a time (the collision of the next room); file_open() then gives it from memory. 1 done, 0 more to do, -1 no
static struct { u32 key; u8 *p; int size, have, i, fd; } s_ah = { .fd = -1 };
void file_ahead_drop(void) { if (s_ah.fd >= 0) close(s_ah.fd); free(s_ah.p); memset(&s_ah, 0, sizeof s_ah); s_ah.fd = -1; }
int file_ahead(const char *path) {
    u32 k; int i = s_nsf ? sum_file(path, &k) : -1; if (i < 0) return -1;
    if (s_ah.key != k || !s_ah.p) { file_ahead_drop(); s_ah.size = s_sf[i].size; if (s_ah.size > 160 << 10 || !(s_ah.p = memalign(32, (s_ah.size + 63) & ~31)) || (s_ah.fd = open(path, O_RDONLY)) < 0) { file_ahead_drop(); return -1; } s_ah.key = k; s_ah.i = i; return 0; }
    SumRoom r; r.name[0] = 0; r.first = s_sf[i].first; r.size = s_ah.size; if (s_ah.have < blocks(&r)) { if (!block(s_ah.fd, &r, s_ah.have, s_ah.p + s_ah.have * BLK)) { file_ahead_drop(); return -1; } s_ah.have++; }
    if (s_ah.have < blocks(&r)) return 0;
    if (s_ah.fd >= 0) close(s_ah.fd); s_ah.fd = -1; return 1;
}
FILE *file_open(const char *path, const char *mode) {
    if (!s_nsf || strncmp(path, "nitro:/", 7) || mode[0] != 'r') return fopen(path, mode);
    u32 k = 0x811c9dc5; for (const u8 *c = (const u8 *)path + 7; *c; c++) k = (k ^ *c) * 0x01000193;
    int lo = 0, hi = s_nsf - 1, i = -1; while (lo <= hi) { int m = (lo + hi) / 2; if (s_sf[m].key == k) { i = m; break; } if (s_sf[m].key < k) lo = m + 1; else hi = m - 1; }
    if (i < 0) return fopen(path, mode);
    if (s_ah.p && s_ah.key == k && s_ah.fd < 0) { Mem *m = malloc(sizeof *m); if (m) { m->p = s_ah.p; m->size = s_ah.size; m->at = 0; m->keep = -1; FILE *f = funopen(m, m_read, NULL, m_seek, m_close); if (f) return f; free(m); } }
    if (big_ram()) for (int j = 0; j < NSMALL; j++) if (s_small[j].p && s_small[j].key == k) { FILE *f = small_file(j); if (f) return f; break; }
    int size = s_sf[i].size; if (size > (big_ram() ? 1500 << 10 : 200 << 10) || heap_free() < size + (300 << 10)) return fopen(path, mode);
    int j = big_ram() && size <= SMALL_MAX ? small_slot(size) : -1;
    Mem *m = malloc(sizeof *m); u8 *p = j >= 0 ? s_small[j].p : memalign(32, (size + 63) & ~31); int fd = m && p ? open(path, O_RDONLY) : -1, b = 0, nb = 1; FILE *f = NULL;
    if (fd >= 0) { SumRoom r; r.name[0] = 0; r.first = s_sf[i].first; r.size = size; nb = blocks(&r); while (b < nb && block(fd, &r, b, p + b * BLK)) b++; close(fd); }
    if (j >= 0) {
        s_small[j].open = 0; free(m); if (b == nb) { s_small[j].key = k; f = small_file(j); }
        if (f) return f;
        s_small[j].p = NULL; s_smallBytes -= size; return fopen(path, mode);
    }
    if (b == nb) { m->keep = 0; m->p = p; m->size = size; m->at = 0; f = funopen(m, m_read, NULL, m_seek, m_close); }
    if (f) return f;
    free(m); free(p); return fopen(path, mode);
}

// ---- the log ----------------------------------------------------------------------------------------------------
#ifdef HDK_CHECK
#define LOGMAX 4000000
#else
#define LOGMAX 400000
#endif
static char s_log[3072]; static int s_ln; static char s_logPath[256]; static u32 s_logBytes;
void log_open(const char *savePath) {
    snprintf(s_logPath, sizeof s_logPath, "%s", savePath); char *sl = strrchr(s_logPath, '/'); if (sl) strcpy(sl + 1, "KIRA_LOG.txt"); else return;
    FILE *f = fopen(s_logPath, "ab"); if (!f) { s_logPath[0] = 0; return; } fseek(f, 0, SEEK_END); s_logBytes = ftell(f); fclose(f);
}
void log_add(const char *fmt, ...) { va_list a; va_start(a, fmt); if (s_ln < (int)sizeof s_log - 200) { int n = vsnprintf(s_log + s_ln, 200, fmt, a); s_ln += n > 199 ? 199 : n; } va_end(a); }
static int s_logT;                                         // 0, or since when lines wait that log_later() kept
void log_write(void) {
    s_logT = 0;
    if (!s_logPath[0]) { s_ln = 0; return; }
    if (!s_ln || s_logBytes > LOGMAX) return;
    FILE *f = fopen(s_logPath, "ab"); if (f) { fwrite(s_log, 1, s_ln, f); fclose(f); s_logBytes += s_ln; } s_ln = 0;
}
void log_later(void) { if (s_ln > 1500) log_write(); else if (!s_logT) s_logT = g_vbl | 1; }
void log_idle(void) { if (s_logT && g_vbl - s_logT > 300) log_write(); }      // James stands, or a menu is open
