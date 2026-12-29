// HIKARI DEMAKE KIT - streamed audio (HDKA files): one voice / movie sound and one looping music file mixed into one stream.
// Format 0 = signed 8-bit PCM (converter/hdkmedia.py), 1 = IMA ADPCM, 4-bit, low nibble first, start predictor 0 / index 0
// (tools/ima.c). The stream is filled from the main loop (manual mode), so card reads never run in an interrupt.
// HIKARI CODER for AKIRA, 2026. GPL-3.0-or-later.
#include <stdio.h>
#include <string.h>
#include <maxmod9.h>
#include "hdk.h"

#define RATE 16000
typedef struct { char magic[4]; u16 version, format; u32 rate, samples; } HdaHeader;
typedef struct { FILE *f; HdaHeader h; u32 pos, read; u32 frac, step; int cur, prev; int pred, idx; bool loop; u8 buf[2048]; int bn, bp, nib; int vol; } Src;
static Src s_v, s_m;                               // voice / movie, music
static bool s_open;

static const s16 s_stepT[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
static const s8 s_idxT[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static inline int byte_(Src *s) {
    if (s->bp >= s->bn) { s->bn = fread(s->buf, 1, sizeof s->buf, s->f); s->bp = 0; if (s->bn <= 0) { s->bn = 0; return 0; } }
    return s->buf[s->bp++];
}
static inline int sample(Src *s) {
    if (s->h.format == 0) return (s8)byte_(s) << 8;
    int n; if (s->nib < 0) { int b = byte_(s); n = b & 15; s->nib = b >> 4; } else { n = s->nib; s->nib = -1; }
    int st = s_stepT[s->idx], d = st >> 3; if (n & 4) d += st; if (n & 2) d += st >> 1; if (n & 1) d += st >> 2;
    s->pred += n & 8 ? -d : d; if (s->pred > 32767) s->pred = 32767; if (s->pred < -32768) s->pred = -32768;
    s->idx += s_idxT[n & 7]; if (s->idx < 0) s->idx = 0; if (s->idx > 88) s->idx = 88;
    return s->pred;
}
int g_optMusic = 8, g_optSound = 8;                 // the options page: 0..8
ARM_CODE ITCM_CODE __attribute__((noinline)) static void mix(Src *s, int *out, int n, int vol) {
    for (int i = 0; i < n; i++) {
        if (s->h.format == 1 && s->bp < s->bn && s->nib < 0) {      // the usual case, with everything in registers: two samples a byte until the block, the file or the output ends
            const u8 *b = s->buf + s->bp, *e = s->buf + s->bn; const u32 step = s->step; u32 fr = s->frac, pos = s->pos; const u32 all = s->h.samples; int cur = s->cur, prev = s->prev, pred = s->pred, idx = s->idx, byte = 0, half = 0;
            while (i < n) {
                u32 f = fr + step; bool stop = false;
                while (f >= 65536) {
                    if (pos >= all || (!half && b >= e)) { stop = true; break; }
                    int q; if (half) { q = byte; half = 0; } else { byte = *b++; q = byte & 15; byte >>= 4; half = 1; }
                    int st = s_stepT[idx], d = st >> 3; if (q & 4) d += st; if (q & 2) d += st >> 1; if (q & 1) d += st >> 2;
                    pred += q & 8 ? -d : d; if (pred > 32767) pred = 32767; if (pred < -32768) pred = -32768;
                    idx += s_idxT[q & 7]; if (idx < 0) idx = 0; if (idx > 88) idx = 88;
                    prev = cur; cur = pred; pos++; f -= 65536;
                }
                if (stop) { fr = f - step; break; }      // the slow way below takes this one over (what of it was done is kept: fr may be under 0, and comes back with its step)
                fr = f; out[i++] += ((prev + (((cur - prev) * (int)(f >> 4)) >> 12)) * vol) >> 8;
            }
            s->bp = b - s->buf; s->frac = fr; s->pos = pos; s->cur = cur; s->prev = prev; s->pred = pred; s->idx = idx; s->nib = half ? byte : -1;
            if (i >= n) return;
        }
        s->frac += s->step;
        while (s->frac >= 65536) {
            s->frac -= 65536; s->prev = s->cur;
            if (s->pos >= s->h.samples) {
                if (!s->loop) { s->cur = 0; s->pos = s->h.samples; s->frac = 0; return; }
                fseek(s->f, sizeof(HdaHeader), SEEK_SET); s->bn = s->bp = 0; s->nib = -1; s->pred = s->idx = 0; s->pos = 0;
            }
            s->cur = sample(s); s->pos++;
        }
        out[i] += ((s->prev + (((s->cur - s->prev) * (int)(s->frac >> 4)) >> 12)) * vol) >> 8;
    }
}
ARM_CODE ITCM_CODE __attribute__((noinline)) static void clip16(s16 *d, const int *a, int n) { while (n--) { int v = *a++; *d++ = v > 32767 ? 32767 : v < -32768 ? -32768 : v; } }
static mm_word fill(mm_word length, mm_addr dest, mm_stream_formats format) {
    (void)format; static int acc[1024]; s16 *d = dest; int left = length;
    while (left > 0) {
        int n = left > 1024 ? 1024 : left; memset(acc, 0, n * 4);
        if (s_m.f) mix(&s_m, acc, n, s_m.vol * g_optMusic >> 3);
        if (s_v.f) mix(&s_v, acc, n, s_v.vol);
        clip16(d, acc, n);
        d += n; left -= n;
    }
    return length;
}
void audio_init(void) {
    mm_ds_system sys = { .mod_count = 0, .samp_count = 0, .mem_bank = NULL, .fifo_channel = FIFO_MAXMOD };
    mmInit(&sys);
    mmLockChannels(0xFF00);                        // channels 8..15 stay free for sound effects (libnds)
}
static void close_(Src *s) { if (s->f) fclose(s->f); s->f = NULL; }
static bool open_(Src *s, const char *name, bool loop, int vol) {
    close_(s); char path[64]; snprintf(path, sizeof path, "nitro:/audio/%s.hda", name);
    s->f = fopen(path, "rb"); if (!s->f) return false;
    if (fread(&s->h, sizeof s->h, 1, s->f) != 1 || memcmp(s->h.magic, "HDKA", 4) || s->h.format > 1) { close_(s); return false; }
    setvbuf(s->f, NULL, _IONBF, 0);
    s->pos = 0; s->frac = 0; s->step = (u32)((u64)s->h.rate * 65536 / RATE); s->cur = s->prev = s->pred = s->idx = 0; s->nib = -1; s->bn = s->bp = 0;
    s->loop = loop; s->vol = vol;
    if (!s_open) {
        mm_stream st = { .sampling_rate = RATE, .buffer_length = 4096, .callback = fill, .format = MM_STREAM_16BIT_MONO, .timer = MM_TIMER0, .manual = true };
        mmStreamOpen(&st); s_open = true;
    }
    return true;
}
bool audio_play(const char *name) { return open_(&s_v, name, false, 256); }
void audio_stop(void) { close_(&s_v); }
u32 audio_ms(void) { return s_v.f && s_v.h.rate ? (u32)((u64)s_v.pos * 1000 / s_v.h.rate) : 0; }
bool audio_playing(void) { return s_v.f && s_v.pos < s_v.h.samples; }
bool audio_music(const char *name) { if (!name) { close_(&s_m); return true; } return open_(&s_m, name, true, 110); }
void audio_music_vol(int v) { s_m.vol = v; }
void audio_update(void) {
    if (!s_open) return;
    mmStreamUpdate();
    if (s_v.f && s_v.pos >= s_v.h.samples) close_(&s_v);
}
