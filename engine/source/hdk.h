// HIKARI DEMAKE KIT engine - generic DS room engine + scene viewer.
// HIKARI CODER for AKIRA, 2026. GPL-3.0-or-later. Generalised from LINEWALKER (same author/license).
// Loads everything from HDKR room files (layout: DESIGN.md). No game-specific code.
#pragma once
#include <nds.h>
#include <stdbool.h>
#include <stdint.h>

#ifndef HDK_VERSION
#define HDK_VERSION "dev"
#endif

// frame rate target: 60 (default) or 30 (twice the time for geometry sending and the torch)
#ifndef HDK_FPS
#define HDK_FPS 60
#endif
extern int g_pace;                  // screen refreshes per picture: 2 = 30 pictures a second, 3 = a steady 20 where a place cannot hold 30 (set in main.c)
#define VBL_PER_FRAME g_pace

typedef int32_t fx;                       // 20.12 fixed point, 4096 = 1 metre
#define FX(x)   ((fx)((x) * 4096))
#define CM2FX(c) ((fx)(c) * 4096 / 100)
static inline fx fmul(fx a, fx b) { return (fx)(((int64_t)a * b) >> 12); }
static inline int isin(int a) { return sinLerp((s16)(a & 0x7FFF)); }   // 32768 = 360 deg
static inline int icos(int a) { return cosLerp((s16)(a & 0x7FFF)); }
#define DEG(d)  ((d) * 32768 / 360)

// ---- file format (little endian, all offsets from the file start) -------------
typedef struct __attribute__((packed)) {
    char magic[4]; u16 version, header_size; u32 file_size;
    char name[24];
    s16 bbmin[3], bbmax[3];               // cm, room-local
    u8 pos_shift;                         // vertex unit = 1/2^shift m
    u8 fog[3];                            // RGB 0..31
    u16 fog_start_cm, fog_end_cm;
    u8 ambient;                           // 128 = 1.0
    u8 flags;
    s16 spawn[3]; s16 spawn_angle; u16 pad;
    u32 tex_off, tex_count, mat_off, mat_count, chunk_off, chunk_count;
    u32 batch_off, batch_count, list_off, list_words, base_off, vtx_count;
    u32 col_off, cam_off, cam_count, stats_off, pixel_off;
    u32 road_off, road_count, mask_off;   // version 3: camera roads + their visible-chunk masks
    s16 bd_tex;                           // backdrop panorama texture (-1 none)
    u16 bd_count;                         // backdrop panels (equal texture widths)
    u32 bd_off, bd_pad;                   // panel table: HdkPanel x bd_count
} HdkHeader;                              // 160 bytes
// backdrop panel: azimuth range (32768 = 360 deg, 0 = -z, +x = 90) and tan(pitch) bottom/top (x4096)
typedef struct { u16 az0, az1; s16 tlo, thi; } HdkPanel;

typedef struct { u16 w, h; u8 fmt, flags; u16 pal_colors; u32 data_off, pal_off; } HdkTex;
typedef struct { s16 tex; u8 alpha, flags; u16 color, pad; } HdkMat;
typedef struct { s16 c[3]; u16 radius; u16 batch_first, batch_count, tris, pad; } HdkChunk;
typedef struct { u16 mat, tris; u32 list_word, list_words, vtx_first; } HdkBatch;
// tris bit 14: ground near walkable floor (tools/groundflag.py), drawn first; bit 15: the batch is GL_QUADS (count = quads); else GL_TRIANGLES (count = triangles)
#define BATCH_QUADS 0x8000
// vtx_first bit 31: a see-through piece the game shows from its front only (tools/oneside.py)
#define BATCH_VTX(b) ((b)->vtx_first & 0x7FFFFFFFu)
#define BATCH_ONESIDE(b) ((b)->vtx_first >> 31)
#define BATCH_VERTS(b) (((b)->tris & BATCH_QUADS) ? ((b)->tris & 0x0FFF) * 4 : ((b)->tris & 0x0FFF) * 3)
typedef u32 HdkCell;                      // bits 0-23 first pool index, 24-27 floors, 28-31 wall spans
typedef struct { s16 x0, z0; u16 cell, nx, nz, pad; } HdkColHdr;
typedef struct { s16 pos[3], tgt[3]; } HdkCam;
// camera road (DESIGN.md "Camera roads"): rectangles p0, p1 (pivot), p2 in x,z cm + y range cm
typedef struct __attribute__((packed)) { s16 p[6]; s16 ylo, yhi; } HdkRect;
typedef struct __attribute__((packed)) {
    HdkRect sw, rd;                       // switch area (walker), road area (camera)
    u8 move, prio, size, near;            // move 0 chase, 1 settle, 2 fixed angle, 4 circle; prio 0 = unused;
                                          // near plane in 0.1 m (0 = engine default)
    s16 watch_up, up;                     // cm
    u16 pitch, yaw;                       // 32768 = 360 deg
    s16 dist;                             // cm, fixed angle: camera to watch point
    u16 fovy;                             // 32768 = 360 deg
    u32 mask_word;                        // first word of this road's chunk mask
} HdkRoad;                                // 52 bytes
enum { ST_ORIG_TRIS, ST_ORIG_VERTS, ST_ORIG_TEX, ST_ORIG_TEXB, ST_DS_TRIS, ST_DS_VERTS, ST_DS_TEXB,
       ST_DS_PALB, ST_DECALS, ST_CHUNKS, ST_BATCHES, ST_FLIPPED };

