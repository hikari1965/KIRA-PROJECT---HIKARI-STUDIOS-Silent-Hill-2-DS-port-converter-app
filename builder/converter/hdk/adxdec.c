// HIKARI DEMAKE KIT - CRI ADX decoder (standard ADX, encoding type 3, unencrypted), for the
// converter: reads a user's own ADX stream, writes 16-bit PCM. Format per public documentation
// (multimedia.cx wiki "CRI ADX"): big-endian header, 18-byte blocks = 16-bit scale + 32 signed
// 4-bit samples, prediction from the two previous samples with coefficients from the high-pass
// cutoff. Channels are interleaved block by block.
#include <math.h>
#include <stdint.h>
#include <string.h>

static int rd16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

// header -> fills info[0..5] = data offset, channels, rate, samples, block size, encryption flags.
// returns 0 on success, -1 if this is not a decodable ADX
int adx_info(const uint8_t *b, int n, int *info) {
    if (n < 0x14 || b[0] != 0x80 || b[1] != 0x00) return -1;
    int off = rd16(b + 2) + 4;
    if (b[4] != 3 || b[6] != 4) return -1;          // standard ADX, 4 bits per sample only
    info[0] = off; info[1] = b[7]; info[2] = (int)rd32(b + 8); info[3] = (int)rd32(b + 12);
    info[4] = b[5]; info[5] = b[0x13];
    if (info[1] < 1 || info[1] > 2 || info[4] != 18 || off > n) return -1;
    return 0;
}

// decode up to max_samples per channel into out (interleaved s16). returns samples per channel.
int adx_decode(const uint8_t *b, int n, int16_t *out, int max_samples) {
    int info[6];
    if (adx_info(b, n, info)) return -1;
    if (info[5] & 0x08) return -2;                  // encrypted streams are not supported
    int off = info[0], ch = info[1], rate = info[2], total = info[3];
    int hp = rd16(b + 0x10);
    double a = sqrt(2.0) - cos(2.0 * M_PI * hp / rate);
    double bb = sqrt(2.0) - 1.0;
    double c = (a - sqrt((a + bb) * (a - bb))) / bb;
    int coef1 = (int)floor(c * 8192.0), coef2 = (int)floor(c * c * -4096.0);
    int hist1[2] = {0, 0}, hist2[2] = {0, 0};
    if (total > max_samples) total = max_samples;
    int done = 0;
    const uint8_t *p = b + off;
    while (done < total) {
        if (p + 18 * ch > b + n) break;
        int cnt = total - done < 32 ? total - done : 32;
        for (int k = 0; k < ch; k++) {
            const uint8_t *blk = p + 18 * k;
            int scale = rd16(blk);
            if (scale & 0x8000) { total = done; break; }   // end marker block
            for (int i = 0; i < cnt; i++) {
                int nib = blk[2 + i / 2];
                nib = (i & 1) ? (nib & 15) : (nib >> 4);
                if (nib & 8) nib -= 16;
                int s = nib * scale + ((coef1 * hist1[k] + coef2 * hist2[k]) >> 12);
                if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
                hist2[k] = hist1[k]; hist1[k] = s;
                out[(done + i) * ch + k] = (int16_t)s;
            }
        }
        done += cnt;
        p += 18 * ch;
    }
    return done;
}
