// HIKARI DEMAKE KIT - visibility helper for the converter (GPL-3.0-or-later).
// Renders a triangle-ID buffer from many camera views and marks, per view group, which
// triangles cover at least one pixel. Opaque triangles write depth; transparent ones only test it.
// Built on first use by converter/hdk/visibility.py (cc -O2 -shared).
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, z, w; } V4;

static void look_at(const float *e, const float *t, float m[12]) {
    float f[3] = { t[0] - e[0], t[1] - e[1], t[2] - e[2] };
    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (l < 1e-6f) { f[0] = 0; f[1] = 0; f[2] = -1; l = 1; }
    f[0] /= l; f[1] /= l; f[2] /= l;
    float up[3] = { 0, 1, 0 };
    if (fabsf(f[1]) > 0.999f) { up[1] = 0; up[2] = 1; }
    float s[3] = { f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0] };
    l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    s[0] /= l; s[1] /= l; s[2] /= l;
    float u[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0] };
    // rows: right, up, -forward; columns 0-2 rotation, translation folded in
    m[0] = s[0]; m[1] = s[1]; m[2] = s[2];  m[3] = -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]);
    m[4] = u[0]; m[5] = u[1]; m[6] = u[2];  m[7] = -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]);
    m[8] = -f[0]; m[9] = -f[1]; m[10] = -f[2]; m[11] = (f[0] * e[0] + f[1] * e[1] + f[2] * e[2]);
}

// camera space (x right, y up, z = distance in front)
static void to_cam(const float m[12], const float *p, float o[3]) {
    o[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
    o[1] = m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7];
    o[2] = -(m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]);
}

