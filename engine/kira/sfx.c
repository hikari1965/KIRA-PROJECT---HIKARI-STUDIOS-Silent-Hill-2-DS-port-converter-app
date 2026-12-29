// Sound effects: nitro:/sfx/se.hsb (tools/mksfx.py, made from the user's own files), played on the DS sound channels 8..15.
// 'HSB1', u32 samples, ids, doors; samples x { u32 off, bytes; u16 rate, loop }; ids x { u16 id, sample }; doors x u16 se[6]; data
// (DS hardware IMA ADPCM with its 4-byte header). Samples load on first use into a small cache. GPL-3.0-or-later.
#include <stdio.h>
#include <string.h>
#include "hdk.h"
typedef struct { u32 off, bytes; u16 rate, loop; } Smp;
typedef struct { u16 id, smp; } Id;
static FILE *s_f; static Smp *s_s; static Id *s_i; static u16 (*s_d)[6]; static u32 s_h[4];
#define NC 24
static struct { int smp; u8 *d; u32 use; } s_c[NC]; static u32 s_t; static int s_ch, s_chId[8], s_chSmp[8]; static u32 s_bytes;
void sfx_init(void) {
    s_f = fopen("nitro:/sfx/se.hsb", "rb"); if (!s_f) return;
    if (fread(s_h, 4, 4, s_f) != 4 || memcmp(s_h, "HSB1", 4)) { fclose(s_f); s_f = NULL; return; }
    s_s = malloc(s_h[1] * sizeof(Smp)); s_i = malloc(s_h[2] * sizeof(Id)); s_d = malloc(s_h[3] * 12);
    fread(s_s, sizeof(Smp), s_h[1], s_f); fread(s_i, sizeof(Id), s_h[2], s_f); fread(s_d, 12, s_h[3], s_f);
    for (int i = 0; i < NC; i++) s_c[i].smp = -1;
    soundEnable();
}
static u8 *load(int k) {
    int b = 0;
    for (int i = 0; i < NC; i++) { if (s_c[i].smp == k) { s_c[i].use = ++s_t; return s_c[i].d; } if (s_c[i].use < s_c[b].use) b = i; }
    if (s_s[k].bytes > 160000) return NULL;
    while (s_bytes + s_s[k].bytes > 200000) {                     // keep the cache small
        int o = -1; for (int i = 0; i < NC; i++) if (s_c[i].d && (o < 0 || s_c[i].use < s_c[o].use)) o = i;
        if (o < 0) break;
        for (int c = 0; c < 8; c++) if (s_chSmp[c] == s_c[o].smp && s_chId[c]) { soundKill(8 + c); s_chId[c] = 0; }
        s_bytes -= s_s[s_c[o].smp].bytes; free(s_c[o].d); s_c[o].d = NULL; s_c[o].smp = -1; s_c[o].use = 0; b = o;
    }
    if (s_c[b].d) { for (int c = 0; c < 8; c++) if (s_chSmp[c] == s_c[b].smp && s_chId[c]) { soundKill(8 + c); s_chId[c] = 0; } s_bytes -= s_s[s_c[b].smp].bytes; free(s_c[b].d); s_c[b].d = NULL; s_c[b].smp = -1; }
    u8 *d = memalign(32, (s_s[k].bytes + 31) & ~31); if (!d) return NULL;
    fseek(s_f, s_s[k].off, SEEK_SET); fread(d, 1, s_s[k].bytes, s_f); DC_FlushRange(d, s_s[k].bytes);
    s_c[b].smp = k; s_c[b].d = d; s_c[b].use = ++s_t; s_bytes += s_s[k].bytes; return d;
}
static int find(int id) { int lo = 0, hi = s_h[2]; while (lo < hi) { int m = (lo + hi) / 2; if (s_i[m].id < id) lo = m + 1; else hi = m; } return lo < (int)s_h[2] && s_i[lo].id == id ? s_i[lo].smp : -1; }
extern int g_optSound;
#ifdef HDK_EVLOG
u16 g_seLog[32]; u32 g_seN;               // tests: the last sounds asked for
#endif
void sfx_ds(int id, int vol) {
#ifdef HDK_EVLOG
    g_seLog[g_seN++ & 31] = id;
#endif
    vol = (vol > 127 ? 127 : vol) * g_optSound >> 3;
    if (!s_f || id <= 0) return;
    int k = find(id); if (k < 0) return;
    u8 *d = load(k); if (!d) return;
    int c = s_ch++ % 7; if (s_s[k].loop) for (int i = 0; i < 8; i++) if (s_chId[i] == id) return;      // one voice per loop
    soundPlaySampleChannel(8 + c, d, SoundFormat_ADPCM, s_s[k].bytes, s_s[k].rate, vol > 127 ? 127 : vol, 64, s_s[k].loop, 1);
    s_chId[c] = id; s_chSmp[c] = k;
}
void sfx_ds_stop(int id) { for (int c = 0; c < 8; c++) if (s_chId[c] == id) { soundKill(8 + c); s_chId[c] = 0; } }
void sfx_door(int set, int slot) { if (s_f && set > 0 && set < (int)s_h[3] && slot >= 0 && slot < 6) sfx_ds(s_d[set][slot], 127); }

// the portable radio (sound 11042): static on its own channel while vol > 0; call it every frame
void sfx_radio(int vol) {
    static int on, id; if (!s_f) return;
    vol = vol * g_optSound >> 3;
    if (vol <= 0) { if (on) { soundKill(15); s_chId[7] = 0; on = 0; } return; }
    int k = find(11042); if (k < 0) return;
    if (on && s_chId[7] && s_chSmp[7] == k) { if (vol != on) soundSetVolume(id, on = vol); load(k); return; }
    u8 *d = load(k); if (!d) return;
    id = soundPlaySampleChannel(15, d, SoundFormat_ADPCM, s_s[k].bytes, s_s[k].rate, vol, 64, true, 1); s_chId[7] = 11042; s_chSmp[7] = k; on = vol;
}
