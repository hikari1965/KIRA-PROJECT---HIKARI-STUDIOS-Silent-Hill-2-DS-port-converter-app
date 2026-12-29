// The way of the opening (AKIRA 2026-12-26): from the car, once James has the map, over the path through the forest to the well and the cemetery gate he
// keeps to the road the scene's cameras are set on. A lane = the middle line of that road and half its width; at its border he slides along. Points: the
// widest way over the rooms' own floor (measured on their collision grid). GPL-3.0-or-later.
#include <string.h>
#include <math.h>
#include "hdk.h"
bool script_flag(int f);
typedef struct { const char *room; bool map; s16 half, n; s16 p[10][2]; } Lane;
static const Lane s_lane[] = {
    { "ob01", true, 300, 4, { {1000,-350}, {-1000,-350}, {-1550,-1000}, {-1550,-1250} } },
    { "ca04", false, 200, 7, { {-475,1375}, {150,1425}, {300,1250}, {300,275}, {-150,-300}, {-300,-650}, {-250,-2400} } },
    { "ca12", false, 230, 9, { {-371,1650}, {-125,1475}, {-75,1150}, {550,525}, {550,-800}, {640,-900}, {275,-800}, {-275,-1350}, {-225,-2150} } },
};
static float near_pt(const Lane *l, float x, float z, float *qx, float *qz) {
    float best = 1e12f;
    for (int i = 0; i + 1 < l->n; i++) {
        float ax = l->p[i][0], az = l->p[i][1], dx = l->p[i + 1][0] - ax, dz = l->p[i + 1][1] - az;
        float t = ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz); t = t < 0 ? 0 : t > 1 ? 1 : t;
        float px = ax + dx * t, pz = az + dz * t, d = (x - px) * (x - px) + (z - pz) * (z - pz); if (d < best) { best = d; *qx = px; *qz = pz; }
    }
    return sqrtf(best);
}
// a step of the walker: what would leave the lane is turned along its border. Someone outside may always come nearer
void lane_step(fx x, fx z, fx *dx, fx *dz) {
    const Lane *l = NULL; for (unsigned i = 0; i < sizeof s_lane / sizeof *s_lane; i++) if (!strcmp(s_lane[i].room, g_room.name)) l = &s_lane[i];
    if (!l || (l->map && !script_flag(0))) return;
    const float K = 100.0f / 4096; float X = x * K, Z = z * K, NX = (x + *dx) * K, NZ = (z + *dz) * K, qx = 0, qz = 0;
    float d1 = near_pt(l, NX, NZ, &qx, &qz); if (d1 <= l->half) return;
    float ux, uz, d0 = near_pt(l, X, Z, &ux, &uz); float lim = d0 > l->half ? d0 : l->half; if (d1 <= lim) return;
    *dx = (fx)((qx + (NX - qx) * lim / d1 - X) / K); *dz = (fx)((qz + (NZ - qz) * lim / d1 - Z) / K);
}