static void raster(const float c[3][3], int W, int H, float sx, float sy, float *zb, int *ib, int id, int write,
                   unsigned char *mark) {
    float X[3], Y[3], Z[3];
    for (int k = 0; k < 3; k++) {
        X[k] = (c[k][0] / c[k][2] * sx + 1.0f) * 0.5f * W;
        Y[k] = (1.0f - c[k][1] / c[k][2] * sy) * 0.5f * H;
        Z[k] = 1.0f / c[k][2];   // 1/z interpolates linearly in screen space
    }
    float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (fabsf(area) < 1e-9f) return;
    int x0 = (int)floorf(fminf(X[0], fminf(X[1], X[2]))), x1 = (int)ceilf(fmaxf(X[0], fmaxf(X[1], X[2])));
    int y0 = (int)floorf(fminf(Y[0], fminf(Y[1], Y[2]))), y1 = (int)ceilf(fmaxf(Y[0], fmaxf(Y[1], Y[2])));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    if (y1 > H - 1) y1 = H - 1;
    float inv = 1.0f / area;
    for (int y = y0; y <= y1; y++) {
        float py = y + 0.5f;
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f;
            float w0 = ((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) * inv;
            float w1 = ((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float iz = w0 * Z[0] + w1 * Z[1] + w2 * Z[2];
            int k = y * W + x;
            if (iz <= zb[k]) continue;
            if (write) { zb[k] = iz; ib[k] = id; }
            else { mark[id] = 1; return; }   // transparent: in front of the opaque depth = seen
        }
    }
}

// clip a camera-space triangle against z >= nearz, then raster the 1 or 2 pieces
static void clip_raster(float c[3][3], float nearz, float farz, int W, int H, float sx, float sy,
                        float *zb, int *ib, int id, int write, unsigned char *mark) {
    if (c[0][2] > farz && c[1][2] > farz && c[2][2] > farz) return;
    float poly[4][3];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        float *a = c[i], *b = c[(i + 1) % 3];
        int ain = a[2] >= nearz, bin = b[2] >= nearz;
        if (ain) { memcpy(poly[n++], a, sizeof(float) * 3); }
        if (ain != bin) {
            float t = (nearz - a[2]) / (b[2] - a[2]);
            for (int k = 0; k < 3; k++) poly[n][k] = a[k] + (b[k] - a[k]) * t;
            n++;
        }
    }
    if (n < 3) return;
    float t1[3][3];
    memcpy(t1[0], poly[0], 12); memcpy(t1[1], poly[1], 12); memcpy(t1[2], poly[2], 12);
    raster(t1, W, H, sx, sy, zb, ib, id, write, mark);
    if (n == 4) {
        memcpy(t1[1], poly[2], 12); memcpy(t1[2], poly[3], 12);
        raster(t1, W, H, sx, sy, zb, ib, id, write, mark);
    }
}

// tri: T x 9 floats; transparent: T bytes (1 = does not occlude)
// views: V x 10 floats (eye xyz, target xyz, fovy radians, aspect, near, far); group: V ints
// seen: G x T bytes, set to 1 where triangle t covers a pixel in some view of group g
int hdk_vis(const float *tri, const unsigned char *transparent, int T, const float *views, const int *group,
            int V, int W, int H, unsigned char *seen) {
    float *zb = malloc(sizeof(float) * W * H);
    int *ib = malloc(sizeof(int) * W * H);
    if (!zb || !ib) { free(zb); free(ib); return -1; }
    for (int v = 0; v < V; v++) {
        const float *vw = views + v * 10;
        float m[12];
        look_at(vw, vw + 3, m);
        float sy = 1.0f / tanf(vw[6] * 0.5f), sx = sy / vw[7];
        for (int k = 0; k < W * H; k++) { zb[k] = 0; ib[k] = -1; }
        unsigned char *s = seen + (size_t)group[v] * T;
        for (int pass = 0; pass < 2; pass++) {
            for (int t = 0; t < T; t++) {
                if ((pass == 0) == (transparent[t] != 0)) continue;
                float c[3][3];
                for (int k = 0; k < 3; k++) to_cam(m, tri + t * 9 + k * 3, c[k]);
                if (pass == 1 && s[t]) continue;
                clip_raster(c, vw[8], vw[9], W, H, sx, sy, zb, ib, t, pass == 0, s);
            }
            if (pass == 0)
                for (int k = 0; k < W * H; k++)
                    if (ib[k] >= 0) s[ib[k]] = 1;
        }
    }
    free(zb);
    free(ib);
    return 0;
}

// ---- textured offline rendering support: per pixel triangle id + perspective-correct barycentrics
// c: camera-space corners, sb: each corner's barycentrics in the SOURCE triangle (b0, b1)
static const float *s_peel;   // depth peeling: only fragments farther than this (1/z smaller)
static void raster_b(const float c[3][3], const float sb[3][2], int W, int H, float sx, float sy,
                     float *zb, int *ib, float *bb, int id) {
    float X[3], Y[3], Z[3];
    for (int k = 0; k < 3; k++) {
        X[k] = (c[k][0] / c[k][2] * sx + 1.0f) * 0.5f * W;
        Y[k] = (1.0f - c[k][1] / c[k][2] * sy) * 0.5f * H;
        Z[k] = 1.0f / c[k][2];
    }
    float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (fabsf(area) < 1e-9f) return;
    int x0 = (int)floorf(fminf(X[0], fminf(X[1], X[2]))), x1 = (int)ceilf(fmaxf(X[0], fmaxf(X[1], X[2])));
    int y0 = (int)floorf(fminf(Y[0], fminf(Y[1], Y[2]))), y1 = (int)ceilf(fmaxf(Y[0], fmaxf(Y[1], Y[2])));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    if (y1 > H - 1) y1 = H - 1;
    float inv = 1.0f / area;
    for (int y = y0; y <= y1; y++) {
        float py = y + 0.5f;
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f;
            float w0 = ((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) * inv;
            float w1 = ((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float iz = w0 * Z[0] + w1 * Z[1] + w2 * Z[2];
            int k = y * W + x;
            if (iz <= zb[k]) continue;
            if (s_peel && iz >= s_peel[k] * 0.99999f) continue;
            zb[k] = iz; ib[k] = id;
            float p0 = w0 * Z[0] / iz, p1 = w1 * Z[1] / iz, p2 = 1.0f - p0 - p1;   // perspective-correct
            bb[2 * k] = p0 * sb[0][0] + p1 * sb[1][0] + p2 * sb[2][0];
            bb[2 * k + 1] = p0 * sb[0][1] + p1 * sb[1][1] + p2 * sb[2][1];
        }
    }
}

// One view (eye xyz, target xyz, fovy, aspect, near, far). skip: T bytes or NULL.
// out_id: W*H ints (-1 = empty), out_b: W*H*2 floats (b0, b1 in the source triangle), out_z: 1/z
int hdk_render(const float *tri, const unsigned char *skip, int T, const float *vw, int W, int H,
               int *out_id, float *out_b, float *out_z, const float *peel) {
    s_peel = peel;
    float m[12];
    look_at(vw, vw + 3, m);
    float sy = 1.0f / tanf(vw[6] * 0.5f), sx = sy / vw[7], nearz = vw[8];
    for (int k = 0; k < W * H; k++) { out_z[k] = 0; out_id[k] = -1; out_b[2 * k] = out_b[2 * k + 1] = 0; }
    static const float B[3][2] = { { 1, 0 }, { 0, 1 }, { 0, 0 } };
    for (int t = 0; t < T; t++) {
        if (skip && skip[t]) continue;
        float c[3][3];
        for (int k = 0; k < 3; k++) to_cam(m, tri + t * 9 + k * 3, c[k]);
        if (c[0][2] > vw[9] && c[1][2] > vw[9] && c[2][2] > vw[9]) continue;
        float poly[4][3], pb[4][2];
        int n = 0;
        for (int i = 0; i < 3; i++) {
            int j = (i + 1) % 3;
            int ain = c[i][2] >= nearz, bin = c[j][2] >= nearz;
            if (ain) { memcpy(poly[n], c[i], 12); pb[n][0] = B[i][0]; pb[n][1] = B[i][1]; n++; }
            if (ain != bin) {
                float u = (nearz - c[i][2]) / (c[j][2] - c[i][2]);
                for (int k = 0; k < 3; k++) poly[n][k] = c[i][k] + (c[j][k] - c[i][k]) * u;
                pb[n][0] = B[i][0] + (B[j][0] - B[i][0]) * u; pb[n][1] = B[i][1] + (B[j][1] - B[i][1]) * u;
                n++;
            }
        }
        for (int q = 1; q + 1 < n; q++) {
            float tc[3][3], tb[3][2];
            memcpy(tc[0], poly[0], 12); memcpy(tc[1], poly[q], 12); memcpy(tc[2], poly[q + 1], 12);
            memcpy(tb[0], pb[0], 8); memcpy(tb[1], pb[q], 8); memcpy(tb[2], pb[q + 1], 8);
            raster_b(tc, tb, W, H, sx, sy, out_z, out_id, out_b, t);
        }
    }
    return 0;
}

// ---- DS polygon count per view: triangles that face the camera and are (partly) on screen,
// i.e. what reaches polygon RAM after back-face culling and clipping. out: V ints.
// wt: per-triangle weight (NULL = 1): a triangle drawn as half of a DS quad counts 0.5
int hdk_count(const float *tri, int T, const float *views, int V, int *out, const float *wt) {
    for (int v = 0; v < V; v++) {
        const float *vw = views + v * 10;
        float m[12];
        look_at(vw, vw + 3, m);
        float sy = 1.0f / tanf(vw[6] * 0.5f), sx = sy / vw[7], nearz = vw[8], farz = vw[9];
        float n = 0;
        for (int t = 0; t < T; t++) {
            const float *a = tri + t * 9, *b = a + 3, *c = a + 6;
            float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
            if (nx * (vw[0] - a[0]) + ny * (vw[1] - a[1]) + nz * (vw[2] - a[2]) <= 0) continue;   // back face
            float cc[3][3];
            for (int k = 0; k < 3; k++) to_cam(m, a + k * 3, cc[k]);
            if (cc[0][2] < nearz && cc[1][2] < nearz && cc[2][2] < nearz) continue;
            if (cc[0][2] > farz && cc[1][2] > farz && cc[2][2] > farz) continue;
            // screen-space bounding box of the near-clipped polygon (corners behind the near plane
            // are moved onto it along their edges)
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 2; j++) {
                    const float *p = cc[i], *q = cc[(i + 1 + j) % 3];
                    float P2[3];
                    if (p[2] >= nearz) { P2[0] = p[0]; P2[1] = p[1]; P2[2] = p[2]; }
                    else if (q[2] >= nearz) {
                        float u = (nearz - p[2]) / (q[2] - p[2]);
                        for (int k = 0; k < 3; k++) P2[k] = p[k] + (q[k] - p[k]) * u;
                    } else continue;
                    float X = P2[0] / P2[2] * sx, Y = P2[1] / P2[2] * sy;
                    if (X < x0) x0 = X;
                    if (X > x1) x1 = X;
                    if (Y < y0) y0 = Y;
                    if (Y > y1) y1 = Y;
                }
            }
            if (x1 < -1 || x0 > 1 || y1 < -1 || y0 > 1) continue;
            n += wt ? wt[t] : 1.0f;
        }
        out[v] = (int)(n + 0.5f);
    }
    return 0;
}
