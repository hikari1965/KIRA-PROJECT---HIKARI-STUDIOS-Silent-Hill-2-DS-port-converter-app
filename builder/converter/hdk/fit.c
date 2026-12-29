// fit.c : the inner loop of tex4x4set.py in C, the same numbers to the last bit (same order of the sums). GPL-3.0-or-later
#include <emmintrin.h>
#include <stdint.h>
// B: n blocks of 16 texels of 3 channels; cut: n x 16; F: m palettes of 4 colours of 3 channels -> best palette, 16 colour numbers and the error of each block
void fit(const double *B, const uint8_t *cut, long n, const double *F, long m, int64_t *best, int64_t *ix, double *er) {
    for (long i = 0; i < n; i++) {
        const double *b = B + i * 48; const uint8_t *c = cut + i * 16; int has = 0; for (int t = 0; t < 16; t++) has |= c[t];
        double low = 0; long at = -1; int8_t kb[16] = {0};
        for (long p = 0; p < m; p++) {
            const double *f = F + p * 12; double e[16]; int8_t k[16];
            __m128d r0 = _mm_set_pd(f[3], f[0]), g0 = _mm_set_pd(f[4], f[1]), b0 = _mm_set_pd(f[5], f[2]), r1 = _mm_set_pd(f[9], f[6]), g1 = _mm_set_pd(f[10], f[7]), b1 = _mm_set_pd(f[11], f[8]);
            for (int t = 0; t < 16; t++) {
                __m128d r = _mm_set1_pd(b[t * 3]), g = _mm_set1_pd(b[t * 3 + 1]), l = _mm_set1_pd(b[t * 3 + 2]), x, y, z; double d[4];
                x = _mm_sub_pd(r, r0); y = _mm_sub_pd(g, g0); z = _mm_sub_pd(l, b0); _mm_storeu_pd(d, _mm_add_pd(_mm_add_pd(_mm_mul_pd(x, x), _mm_mul_pd(y, y)), _mm_mul_pd(z, z)));
                x = _mm_sub_pd(r, r1); y = _mm_sub_pd(g, g1); z = _mm_sub_pd(l, b1); _mm_storeu_pd(d + 2, _mm_add_pd(_mm_add_pd(_mm_mul_pd(x, x), _mm_mul_pd(y, y)), _mm_mul_pd(z, z)));
                if (has) d[3] = 1e9;
                int q = 0; double v = d[0]; for (int j = 1; j < 4; j++) if (d[j] < v) { v = d[j]; q = j; }
                k[t] = q; e[t] = c[t] ? 0 : v;
            }
            double s[8]; for (int t = 0; t < 8; t++) s[t] = e[t] + e[t + 8];           // numpy's own order for sixteen numbers
            double w = ((s[0] + s[1]) + (s[2] + s[3])) + ((s[4] + s[5]) + (s[6] + s[7]));
            if (at < 0 || w < low) { low = w; at = p; for (int t = 0; t < 16; t++) kb[t] = k[t]; }
        }
        best[i] = at; er[i] = low; for (int t = 0; t < 16; t++) ix[i * 16 + t] = kb[t];
    }
}
// outline_ok of simplify.py: do all points removed along the outline stay within tol of the new edge u-w? V: corners; a, b: the points already removed on both old edges; the point v itself comes last
static int far_(const double *p, const double *e, double l2, const double *q, double t2) {
    double x = q[0] - p[0], y = q[1] - p[1], z = q[2] - p[2], s = (x * e[0] + y * e[1] + z * e[2]) / l2; s = s < 0 ? 0 : s > 1 ? 1 : s;
    x = p[0] + s * e[0] - q[0]; y = p[1] + s * e[1] - q[1]; z = p[2] + s * e[2] - q[2]; return x * x + y * y + z * z > t2;
}
int outline(const double *V, long u, long v, long w, const double *a, long na, const double *b, long nb, double t2) {
    const double *p = V + 3 * u, *q = V + 3 * w; double e[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, l2 = e[0] * e[0] + e[1] * e[1] + e[2] * e[2]; if (l2 < 1e-12) return 0;
    if (far_(p, e, l2, V + 3 * v, t2)) return 0;
    for (long i = 0; i < na; i++) if (far_(p, e, l2, a + 3 * i, t2)) return 0;
    for (long i = 0; i < nb; i++) if (far_(p, e, l2, b + 3 * i, t2)) return 0;
    return 1;
}
