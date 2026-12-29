// The original camera, offline: where it stands and looks for James at a spot (GPL-3.0: includes the sh23ds translation sh2cam.c).
// in: roads = <area>.cam blob (tools/mkcamfog.py), n spots x,y,z,yaw in GAME units; out: n * STEPS * 8: eye xyz, look xyz, projection, cut
#include <stdlib.h>
#include <string.h>
#include "../../../engine/kira/sh2cam.c"
static void yawm(float m[4][4], float yaw, const float t[3]) {
    float c = cosf(yaw), s = sinf(yaw); memset(m, 0, 64);
    m[0][0] = c; m[0][2] = -s; m[1][1] = 1; m[2][0] = s; m[2][2] = c; m[3][0] = t[0]; m[3][1] = t[1]; m[3][2] = t[2]; m[3][3] = 1;
}
int road_size(void) { return (int)sizeof(_VC_ROAD_DATA); }
int sh2view(unsigned char *blob, int glb, int stage, int n, const float *spot, float *out) {
    static _VC_ROAD_DATA *list[2]; list[0] = (_VC_ROAD_DATA *)blob; list[1] = NULL; sh2cam_convert_cam_file(list[0]);
    static SH2CamInput in; static SH2CamOutput o; static SH2CamChara slot[SH2CAM_CHARA_SLOTS];
    for (int k = 0; k < n; k++, spot += 4, out += 8) {
        float p[3] = { spot[0], spot[1], spot[2] }, yaw = spot[3], neck[3] = { p[0], p[1] - 830, p[2] };
        sh2cam_forget_roads(); sh2cam_init(list, p, yaw, 0, NULL);
        memset(&in, 0, sizeof in); in.frame_ticks60 = 2; in.screen_sx = 640; in.screen_sy = 448; in.stage_glb_crd = glb; in.area_code = stage;
        in.james_pos_x = p[0]; in.james_rot_y = yaw; yawm(in.hero_neck_wm, yaw, neck); in.hero_eye_y = p[1] - 850;
        for (int i = 0; i < 3; i++) in.chara_pos[i] = p[i];
        in.chara_pos[3] = in.chara_head_pos[3] = 1; in.chara_bottom_y = p[1] - 250; in.chara_top_y = p[1] - (stage < 0x35 ? 937.5f : 812.5f); in.chara_grnd_y = p[1];
        in.chara_head_pos[0] = neck[0]; in.chara_head_pos[1] = neck[1] - 200; in.chara_head_pos[2] = neck[2];
        in.chara_eye_ang_y = yaw; in.chara_eye_ang_wy = 2.0943952f; in.chara_watch_xz_r = 5500; in.chara_slots = slot;
        for (int t = 0; t < 45; t++) sh2cam_exec(&in, &o);
        for (int i = 0; i < 3; i++) { out[i] = o.view_mat[3][i]; out[3 + i] = o.view_mat[2][i]; }
        out[6] = o.scr_z > 1 ? o.scr_z : 448; out[7] = (float)o.cam_mv_type;
    }
    return 0;
}