typedef struct {
    u8 *data; u32 size, resident;         // resident = bytes kept in RAM after texture upload
    HdkHeader *h;
    HdkMat *mat; HdkChunk *chunk; HdkBatch *batch; u32 *list; u16 *base; u32 *nrm;
    HdkColHdr *col; HdkCell *cell; s16 *pool; HdkCam *cam; u32 *stats;
    HdkRoad *road; u32 *mask;
    HdkTex *tex;                          // texture records (resident)
    HdkPanel *panel;                      // backdrop panels (NULL none)             // camera roads (count in h->road_count), chunk masks
    int texName[64]; int ntex; int palFail; u32 texBytes, palBytes;
    u8 *litState;                         // per batch: last lighting stamp
    // chunk display lists: resident in the file buffer, or streamed from the card (big rooms)
    u32 **clist; u32 *cfirst; u32 *cwords;
    struct TChunk *tc;                    // CPU torch: chunks near the lamp with their big polygons divided (render.c)
    u32 *pack;                            // packed file: offset + size of part A, part B and every chunk list
    bool streaming, split; FILE *fp;       // split: every chunk list in a piece of memory of its own, all there
    u32 streamBytes, streamLoads, streamMiss, streamEvict;
    int loadMs;
    char name[24];
} Room;

extern Room g_room;
typedef struct { char name[12]; int free, block, want, why, err, tries; } RoomLoadInfo; extern RoomLoadInfo g_rl;
typedef struct { int bad, cut, err, worst, wait, kb; } CardStat; extern CardStat g_card;      // blocks with a wrong check word, short reads, last error, most tries, refreshes spent waiting, KB read
FILE *file_open(const char *path, const char *mode);           // nitro: files up to 1.5 MB come checked, in one piece (card.c)
#define fopen file_open
#define BRIGHT_LEVELS 5
#define BRIGHT_NORMAL 1
int bright_level(void); bool bright_set(int level); void bright_put(void *vram, const void *from, u32 bytes);
void audio_levels(int music, int sound); void sfx_level(int v); extern int g_optMusic, g_optSound, g_optFast; void options_store(void);
bool big_ram(void); void card_init(void); bool card_open(const char *name); void card_close(void); void card_give(void); void torch_free(int chunk); const u8 *card_at(u32 off, u32 *n); bool card_ahead(const char *name); void card_ahead_step(void); bool card_busy(void); u32 card_size(const char *name); u32 card_room(void); bool card_has(const char *name);
void room_ready_want(const char *const *w, int n); void room_ready_step(void); void room_ready_drop(void); const char *room_ready_name(int k); bool room_ready_busy(void); int room_ready_kind(void);   // DSi: the next street piece made ready in memory
void log_open(const char *savePath); void log_add(const char *fmt, ...) __attribute__((format(printf, 1, 2))); void log_write(void); void log_later(void); void log_idle(void);
 int heap_free(void), heap_block(void);
