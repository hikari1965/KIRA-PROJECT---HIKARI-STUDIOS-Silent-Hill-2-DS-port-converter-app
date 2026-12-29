// The original camera and the original depth fog on the DS (GPL-3.0, as sh2cam.c and the rest of this folder).
// Camera: sh2cam.c is the sh23ds port's translation of the game's own camera module; this file is what gamecam.c is there: it feeds James'
// position in, takes eye, look direction and lens out. The roads (all .cam files of the area, the area-wide <area>GB.cam first) come from
// nitro:/cam/<area>.cam (tools/mkcamfog.py). Fog: the room records of lighting.txt, PC formula visibility = A + B / w.
#include <math.h>
#include <nds.h>
#include "../source/hdk.h"
#include "sh2cam.h"
#include "events.h"
#ifndef KIRA_ZOOM
#define KIRA_ZOOM 1.60f                 // 1 = the original's lens (1.15, 1.30 and 1.45 in the builds before; closer still: AKIRA, 2026-12-29)
#endif

static _VC_ROAD_DATA *s_roads, *s_list[2]; static char s_area[3]; static bool s_started;
static float s_last[3]; static int s_lastYaw; bool g_gcam;                    // the original camera is in charge
u32 g_gcamUs;
int g_camDbg[4];                      // tests: changes to the stand-in camera and back, cuts, largest step without a cut (cm), pictures

