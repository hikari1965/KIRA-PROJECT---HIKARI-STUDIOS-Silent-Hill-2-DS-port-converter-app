// Stand-ins for the parts of the 3DS port the event / program layer calls. GPL-3.0-or-later.
#pragma once
#include <nds.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#define KEY_DUP KEY_UP
#define KEY_DDOWN KEY_DOWN
#define KEY_DLEFT KEY_LEFT
#define KEY_DRIGHT KEY_RIGHT
#define KEY_CPAD_UP 0
#define KEY_CPAD_DOWN 0
#define KEY_CPAD_LEFT 0
#define KEY_CPAD_RIGHT 0
#define KEY_ZL 0
#define KEY_ZR 0
#define SYSCLOCK_ARM11 268111856
u64 svcGetSystemTick(void);
#define CFG_LANGUAGE_EN 1
#define CFG_LANGUAGE_ES 5
#define R_SUCCEEDED(x) ((x) >= 0)
#define R_FAILED(x) ((x) < 0)
static inline int cfguInit(void) { return -1; }
static inline void cfguExit(void) {}
static inline int CFGU_GetSystemLanguage(u8 *l) { *l = 1; return 0; }
// stream.h
static inline void *stream_take_file(const char *path, long *size) { (void)path; (void)size; return NULL; }
// bgm.h
void bgm_set_page(int page);
bool bgm_page_pending(void);
void bgm_set_music_box(bool on);
int bgm_room_id(int glb, float x, float z);
// sfx.h
int sfx_play_at(int id, float vol, const float pos[3]);
void sfx_stop(int id);
// combat.h, enemy.h
float combat_hp_max(void);
float combat_wall_hit(int *weapon);
void enemy_spawn_list(void);
// stagemdl.h, stageparts.h, stagewalls.h, collide.h: moving scenery of single rooms (not drawn on the DS yet)
void stagemdl_turn(int k, float a, float b, float c);
void stagemdl_bone_move(int k, int b, float x, float y, float z);
void stagemdl_maria_bed(bool on);
void stagemdl_music_box(float t);
void stageparts_tick(int s, int r, float dt);
void stagewalls_tick(int stage, int room, const float *me); void stagewalls_add(u32 list);
void col_extra_clear(void); void col_extra_wall(float x0, float z0, float x1, float z1, float top, float bottom, bool one_sided);
#define perf_event(...) ((void)0)
// boat.h
void boat_embark(void);
void boat_disembark(void);
void boat_embark_at(float x, float z, float yaw);
// demo.h, playtest.h
bool demo_voice_free(const char *pack, const char *key);
#ifndef HDK_PT
static inline bool playtest_active(void) { return false; }
#define playtest_log(...) ((void)0)
#else
bool playtest_active(void); void playtest_log(const char *fmt, ...);
#endif