#define PLAYER_PCT 84      // James under the player's hand walks and runs 16 % slower than the original, his steps too (AKIRA, 2026-12-27): the rooms get more time to load and draw
bool room_load(const char *name);
void room_stream_update(fx x, fx z, int maxLoads, int lines);
void room_stream_view(fx x, fx z);           // the missing pieces the camera (g_e) sees or James touches, at once and in the order of the file
extern bool g_streamLater;                  // room_load(): the caller knows where James will stand and asks for the pieces himself
#include <stdio.h>
void room_unload(void);

// sounds of the menus, the numbers of the original (3DS port, sfx.h). 11021 (0x2b0d), used for all of them before, is James' voice when he is hurt.
enum { SE_MOVE = 10000, SE_OK = 10002, SE_BACK = 10003, SE_SAVE = 10051, SE_START = 15002, SE_ITEM = 11041 };
#ifdef HDK_GAME
void sfx_ds(int id, int vol); void sfx_ds_stop(int id);
static inline void ui_se(int id) { sfx_ds(id, 100); }
#else
static inline void ui_se(int id) { (void)id; }
#endif
// ---- engine state ---------------------------------------------------------------
enum { CAM_ROOM, CAM_FLY, CAM_FOLLOW, CAM_FIXED, CAM_COUNT };   // ROOM = the room's own camera roads
typedef struct { fx x, y, z; int angle; int pitch; } Pose;
typedef struct {
    Pose fly;               // viewer camera
    Pose pl;                // walker (feet)
    fx ex, ey, ez, tx, ty, tz;   // final camera
    int mode;
    bool light, fog, cull, stats;
    bool lookHeld;          // the original's search view (gcam.c)
    bool look, ready;       // R switches it on and off; L held with a weapon in hand
    int fixedCam;
    int road;               // current camera road (-1 none)
    int fovy;               // vertical field of view, 32768 = 360 deg
    bool ctl2d;             // controls: false = tank (up = forward), true = relative to the camera
    bool search;            // A held: camera looks over the walker's shoulder (debug layout)
    bool debug;             // engine/debug menu on the touch screen (hidden in a scripted game: SELECT+START)
    bool running;           // run key held while moving (game layout)
    bool items;             // bottom screen shows the item list instead of the map
    bool camFree;           // road camera fell back to a chase camera (walker far from the roads): no chunk mask
} Engine;
extern Engine g_e;

// movie player (movie.c): blocks until the movie ends or A/B/START
bool movie_play(const char *name);

