// HIKARI DEMAKE KIT engine, game layer - outdoor water: a small wave grid, untextured, that follows the walker (or the scene's
// camera). Places, heights, base greys and wave speeds are the ones the open 3DS port documents (sh23ds water.c). GPL-3.0-or-later.
#include "hdk.h"
#include "compat.h"
#include "events.h"
#include <math.h>
#define N 14
#define CELL 2                                      // m; N x CELL = 28 m, the fog hides the edge
typedef struct { int amp, k, w, dx, dz; } Wv;       // mm, angle per m, angle per frame (1/60 s), direction
static const Wv W[3] = { { 40, 2100, 105, 3, 4 }, { 24, 1700, 210, -4, 3 }, { 44, 1500, 155, 1, 5 } };
extern volatile int g_vbl; extern bool g_boat;
void water_draw(void) {
    static char room[8]; static int kind, tick;     // kind 0 none, 1 lake, 2 cemetery lake
    const Tile *t = tile_of(g_room.name); if (!t) return;
    fx px = g_demoOn ? g_e.tx : g_e.pl.x, pz = g_demoOn ? g_e.tz : g_e.pl.z;
    float X = (px / 4096.0f + t->ox) * 500, Z = -(pz / 4096.0f + t->oz) * 500;      // stage units
    if (strncmp(room, g_room.name, 7) || !(++tick & 31)) {
        strncpy(room, g_room.name, 7); int id = bgm_room_id(ev_glb_crd(), X, Z);
        kind = id == 0xe || (ev_stage() == 38 && g_room.name[0] == 'c' && g_room.name[1] == 'd') ? 1 : id == 3 ? 2 : 0;
    }
    if (!kind || (kind == 1 && Z > -12100) || (kind == 2 && !g_demoOn && (Z < -4000 || X < -20200))) return;
    float y = (kind == 1 ? (g_boat || g_demoOn ? -3680 : -3550) : -3500) / 500.0f - t->oy;
    int nx = N, nz = N; fx x0, z0;                  // grid corner, room-local
    if (kind == 1) { x0 = (((px >> 12) / CELL) - N / 2) * CELL * 4096; z0 = (((pz >> 12) / CELL) - N / 2) * CELL * 4096; }
    else { nx = 15; nz = 10; x0 = (fx)((-33.6f - t->ox) * 4096); z0 = (fx)((-4.2f - 20.0f - t->oz) * 4096); }
    static s16 h[2][N + 2]; static u16 col[N + 2]; int f = g_vbl;
    glPushMatrix(); glTranslatef32(x0, (fx)(y * 4096), z0); glScalef32(4 << 12, 4 << 12, 4 << 12);
    glBindTexture(GL_TEXTURE_2D, 0);
    glPolyFmt(POLY_ALPHA(kind == 1 ? 31 : 12) | POLY_CULL_NONE | POLY_FOG | POLY_RENDER_FAR_POLYS | POLY_ID(5));
    int bx = x0 >> 12, bz = z0 >> 12, base = kind == 1 ? 3 : 6;
    for (int r = 0; r <= nz; r++) {
        s16 *a = h[r & 1], *b = h[(r & 1) ^ 1];
        for (int i = 0; i <= nx; i++) {
            int s = 0, wx = bx + i * CELL, wz = bz + r * CELL;
            for (int k = 0; k < 3; k++) s += isin((((wx * W[k].dx + wz * W[k].dz) * W[k].k / 5) + f * W[k].w) & 32767) * W[k].amp / 1000;
            a[i] = (s16)(s >> 2);                   // fx12 m / 4 (the matrix scales by 4)
        }
        if (r) {
            glBegin(GL_QUAD_STRIP);
            for (int i = 0; i <= nx; i++) {
                int sl = (a[i] - b[i]) + (i ? b[i] - b[i - 1] : 0), c = base + 3 + sl / 14; c = c < base ? base : c > base + 9 ? base + 9 : c;
                u16 now = RGB15(c, c, c);
                glColor(r > 1 ? col[i] : now); glVertex3v16(i * CELL * 1024, b[i], (r - 1) * CELL * 1024);
                glColor(now); glVertex3v16(i * CELL * 1024, a[i], r * CELL * 1024); col[i] = now;
            }
            glEnd();
        }
    }
    glPopMatrix(1);
    if (kind == 1) {                                   // flat water on to the horizon around the waves, cut fine enough for the fog
        static const s8 D[9][2] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 } };
        static const s16 R[5] = { N * CELL * 32 - 20, N * CELL * 32 + 256, N * CELL * 32 + 640, 2200, 5400 };      // m x 64
        int g = base + 3; glPushMatrix(); glTranslatef32(x0 + N * CELL * 2048, (fx)((y - .03f) * 4096), z0 + N * CELL * 2048); glScalef32(64 << 12, 64 << 12, 64 << 12); glColor(RGB15(g, g, g));
        for (int k = 0; k < 4; k++) { glBegin(GL_QUAD_STRIP); for (int i = 0; i < 9; i++) for (int j = 0; j < 2; j++) glVertex3v16(D[i][0] * R[k + j], 0, D[i][1] * R[k + j]); glEnd(); }
        glPopMatrix(1);
    }
}