static bool area_load(const char *room) {
    char a[3] = { room[0], room[1], 0 }; if (!strcmp(a, s_area)) return s_roads != NULL;
    strcpy(s_area, a); free(s_roads); s_roads = NULL; sh2cam_forget_roads();
    char p[32]; snprintf(p, sizeof p, "nitro:/cam/%s.cam", a); FILE *f = fopen(p, "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    s_roads = memalign(4, n); if (s_roads && fread(s_roads, 1, n, f) != (size_t)n) { free(s_roads); s_roads = NULL; } fclose(f);
    if (!s_roads) return false;
    sh2cam_convert_cam_file(s_roads); s_list[0] = s_roads; s_list[1] = NULL; if (s_started) sh2cam_set_road_list(s_list);
    return true;
}
static int glb_of(void) {                              // the open areas by their name (the hand-built opening runs before the stages do)
    if (g_room.name[0] == 'c') { int c = g_room.name[1] - 'a' + 1; if (c >= 1 && c <= 4) return c; }
    return ev_glb_crd();
}
static void yaw_matrix(float m[4][4], float yaw, const float t[3]) {
    float c = cosf(yaw), s = sinf(yaw); memset(m, 0, 64);
    m[0][0] = c; m[0][2] = -s; m[1][1] = 1; m[2][0] = s; m[2][2] = c; m[3][0] = t[0]; m[3][1] = t[1]; m[3][2] = t[2]; m[3][3] = 1;
}
void gcam_reset(void) { s_started = false; }
// R: his back. The original's far view does it on many roads; on others it only turns the look ahead and James leaves the picture. There the camera
// that follows him takes over (cam.c, free_cam). Decided when R is pressed, by running the original's camera ahead; checked again while it is on
bool g_backFollow; static bool s_wasLook; static int s_badBack;
static bool back_view(const SH2CamOutput *o, const float *p, float yaw) {      // behind him, and he is in the picture
    const float *e = o->view_mat[3], *r = o->view_mat[0], *u = o->view_mat[1], *l = o->view_mat[2]; float c[3] = { p[0] - e[0], p[1] - 600 - e[1], p[2] - e[2] }, h = hypotf(c[0], c[2]) + 1;
    float z = c[0] * l[0] + c[1] * l[1] + c[2] * l[2], x = c[0] * r[0] + c[1] * r[1] + c[2] * r[2], y = c[0] * u[0] + c[1] * u[1] + c[2] * u[2], s = o->scr_z > 1 ? o->scr_z : 448;
    return z > 200 && fabsf(x) * s < z * 260 && fabsf(y) * s < z * 215 && (c[0] * sinf(yaw) + c[2] * cosf(yaw)) / h > .35f;
}

// true: *cut says whether the picture jumped. false: no original camera here (the caller's own takes over)
bool gcam_update(fx *ex, fx *ey, fx *ez, fx *tx, fx *ty, fx *tz, bool *cut) {
    g_gcam = false;
    const Tile *t = tile_of(g_room.name);
    if (!t || !strcmp(g_room.name, "ca04") || !strcmp(g_room.name, "ob01") || !area_load(g_room.name)) return false;      // ca04: the shortened downhill path has its own
    float p[3] = { (t->ox + g_e.pl.x / 4096.0f) * 500, -(t->oy + g_e.pl.y / 4096.0f) * 500, -(t->oz + g_e.pl.z / 4096.0f) * 500 };
    float yaw = g_e.pl.angle * (6.2831853f / 32768), dt = VBL_PER_FRAME / 60.0f, vx = p[0] - s_last[0], vz = p[2] - s_last[2];
    if (yaw > 3.14159265f) yaw -= 6.2831853f;
    if (s_started && (fabsf(vx) + fabsf(vz) > 1500 || fabsf(p[1] - s_last[1]) > 1500)) s_started = false;      // moved by the story, not on foot
    bool fresh = !s_started;
    if (fresh) { sh2cam_init(s_list, p, yaw, 0, NULL); s_started = true; vx = vz = 0; s_lastYaw = g_e.pl.angle; }
    int da = (s16)((g_e.pl.angle - s_lastYaw) << 1) >> 1; memcpy(s_last, p, sizeof p); s_lastYaw = g_e.pl.angle;
    static SH2CamInput in; static SH2CamOutput out; static SH2CamChara slot[SH2CAM_CHARA_SLOTS];
    memset(&in, 0, sizeof in); extern bool g_boat;
    in.frame_ticks60 = VBL_PER_FRAME; in.screen_sx = 640; in.screen_sy = 448;
    in.stage_glb_crd = glb_of(); in.area_code = ev_stage(); in.far_view_button = 0;
    in.james_pos_x = p[0]; in.james_rot_y = yaw; in.james_status = g_boat ? 0x20000u : 0;
    float neck[3] = { p[0], p[1] - 830, p[2] }; yaw_matrix(in.hero_neck_wm, yaw, neck); in.hero_eye_y = p[1] - 850;
    for (int i = 0; i < 3; i++) in.chara_pos[i] = p[i];
    in.chara_pos[3] = in.chara_head_pos[3] = 1;
    in.chara_bottom_y = p[1] - 250; in.chara_top_y = p[1] - (ev_stage() < 0x35 ? 937.5f : 812.5f); in.chara_grnd_y = p[1];
    in.chara_head_pos[0] = neck[0]; in.chara_head_pos[1] = neck[1] - 200; in.chara_head_pos[2] = neck[2];
    in.chara_mv_spd = sqrtf(vx * vx + vz * vz) / dt; in.chara_mv_ang_y = atan2f(vz, vx); in.chara_ang_spd_y = da * (6.2831853f / 32768) / dt;
    in.chara_eye_ang_y = yaw; in.chara_eye_ang_wy = 2.0943952f; in.chara_watch_xz_r = 5500; in.chara_slots = slot;
    int enemy_for_camera(float (*p)[4], int max); float en[8][4]; int ne = enemy_for_camera(en, 8);      // some roads are only for a fight, and he looks at what is near
    for (int i = 0; i < SH2CAM_CHARA_SLOTS; i++) {
        slot[i].kind = i < ne ? 0x200 : 0; if (i >= ne) { slot[i].dead_timer = 0; continue; }
        slot[i].pos[0] = (t->ox + en[i][0]) * 500; slot[i].pos[1] = -(t->oy + en[i][1]) * 500; slot[i].pos[2] = -(t->oz + en[i][2]) * 500;
        slot[i].eye_y = slot[i].pos[1] - 750; slot[i].battle_status = 0x400u | (en[i][3] ? 4u : 0);
    }
    if (!g_e.lookHeld) g_backFollow = false, s_badBack = 0;
    else if (!s_wasLook || fresh) { in.far_view_button = 1; in.frame_ticks60 = 6; g_backFollow = !sh2cam_ahead(&in, &out, 14) || !back_view(&out, p, yaw); s_badBack = 0; in.frame_ticks60 = VBL_PER_FRAME; }
    s_wasLook = g_e.lookHeld; in.far_view_button = g_e.lookHeld && !g_backFollow;
    cpuStartTiming(2); int smooth = sh2cam_exec(&in, &out);
    if (fresh) for (int i = 0; i < 2; i++) sh2cam_exec(&in, &out);           // the lens and the angle settle before the first picture
    g_gcamUs = timerTicks2usec(cpuEndTiming());
    if (in.far_view_button && !g_scriptLock) { if (back_view(&out, p, yaw)) s_badBack = 0; else if (++s_badBack > 30) g_backFollow = true; }
    const float *e = out.view_mat[3], *l = out.view_mat[2]; float d = sqrtf((e[0] - p[0]) * (e[0] - p[0]) + (e[2] - p[2]) * (e[2] - p[2])); if (d < 500) d = 500;
    // off every road (the module stays clamped to a far one): follow him instead. Two limits, so that it never flips to and fro at the border
    { static int away; if (fresh) away = 0; bool off = away > 12;
      if (g_scriptLock) away = 0; else if (d > (off ? 4500 : 5500)) { if (away < 24) away++; } else if (away) away--;
#ifdef HDK_EVLOG
      g_camDbg[0] += off != (away > 12); 
#ifndef HDK_OVER
      g_camDbg[1] += !fresh && !smooth;
#endif
     
#endif
      if (away > 12) return false; }
    #define LX(v) ((fx)(((v) / 500 - t->ox) * 4096))
    #define LY(v) ((fx)((-(v) / 500 - t->oy) * 4096))
    #define LZ(v) ((fx)((-(v) / 500 - t->oz) * 4096))
    *ex = LX(e[0]); *ey = LY(e[1]); *ez = LZ(e[2]); *tx = LX(e[0] + l[0] * d); *ty = LY(e[1] + l[1] * d); *tz = LZ(e[2] + l[2] * d);
#ifdef HDK_EVLOG
    { static fx q[3]; int st = (abs(*ex - q[0]) + abs(*ey - q[1]) + abs(*ez - q[2])) * 100 >> 12; if (!fresh && smooth && st > g_camDbg[2]) g_camDbg[2] = st; q[0] = *ex; q[1] = *ey; q[2] = *ez; g_camDbg[3]++; }
#endif
    float z = out.scr_z > 1 ? out.scr_z : 448;
    // A little closer than the original (AKIRA 2026-12-27): a tighter lens from the same place. It shows a part of the original's picture, so nothing the converter
    // left out comes into view, and there is less to draw. Where James would come near the edge it gives way, down to the original's own lens.
    // The part shown is moved inside the original's picture so that he stays in it (before, the lens had to give way each time he neared an edge).
    { static float zoom = 1, sx, sy; float want = KIRA_ZOOM; const float *r = out.view_mat[0], *u = out.view_mat[1];
      float X[2], Y[2]; bool seen = true;                // his feet and the top of his head; 1 = the edge of the original's picture
      for (int i = 0; i < 2; i++) {
          float c[3] = { p[0] - e[0], p[1] - (i ? 900 : 0) - e[1], p[2] - e[2] }, f = c[0] * l[0] + c[1] * l[1] + c[2] * l[2]; if (f < 100) { seen = false; break; }
          X[i] = (c[0] * r[0] + c[1] * r[1] + c[2] * r[2]) * z / (f * 299); Y[i] = (c[0] * u[0] + c[1] * u[1] + c[2] * u[2]) * z / (f * 224);
      }
      float wx = 0, wy = 0;
      if (seen) {
          float tall = fabsf(Y[1] - Y[0]) + .15f * fabsf(X[1] - X[0]); if (tall * want > 1.3f) want = 1.3f / tall;      // never taller than two thirds of the screen
          if (want < 1) want = 1;
      } else want = 1;
      bool cut_ = fresh || !smooth;
      if (cut_) zoom = want; else { float q = want - zoom; zoom += q > .012f ? .012f : q < -.03f ? -.03f : q; }
      float k = 1 / zoom, m = 1 - k;
      if (seen) {
          float x = (X[0] + X[1]) * .5f, a = .62f * k, lo = (Y[0] > Y[1] ? Y[0] : Y[1]) - .88f * k, hi = (Y[0] < Y[1] ? Y[0] : Y[1]) + .88f * k;
          wx = x > a ? x - a : x < -a ? x + a : 0; wy = lo > hi ? (lo + hi) * .5f : lo > 0 ? lo : hi < 0 ? hi : 0;
      }
      if (cut_) sx = wx, sy = wy; else sx += (wx - sx) * .3f, sy += (wy - sy) * .3f;
      // Inside the original's picture. Out of doors it may go up to 70 % of half a picture further towards his feet: in the cemetery the original cuts them off, and he runs out below.
      float down = seen && g_room.name[0] == 'c' ? .70f : 0, mu = m + (Y[0] > Y[1] ? down : 0), ml = m + (Y[0] < Y[1] ? down : 0);
      sx = sx > m ? m : sx < -m ? -m : sx; sy = sy > mu ? mu : sy < -ml ? -ml : sy;
      float ax = sx * 299 / z, ay = sy * 224 / z; float w[3]; for (int i = 0; i < 3; i++) w[i] = l[i] + r[i] * ax + u[i] * ay;
      *tx = LX(e[0] + w[0] * d); *ty = LY(e[1] + w[1] * d); *tz = LZ(e[2] + w[2] * d);
      z *= zoom; }
    g_e.fovy = (int)(2 * atanf(224 / z) * (32768 / 6.2831853f));
    g_e.camFree = true; g_e.road = -1; g_gcam = true; *cut = fresh || !smooth;
    return true;
}

// ---- fog of the room ---------------------------------------------------------------------------------------------
// env.txt: name variant r g b start end near_f far_f dark ambient sheet(alpha of the drifting fog, 0 none)
void figlight_room(void);
void env_room(void) {
    if (g_room.h) figlight_room();
    g_env.on = false; g_env.sheet = 0; HdkHeader *h = g_room.h; if (!h) return;
    const char *n = g_room.name; if (!strcmp(n, "ob01")) return; if (!strcmp(n, "ru74")) n = "ru73";      // the roof has the light of the tower it stands on
    const char *want = ev_stage() >= 53 ? "bfaw" : ev_flag(251) ? (n[0] == 'c' ? "night" : !strncmp(n, "er", 2) ? "flag251" : "-") : "-";
    FILE *f = fopen("nitro:/events/env.txt", "r"); if (!f) return;
    fseek(f, 0, SEEK_END); long len = ftell(f); rewind(f); char *all = malloc(len + 1); if (!all) { fclose(f); return; }
    len = fread(all, 1, len, f); all[len] = 0; size_t nl = strlen(n);
    char a[12], v[12]; int r, g, b, s, e, nf, ff, dark, amb, sh; bool have = false; int R = 0, G = 0, B = 0, S = 0, E = 0, NF = 0, FF = 0, AM = 100, SH = 0;
    for (const char *l = all, *nx; l < all + len; l = nx) {
        nx = memchr(l, '\n', all + len - l); nx = nx ? nx + 1 : all + len;
        if (memcmp(l, n, nl) || l[nl] != ' ') { if (have) break; continue; }
        if (sscanf(l, "%11s %11s %d %d %d %d %d %d %d %d %d %d", a, v, &r, &g, &b, &s, &e, &nf, &ff, &dark, &amb, &sh) != 12) continue;
        if (!strcmp(v, want) || (!have && !strcmp(v, "-"))) { have = true; R = r; G = g; B = b; S = s; E = e; NF = nf; FF = ff; AM = amb; SH = sh; }
    }
    free(all);
    fclose(f); if (!have || E <= S || S <= 0) return;
    float fs = NF / 255.0f, fe = FF / 255.0f, A = (fe * E - fs * S) / (E - S), K = (fs - fe) * E * (float)S / (E - S);
    if (A > -0.02f) return;                            // never thickens to nothing: keep the converter's
    g_env.A = A; g_env.B = K / 500; float end = g_env.B / -A; if (end > 32) end = 32;                 // the long, thin fogs of the last rooms: drawn as far as 32 m
    g_env.on = true; g_env.end = end; g_env.sheet = SH;
    // By day in the open the far colour is the grey the picture ends in with the drifting fog on top (the converter's, from play frames), else the record's
    if (!(n[0] == 'c' && R >= 60)) { h->fog[0] = R >> 3; h->fog[1] = G >> 3; h->fog[2] = B >> 3; }
    // the whole forest walk (ca*) keeps one tone: the dark one of the cemetery (AKIRA, 2026-12-23), so nothing jumps between its rooms
    else if (n[1] == 'a' && h->fog[0] > 10) { h->fog[0] = 9; h->fog[1] = 9; h->fog[2] = 10; }
    glFogColor(h->fog[0], h->fog[1], h->fog[2], 31);
    h->fog_end_cm = (u16)(end * 100); if (AM != 100) h->ambient = h->ambient * AM / 100;
}