// actor player (actor.c)
bool actor_load(const char *name);
bool actor_ready(void);
// the room's own fog record (kira/gcam.c): visibility = A + B / depth (m); end = depth where nothing is left; sheet = strength of the drifting fog
typedef struct { bool on; float A, B, end; int sheet; } RoomFog;
extern RoomFog g_env;
void env_room(void); void gcam_reset(void); extern bool g_gcam; extern u32 g_gcamUs;
bool gcam_update(fx *ex, fx *ey, fx *ez, fx *tx, fx *ty, fx *tz, bool *cut);
void fogsheet_init(void); void fogsheet_tick(bool show, fx ex, fx ey, fx ez, int dx, int dy, int dz, int fov);
bool game_fading(void); int game_fade(void); void fogsheet_off(void);
void loading_init(void), loading_vbl(void), loading_stop(void), loading_start(int least); bool loading_on(void), loading_more(bool all); int loading_way(const char *from, const char *to); extern int g_loadStay; void game_way_begin(const char *to), game_way_end(void);      // kira/loading.c: the steps
bool room_all_in(fx x, fx z);
extern volatile int g_veil;                   // 3D layer switched off while a room's textures are replaced (room.c, main.c)
bool actor_has_mid(void); bool actor_has_fine(int slot);
void actor_mid(bool on);                  // ... or with the lighter mesh of that twin (call after actor_fine)
bool actor_fine(bool on);                 // draw the current slot's figure with its detailed twin (true: it has one). Call before actor_cull()
u32 actor_cull(void);
void mirror_room(const char *n); bool mirror_push(fx X, fx Y, fx Z); u32 mirror_cull(void);      // the figures in the mirror (actor.c)
void actor_slot(int n);
extern bool g_npcOn; extern int g_npcPos[4];   // NPC actor: shown at x z (cm), angle (deg)
int actor_clip_by_name(const char *name);
// screen line counted from the start of the vertical blank (0..262), and the lines between two of them (no division: this is asked for every piece of the picture)
static inline int vline(void) { int v = REG_VCOUNT + 71; return v >= 263 ? v - 263 : v; }
static inline int vsince(int now, int then) { int d = now - then; return d < 0 ? d + 263 : d; }
#ifdef HDK_EVLOG                                       // test builds: where the frame time goes (main.c prints it)
void prof(int slot);
#else                                                  // the game: only the sums for the log of the console
extern u32 g_stg[10]; extern int g_stgT;
static inline void prof(int k) { int t = vline(); if (k >= 0) g_stg[k] += vsince(t, g_stgT); g_stgT = t; }
#endif
void actor_draw(int clip, int time60);
void actor_draw_at(int clip, int t256); extern int g_actorWho;      // place in the clip in 1/256 poses; who (4..19: a monster, they share slots)
void actor_tex_drop(void); void actor_tex_all(void);      // face textures around a room load
#define ACTOR_SLOTS 12                    // 0 James, 1 NPC of a script, 2-3 enemies, 4-11 characters of a staged scene
int actor_bones(void);
void actor_draw_pose(const s16 *fr);
extern char g_demoName[16];
// item screen (kira/itemscreen.c)
typedef struct { u8 id, count; bool mark, held, dirty; } ItemRow; enum { ITEMS_MEMO = 0x10000, ITEMS_MAP = 0x20000, ITEMS_OPTION = 0x40000 };      // what items_touch gives besides keys
bool items_open(bool story); void items_tick(int health); void items_close(void); void items_draw(const ItemRow *it, int n, int sel, int health, bool join, const char *use); int items_touch(int x, int y, int n, int *sel); bool items_view_draw(void);
void actor_seats_init(void); void actor_vblank(void);   // texture memory of the detailed figures
bool actor_own(void);                                  // the current slot is a textured scene object
extern int g_photo; int actor_in_d(void); void actor_first(void); extern bool g_still; void still_show(void); void still_drop(void);          // room.c: the last picture stands while the next room loads
bool actor_lamp_matrix(m4x3 *out); bool actor_lamp(fx *pos, int *dir);                 // where the pose just drawn holds the flashlight
u32 actor_lit(fx x, fx y, fx z, bool james);   // sets the lights for a figure there, returns its polygon light bits
void actor_free(void);
int actor_clip_find(const char *name);
int actor_clip_len(int c), actor_clip_poses(int c); bool actor_is_maria(void);
// enemies (enemy.c)
void enemy_room(const char *room);
void enemy_update(bool locked, int down);
void enemy_draw(void);
bool enemy_near(int cm);
bool enemy_james_rises(void);                // a Flesh Lip takes him up through the ceiling: the camera stays
bool enemy_james_falls(void);                // his last fall is still playing
bool actor_is_maria(void);                    // slot 0 holds her figure
extern int g_jamesHp, g_enemyHitFlash;
// staged scenes (demo.c): NAME.hds from converter/hdkscene.py: camera, characters, poses, voice, caption times
extern bool g_demoOn; extern int g_demoRoll;
void actor_hold(const char *name);      // weapon in the hand (NULL: empty hand)
bool demo_start(const char *name);        // positions, poses, camera (a script keeps the voice and captions)
bool demo_start_full(const char *name);   // + voice, captions of the current stage, ends by itself
bool demo_done(void);
void demo_stop(void);
void demo_tick(void);
void demo_draw(void);
void demo_camera(void);                    // sets g_e.e*, t*, fovy for this frame
void demo_pause(int vbls);
// rooms with their place in the world (rooms/tiles.txt): metres, box, outdoor group (-1 = indoors)
typedef struct { char name[24]; float ox, oy, oz, x0, x1, z0, z1; int group; } Tile;
const Tile *tile_of(const char *room);
void water_draw(void);              // game layer: the lake
void stagemdl_draw(void); void stagemdl_unload(void); void fx_draw(void); void fx_unload(void); void fx_hit(float x, float y, float z, float fy, float dx, float dz, bool gun); void fx_pool(float x, float y, float z); void fx_acid(float x, float y, float z, int angle);   // game layer: placed objects, pickups
const char *tile_stack(const char *name, float y);      // the map that takes over at this height, or NULL
const Tile *tile_at(const char *prefix, float wx, float wz);
bool room_exists(const char *name);
#ifdef HDK_GAME
#include "game.h"
#endif

