// HIKARI DEMAKE KIT - game layer hooks (only in builds with -DHDK_GAME). GPL-3.0-or-later.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define GAME_BLOB (2048 + 256 + 64 + 96)
void game_init(void);
void game_update(int down, int held);       // once per frame after script_update; may lock the walker
void game_room(const char *name);           // a room was loaded
bool game_has_light(void);                  // James owns the flashlight
int game_opening_items(int row);           // prints the item names of the opening, returns the next row
bool game_open_items(void);                 // X: true when the game layer shows its own list
bool game_on(void);                         // events of the current room come from the event tables
void game_caption(int msg);                 // caption = message of the current stage
bool game_player_clip(int *t60, int *clip); // James' own clip (attack), false: idle/walk/run
bool game_enemy_ok(int cond);
int game_weapon(void);                      // equipped item number, 0 none
bool game_ammo_use(void);                   // one shot: false = empty (reloads when there is ammo)
bool game_action_free(void);                // an A press meets no event here
void game_attack(float power, int weapon);  // for walls that break
void game_state_get(void *blob); void game_state_set(const void *blob);
void game_levels(int riddle, int action); bool game_new_wish(void); const char *game_option_text(int n);
void game_new(void);                        // new game: flags, items, puzzle answers
void game_loaded(void);                     // after a save was loaded and its room entered
void game_touch_refresh(void);
void game_kill(int kind);
extern bool g_boat;
// col.c: the game's own collision
void col_room(const char *name); bool col_on(void); bool col_peek(const char *room, float wx, float wy, float wz);
bool col_floor_fx(int32_t x, int32_t z, int32_t footY, int32_t *out);
bool col_move_fx(int32_t *x, int32_t *y, int32_t *z, int32_t dx, int32_t dz, int tall, int radius);
float col_ray_fx(int32_t x, int32_t y, int32_t z, int32_t qx, int32_t qz, int lo, int hi);
void sfx_ds(int id, int vol);               // sound effect by PC number (sfx.c)
void sfx_ds_stop(int id);
void sfx_radio(int vol);
void sfx_door(int set, int slot);
void sfx_init(void);
void bgm_tick(void); void bgm_warped(void);
// engine side
bool script_save_menu(const char *area);
void ui_touch_clear(void);
void ui_touch_text(int row, int col, const char *text);
void ui_panel(const char *text);            // several lines, NULL clears
void enemy_figure(int status, float x, float y, float z, float yaw, float delay);
void enemy_dead_get(void *b); void enemy_dead_set(const void *b);
bool pic_up(void);

// map.c
bool map_touch(float x, float y, float z, float yaw, bool fresh); bool map_big(float x, float y, float z, float yaw); void map_forget(void);
uint16_t *ui_map_vram(void); void ui_map_show(const uint8_t *row); void pic_raw(const uint8_t *px, const uint16_t *pal);