typedef struct {
    int visChunks, drawTris, hwPolys, hwVerts, litVerts, budgetCut, frustumCut, budget, lightLines;
} RenderStats;
extern RenderStats g_rs;

void render_init(void);
void render_room_setup(void); void render_begin(int line);
void render_frame(void);

bool walk_solid(fx x, fx z, fx y, int lo, int hi);
bool walk_floor(fx x, fx z, fx footY, fx *outY);
void walk_update(int keys, int held);
void cams_update(bool snap);
void roadcam_reset(void);
bool roadcam_update(fx *ex, fx *ey, fx *ez, fx *tx, fx *ty, fx *tz);   // true = road changed (cut)

void ui_init(void);
void ui_top(const char *line);
void ui_bottom(int fps, int cpuLines, int roomIndex, int roomCount);
int ui_touch(int px, int py);   // returns button id or -1
enum { BTN_MODE, BTN_LIGHT, BTN_FOG, BTN_PREV, BTN_NEXT, BTN_CULL };
const char *ui_dialog(const char *speaker, const char *text);   // top-screen box, '|' = line break; returns the unshown rest (next page) or NULL
void ui_dialog_clear(void);
bool ui_menu_line(int line, int row0, const char *text, bool center, bool solid);
void ui_type_set(int chars);
void ui_paper(bool on);
void ui_list_draw(const char *title, const char *const *lab, int n, int cur, const char *left, const char *right); void ui_list_mark(int cur); int ui_list_touch(int x, int y);
bool ui_touch_fine(int x, int row, const char *t);
void ui_menu_clear(void);                   // blank both text screens (main menu)
void ui_menu_print(int row, int col, const char *text, bool center);
// game layout of the touch screen (hidden engine menu): map when the player has it, item list on X
void ui_game_refresh(void);                 // redraw the game screen (room changed, view or item changed)
void ui_game_tick(int frame);               // blink the position marker
void ui_set_debug(bool on);
void ui_load_map(void);                     // nitro:/map/map.hkp + marks.txt (call after nitroFSInit)
bool script_flag(int f);                    // event-script flag by index (0 = has_map, reserved by the compiler)

// ---- event scripts (script.c, format converter/hdkscript.py) and audio (audio.c) ------------
bool script_init(int argc, char **argv);   // false: no nitro:/script/main.hdc (plain viewer)
bool script_active(void);
void script_begin(void);                   // continue / new game
bool script_update(int keysDown);          // true while an event holds the walker
bool script_blocked(fx x, fx z);           // a script wall covers this floor point
bool render_project(fx x, fx y, fx z, int *sx, int *sy);   // a place of the room on the 3D screen
void game_action_sign(void);                                // the A button on what James faces
void *mem_need(u32 align, u32 n);                            // memory in one piece for what must come: far pieces and light tables make room (not while drawing)
extern bool g_scriptLock;
extern int g_scriptCam;
bool engine_goto_room(const char *name, bool hasPos, fx x, fx y, fx z, int angle);
void audio_init(void);
bool audio_play(const char *name);         // nitro:/audio/NAME.hda
void audio_stop(void);
bool pic_show(const char *name);          // nitro:/pic/NAME.pic full-screen on the top screen (sub engine, LCDs swapped)
void pic_hide(void);
extern bool g_scriptBlank;
extern int g_walkPct;
extern bool g_scriptWalk; extern int g_walkQ[4][2], g_walkN;   // scripted walk: waypoint queue (cm)   // scripted walk (cm)
bool audio_playing(void);
u32 audio_ms(void);                        // playback position in ms
extern bool g_scriptEyeOn;                 // script camera: eye/target in cm (camset)
extern int g_scriptEye[6];
void ui_caption(const char *speaker, const char *text);   // dialogue box without the (A) prompt
void audio_update(void);                   // call once per frame
void game_low_health(void); int game_hud_tap(int down);
bool ui_touch_fine(int x, int row, const char *t);
