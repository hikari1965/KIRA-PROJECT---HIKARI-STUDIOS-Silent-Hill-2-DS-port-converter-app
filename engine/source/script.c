// HIKARI DEMAKE KIT - game-neutral event script runner (format: converter/hdkscript.py).
// Loads nitro:/script/main.hdc if present; without it the engine stays a plain viewer.
// One event runs at a time. While it runs, the walker is frozen until it ends or 'unlock'.
#ifndef KIRA_NUM
#define KIRA_NUM 0      // number of the final version (KNUM of tools/build_kira_v1.sh); 0 = a test build
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fat.h>
#include <nds/card.h>
#include "hdk.h"
#ifdef HDK_GAME
#include "../kira/game.h"
#endif
#ifndef GAME_BLOB
#define GAME_BLOB 4
#endif
#define MAXZONE 2048
#define MAXFLAG 2048

typedef struct __attribute__((packed)) {
    char magic[4]; u16 version, nflags;
    u32 nstr, o_soff, o_str, nroom, o_room, nzone, o_zone, ncode, o_code, o_start, pc_new, pc_loaded, nwall, o_wall, o_poly, r3;
} HksHeader;
typedef struct __attribute__((packed)) { u16 name, room; s16 x0, z0, x1, z1; u16 flags, poly; u32 pc; } HksZone;
typedef struct __attribute__((packed)) { u16 room, on; s16 x0, z0, x1, z1; } HksWall;   // zone flags: 1 use, 2 once, 4 touch, 8 area with four corners
enum { OP_END, OP_TEXT, OP_SAY, OP_MSG, OP_VOICE, OP_SOUND, OP_MOVIE, OP_SET, OP_CLEAR, OP_IF, OP_IFNOT,
       OP_GOTO, OP_ROOM, OP_WAIT, OP_LOCK, OP_UNLOCK, OP_CAMERA, OP_SAVE, OP_WALLON, OP_WALLOFF, OP_VSUB, OP_CAMSET, OP_PIC, OP_PICOFF, OP_WALK, OP_WALKBG, OP_WALKSPEED, OP_NPC, OP_NPCOFF, OP_RAND, OP_DEMO, OP_DEMOOFF };
enum { W_NONE, W_TEXT, W_WAIT, W_SAVE, W_VOICE, W_CONTINUE, W_VSUB, W_WALK };

static u8 *s_data;
static HksHeader *s_h;
static u32 *s_code, *s_soff;
static const char *s_str;
static HksZone *s_zone;
static HksWall *s_wall;
static u8 s_wallOn[256];
static int s_bumpX, s_bumpZ, s_bumpAge = 99;     // last blocked step (cm) and frames since
static u32 s_touchArmed[MAXZONE / 32];                      // touch zones: may fire (re-armed after backing off)
static u8 s_flags[MAXFLAG / 8], s_zoneDone[MAXZONE / 8];
static u32 s_inside[MAXZONE / 32];                 // per zone: walker was inside last frame
static int s_pc = -1, s_wait, s_waitKind, s_waitFrames;
static char s_savePath[256];
static const char *s_rest, *s_restSpk;      // dialogue pages left
static bool s_canSave;
extern volatile int g_vbl;
bool g_scriptLock;                      // walker frozen
bool g_npcOn; int g_npcPos[4]; char g_npcRoom[24]; bool g_scriptBlank; int g_walkPct = 100; bool g_scriptWalk; int g_walkQ[4][2], g_walkN;
bool g_scriptEyeOn; int g_scriptEye[6], g_scriptFov;
int g_scriptCam = -1;                   // held camera road or -1

typedef struct { u32 a, b; char *spk, *txt; } Sub;
static Sub s_sub[40]; static int s_nsub, s_subCur = -1; static char s_subBuf[4096];
// NAME.sub: one caption per line "start_ms|end_ms|speaker|text"
static void sub_load(const char *name) {
    char path[64]; snprintf(path, sizeof path, "nitro:/audio/%s.sub", name);
    s_nsub = 0; s_subCur = -1;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    size_t n = fread(s_subBuf, 1, sizeof s_subBuf - 1, f); fclose(f);
    s_subBuf[n] = 0;
    char *p = s_subBuf;
    while (*p && s_nsub < 40) {
        char *e = strchr(p, '\n'); if (e) *e = 0;
        char *q = strchr(p, '|'); char *r = q ? strchr(q + 1, '|') : NULL; char *t = r ? strchr(r + 1, '|') : NULL;
        if (t) {
            *q = *r = *t = 0;
            s_sub[s_nsub].a = (u32)atoi(p); s_sub[s_nsub].b = (u32)atoi(q + 1);
            s_sub[s_nsub].spk = r + 1; s_sub[s_nsub].txt = t + 1; s_nsub++;
        }
        if (!e) break;
        p = e + 1;
    }
}

void script_sub_begin(const char *name) { sub_load(name); }
void script_sub_tick(void) {          // captions over an FMV (name.sub next to name.hda)
    u32 ms = audio_ms(); int cur = -1;
    for (int i = 0; i < s_nsub; i++) if (ms >= s_sub[i].a && ms < s_sub[i].b) cur = i;
    if (cur != s_subCur) { s_subCur = cur; if (cur >= 0) ui_caption(s_sub[cur].spk, s_sub[cur].txt); else ui_dialog_clear(); }
}
void script_sub_end(void) { ui_dialog_clear(); s_subCur = -1; s_nsub = 0; }

// nitro:/text/NAME.txt (tools/mkmsgpack.py, made at build time from the install's .mes): one message per line, '|' = new line
static char *s_msgBuf; static char s_msgName[32];
static const char *msg_line(const char *file, int idx) {
    static char out[600];
    if (strcmp(file, s_msgName)) {
        free(s_msgBuf); s_msgBuf = NULL; s_msgName[0] = 0;
        char path[64]; snprintf(path, sizeof path, "nitro:/text/%s.txt", file);
        FILE *f = fopen(path, "rb");
        if (f) { fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); s_msgBuf = malloc(n + 1);
                 if (s_msgBuf) { n = fread(s_msgBuf, 1, n, f); s_msgBuf[n] = 0; strncpy(s_msgName, file, 31); } fclose(f); }
    }
    const char *p = s_msgBuf;
    for (int i = 0; p && i < idx; i++) { p = strchr(p, '\n'); if (p) p++; }
    if (!p || !*p) { snprintf(out, sizeof out, "[%s %d]", file, idx); return out; }
    int n = 0; while (p[n] && p[n] != '\n' && n < (int)sizeof out - 1) { out[n] = p[n]; n++; }
    out[n] = 0; return out;
}

static const char *str(u32 i) { return i < s_h->nstr ? s_str + s_soff[i] : "?"; }
static const char *roomName(u32 i) { return i < s_h->nroom ? (const char *)(s_data + s_h->o_room + 24 * i) : ""; }
static bool flag(int f) { return (s_flags[f >> 3] >> (f & 7)) & 1; }

// ---- save file: 3 files ("slots") in one HKS2 file next to the ROM (NAME.sav) ---------------------
// Each save point (script op `save "Area"`) writes the area label, the walker's place, the play time,
// the event flags and the done-once zones. CONTINUE puts the walker back at that save point.
#define NSLOT 3
typedef struct { u8 used, pad[3]; u32 frames; char area[20]; char room[24]; s32 x, y, z, angle; u8 flags[MAXFLAG / 8], zones[MAXZONE / 8]; u8 game[GAME_BLOB]; } Slot;
typedef struct { char magic[4]; u16 version, nslots; Slot slot[NSLOT]; } SaveFile;
static SaveFile s_sf;
static int s_slot;                       // file in use (0..2)
#define TICK_VBL (HDK_FPS == 30 ? 3 : VBL_PER_FRAME)
static u32 s_frames, s_tick;             // play time in twentieths of a second (saved like that, whatever the pace)
static const char *s_area = "Save";      // label of the save point being used

// storage: 1 = FAT file (SD card, DSi/flashcart), 2 = the cartridge's own backup memory (EEPROM/FLASH, what emulators
// and flashcarts provide as "the save"), 0 = none (the file list then lives in RAM for this session only)
static int s_store;
static int s_ctype;
const char *save_store_name(void) { return s_store == 1 ? "SD card" : s_store == 2 ? "cartridge save" : "memory only"; }

static void save_path_from_argv(int argc, char **argv) {
    s_canSave = fatInitDefault();
    s_store = 0;
    if (s_canSave) {
        s_store = 1;
        const char *drv = fatGetDefaultDrive(); if (!drv || !drv[0]) drv = isDSiMode() ? "sd:/" : "fat:/";      // started without a path: the drive that is there
        if (argc > 0 && argv[0] && strlen(argv[0]) < sizeof s_savePath - 12) {
            strcpy(s_savePath, argv[0]);               // same folder as the ROM, one fixed name: every build shares the files
            char *sl = strrchr(s_savePath, '/');
            if (sl) strcpy(sl + 1, "SH2KIRA.sav"); else snprintf(s_savePath, sizeof s_savePath, "%sSH2KIRA.sav", drv);
        } else snprintf(s_savePath, sizeof s_savePath, "%sSH2KIRA.sav", drv);
        return;
    }
    s_ctype = cardEepromGetType();
    if (s_ctype >= 2 && cardEepromGetSize() >= sizeof(SaveFile)) s_store = 2;
}

static const char *bak_path(void) { static char b[sizeof s_savePath]; strcpy(b, s_savePath); char *d = strrchr(b, '.'); if (d) strcpy(d, ".bak"); return b; }
static void save_load_all(void) {
    static bool had; if (had && !s_store) return; had = true;      // no card: the files of this session stay
    memset(&s_sf, 0, sizeof s_sf);
    memcpy(s_sf.magic, "HKS2", 4); s_sf.version = GAME_BLOB > 4 ? 4 : 3; s_sf.nslots = NSLOT;
    static SaveFile t;
    bool ok = false;
    if (s_store == 1) {
        FILE *f = fopen(s_savePath, "rb");
        if (f) { ok = fread(&t, sizeof t, 1, f) == 1 && !memcmp(t.magic, "HKS2", 4); fclose(f); }
        if (!ok && (f = fopen(bak_path(), "rb"))) { ok = fread(&t, sizeof t, 1, f) == 1; fclose(f); }      // the console was switched off while saving
    } else if (s_store == 2) {
        cardReadEeprom(0, (u8 *)&t, sizeof t, s_ctype);
        ok = true;
    }
    if (ok && !memcmp(t.magic, "HKS2", 4) && t.version == s_sf.version) s_sf = t;
}

static bool save_store(void) {
    if (s_store == 1) {
        static SaveFile o; FILE *f = fopen(s_savePath, "rb");                      // the last good file is kept beside the new one (.bak)
        if (f) { bool good = fread(&o, sizeof o, 1, f) == 1 && !memcmp(o.magic, "HKS2", 4); fclose(f); if (good) { remove(bak_path()); rename(s_savePath, bak_path()); } }
        f = fopen(s_savePath, "wb"); if (!f) return false;
        bool ok = fwrite(&s_sf, sizeof s_sf, 1, f) == 1; ok &= fclose(f) == 0;
        f = ok ? fopen(s_savePath, "rb") : NULL; if (!f) return false;                 // read back: a card can say yes and not have it
        ok = fread(&o, sizeof o, 1, f) == 1 && !memcmp(&o, &s_sf, sizeof o); fclose(f);
        return ok;
    }
    if (s_store == 2) {
        if (s_ctype == 3) cardEepromSectorErase(0);      // FLASH must be erased before writing
        cardWriteEeprom(0, (u8 *)&s_sf, sizeof s_sf, s_ctype);
        static SaveFile t;
        cardReadEeprom(0, (u8 *)&t, sizeof t, s_ctype);
        return memcmp(&t, &s_sf, sizeof t) == 0;          // verify
    }
    return true;                                          // memory only: the list is kept for this session
}

// the options live in the head of the save file (upper bits of the number of slots; older builds do not look at them)
void options_store(void) { save_load_all(); s_sf.nslots = NSLOT | 0x8000 | (g_optFast ? 4 : 0) | bright_level() << 4 | g_optMusic << 7 | g_optSound << 11; save_store(); }
static void options_load(void) { u16 n = s_sf.nslots; if (!(n & 0x8000)) return; g_optMusic = n >> 7 & 15; g_optSound = n >> 11 & 15; if (g_optMusic > 8) g_optMusic = 8; if (g_optSound > 8) g_optSound = 8; bright_set(n >> 4 & 7); g_optFast = n >> 2 & 1; }

static bool save_write(void) {
    Slot *sl = &s_sf.slot[s_slot];
    u8 cnt = sl->used ? sl->pad[0] : 0;                 // number of saves in this file (shown on the file list)
    memset(sl, 0, sizeof *sl);
    sl->used = 1; sl->pad[0] = cnt < 99 ? cnt + 1 : 99; sl->frames = s_frames;
    snprintf(sl->area, sizeof sl->area, "%s", s_area);
    snprintf(sl->room, sizeof sl->room, "%s", g_room.name);
    sl->x = g_e.pl.x; sl->y = g_e.pl.y; sl->z = g_e.pl.z; sl->angle = g_e.pl.angle;
    memcpy(sl->flags, s_flags, sizeof s_flags);
    memcpy(sl->zones, s_zoneDone, sizeof s_zoneDone);
#ifdef HDK_GAME
    game_state_get(sl->game);
#endif
    return save_store();
}

static void run(u32 pc) { s_pc = (int)pc; s_waitKind = W_NONE; g_scriptLock = true; }

bool script_init(int argc, char **argv) {
    FILE *f = fopen("nitro:/script/main.hdc", "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    s_data = malloc(n);
    if (!s_data || fread(s_data, 1, n, f) != (size_t)n) { fclose(f); free(s_data); s_data = NULL; return false; }
    fclose(f);
    s_h = (HksHeader *)s_data;
    if (memcmp(s_h->magic, "HKSC", 4) || s_h->version != 1) { free(s_data); s_data = NULL; return false; }
    s_soff = (u32 *)(s_data + s_h->o_soff);
    s_str = (const char *)(s_data + s_h->o_str);
    s_zone = (HksZone *)(s_data + s_h->o_zone);
    s_code = (u32 *)(s_data + s_h->o_code);
    s_wall = (HksWall *)(s_data + s_h->o_wall);
    for (u32 i = 0; i < s_h->nwall && i < 256; i++) s_wallOn[i] = s_wall[i].on;
    memset(s_touchArmed, 0xFF, sizeof s_touchArmed);
    save_path_from_argv(argc, argv);
    if (s_store == 1) { log_open(s_savePath); log_add("---- KIRA FINAL %d start, DSi %d, clock x%d, %s\n", KIRA_NUM, isDSiMode(), isDSiMode() ? 2 : 1, s_savePath); log_write();
#ifdef HDK_TOPTEST
        { void card_top_test(void); card_top_test(); }
#endif
    }
    return true;
}

bool script_active(void) { return s_data != NULL; }
bool script_flag(int f) { return s_data && f >= 0 && f < MAXFLAG && flag(f); }

// ---- main menu: NEW GAME / CONTINUE, then a file list (like the PS2 memory card screen) ----------
static void fmt_time(char *b, u32 frames) {      // h:mm:ss like the 3DS port ("Play time %s")
    u32 sec = frames * TICK_VBL / 60;
    snprintf(b, 12, "%lu:%02lu:%02lu", (unsigned long)(sec / 3600), (unsigned long)(sec / 60 % 60), (unsigned long)(sec % 60));
}

// One list for all menus: the options stand on the touch screen; D-pad + A / B / X, or the stylus. Only the colours of the rows change while
// moving, nothing is drawn again. Returns the row, -1 back, -2 the word below right (X); *cur follows the cursor.
void screens_on(void);       // intro.c
static int menu_list(const char *title, const char *const *lab, int n, int *cur, const char *left, const char *right, const char *pic) {
    ui_list_draw(title, lab, n, *cur, left, right); int shown = -1;
    for (;;) {
        if (pic && shown != *cur) { char b[16]; snprintf(b, sizeof b, pic, *cur); pic_show(b); shown = *cur; }
        screens_on();
        audio_update(); swiWaitForVBlank(); scanKeys(); int k = keysDown(), was = *cur;
        if (k & KEY_TOUCH) { touchPosition t; touchRead(&t); int r = ui_list_touch(t.px, t.py); if (r >= 0) { *cur = r; k |= KEY_A; } else if (r == -1 && left && *left) k |= KEY_B; else if (r == -2 && right && *right) k |= KEY_X; }
        if (k & KEY_UP) *cur = (*cur + n - 1) % n;
        if (k & KEY_DOWN) *cur = (*cur + 1) % n;
        if (*cur != was) { ui_list_mark(*cur); if (!(k & KEY_A)) ui_se(SE_MOVE); }
        if ((k & KEY_A) || ((k & KEY_START) && !left)) { ui_se(SE_OK); if (pic && shown != *cur) { char b[16]; snprintf(b, sizeof b, pic, *cur); pic_show(b); } for (int i = 0; i < 6; i++) { audio_update(); swiWaitForVBlank(); } return *cur; }
        if ((k & KEY_B) && left && *left) { ui_se(SE_BACK); return -1; }
        if ((k & KEY_X) && right && *right) { ui_se(SE_OK); return -2; }
    }
}
// a page of the main menu: everything to choose stands on the touch screen, in the title's own lettering; the logo on the other one
bool menu_page(const char *name, int cur); void menu_page_mark(int cur); int menu_page_touch(int x, int y, bool back);
static int menu_art(const char *name, int n, int *cur, bool back) {
    if (!menu_page(name, *cur)) return -9;
    screens_on();
    for (;;) {
        audio_update(); swiWaitForVBlank(); scanKeys(); int k = keysDown(), was = *cur;
        if (k & KEY_TOUCH) { touchPosition t; touchRead(&t); int r = menu_page_touch(t.px, t.py, back); if (r >= 0) { *cur = r; k |= KEY_A; } else if (r == -1) k |= KEY_B; }
        if (k & KEY_UP) *cur = (*cur + n - 1) % n;
        if (k & KEY_DOWN) *cur = (*cur + 1) % n;
        if (*cur != was) { menu_page_mark(*cur); if (!(k & KEY_A)) ui_se(SE_MOVE); }
        if ((k & KEY_A) || ((k & KEY_START) && !back)) { ui_se(SE_OK); for (int i = 0; i < 8; i++) { audio_update(); swiWaitForVBlank(); } return *cur; }
        if ((k & KEY_B) && back) { ui_se(SE_BACK); return -1; }
    }
}
static bool sure(const char *q) { static const char *const yn[2] = { "Yes", "No" }; int c = 1; return menu_list(q, yn, 2, &c, "Back", NULL, NULL) == 0; }

// File list in the 3DS port's wording ("SILENT HILL 2 Save Files", "File n", "Play time ...  Saves n", "No file data."). The chosen file (0..2), or -1 = back
static int pick_file(bool forLoad) {
    int cur = 0; if (forLoad) while (cur < NSLOT - 1 && !s_sf.slot[cur].used) cur++;
    for (;;) {
        static char l[NSLOT][64]; const char *lab[NSLOT]; bool any = false;
        for (int i = 0; i < NSLOT; i++) {
            Slot *sl = &s_sf.slot[i]; char t[12]; lab[i] = l[i];
            if (sl->used) { any = true; fmt_time(t, sl->frames); snprintf(l[i], sizeof l[i], "%d  %.16s  %s  Saves %d", i + 1, sl->area, t, sl->pad[0]); }
            else snprintf(l[i], sizeof l[i], "%d  No file data.", i + 1);
        }
        int r = menu_list(forLoad ? "Continue: choose a file" : "Choose a file", lab, NSLOT, &cur, "Back", any ? "Erase" : NULL, NULL);
        if (r == -1) return -1;
        if (r == -2) { if (s_sf.slot[cur].used && sure("Erase this file?")) { s_sf.slot[cur].used = 0; save_store(); } continue; }
        if (forLoad ? s_sf.slot[r].used : !s_sf.slot[r].used || sure("Overwrite this file?")) return r;
    }
}

#ifdef HDK_GAME
int script_seconds(void) { return s_frames * TICK_VBL / 60; }
int script_list(const char *title, const char *const *lab, int n, int *cur, const char *left, const char *right) { return menu_list(title, lab, n, cur, left, right, NULL); }     // over a still (memos)
bool script_save_menu(const char *area) {          // save screen asked for by the game layer (blocks)
    static char name[20]; snprintf(name, sizeof name, "%s", area); s_area = name;
    pic_show("savebg"); int f = pick_file(false); bool ok = false;
    if (f >= 0) { s_slot = f; ok = save_write(); ui_menu_clear(); ui_menu_print(11, 0, ok ? "Save completed." : "Save error occurred.", true); for (int i = 0; i < 60; i++) { audio_update(); swiWaitForVBlank(); } }
    pic_hide(); ui_menu_clear(); return ok;
}
#endif

// new game or continue: returns after placing the walker (the caller loads rooms through hooks)
// Title screen = the game's own title art with the NEW GAME / CONTINUE label art (pictures from tools/mkpic.py);
// the file list uses the red save-screen picture; the text goes on the touch screen.
#ifdef HDK_GAME
// NEW GAME asks what the 3DS port asks: the scenario, the action level and (James' game only) the riddle level. -1 = back
static int pick_row(char kind, const char *title, int msg0, int n, int cur) {
    char pg[8] = "menu_x"; pg[5] = kind; int v = menu_art(pg, n, &cur, true); if (v != -9) return v;
    static char l[4][60]; const char *lab[4]; char pic[12]; snprintf(pic, sizeof pic, "menu_%c%%d", kind);
    for (int i = 0; i < n && i < 4; i++) { const char *t = game_option_text(msg0 + i); snprintf(l[i], sizeof l[i], "%.56s", t ? t : "?"); l[i][strcspn(l[i], "\n")] = 0; lab[i] = l[i]; }
    return menu_list(title, lab, n, &cur, "Back", NULL, pic);
}
static bool s_wish;
static bool pick_new(void) {
    const char *t[3]; for (int i = 0; i < 3; i++) t[i] = NULL;
    int step = 0, sc = 0, a = 1, r = 1;
    while (step >= 0) {
        t[0] = game_option_text(step == 0 ? 240 : 245 + step); char h[40]; snprintf(h, sizeof h, "%.38s", t[0] ? t[0] : "NEW GAME"); h[strcspn(h, "\n")] = 0;
        int v = step == 0 ? pick_row('s', h, 252, 2, sc) : step == 1 ? pick_row('a', h, 248, 4, a) : pick_row('r', h, 248, 3, r);
        if (v < 0) { step--; continue; }
        if (step == 0) sc = v; else if (step == 1) a = v; else r = v;
        if (step == 2 || (step == 1 && sc)) { s_wish = sc; game_levels(2 - r, 3 - a); return true; }
        step++;
    }
    return false;
}
#endif

bool g_loadNow;
void script_begin(void) {
    save_load_all(); options_load(); log_add("  title menu, %d KB free\n", heap_free() >> 10); log_write();      // a start without a room after it: did he switch off here, or did it stop?
    int item = 0; for (int i = 0; i < NSLOT; i++) if (s_sf.slot[i].used) item = 1;       // cursor on CONTINUE when there is something to continue
    for (;;) {
        static const char *const lab[2] = { "New Game", "Continue" }; bool any = false; for (int i = 0; i < NSLOT; i++) any |= s_sf.slot[i].used != 0;
        bool now = g_loadNow && any; g_loadNow = false; if (now) item = 1;       // LOAD GAME of the pause menu: straight to the files
        if (now || menu_art("menu_t", 2, &item, false) >= 0 || menu_list(s_store ? "" : "No card: saves are not kept", lab, 2, &item, NULL, NULL, "menu_t%d") >= 0) {
            if (item == 1 && !any) { pic_show("savebg"); static const char *const ok[1] = { "OK" }; int c = 0; menu_list("There is no save file yet.", ok, 1, &c, NULL, NULL, NULL); item = 0; continue; }
#ifdef HDK_GAME
            if (item == 0 && !pick_new()) continue;
#endif
            pic_show("savebg");
            int f = pick_file(item == 1);
            if (f < 0) continue;
            s_slot = f; log_add("  %s, file %d\n", item == 1 ? "continue" : "new game", f + 1); log_write(); ui_se(SE_START);
            pic_hide();
            ui_menu_clear();
            if (item == 1) {
                Slot *sl = &s_sf.slot[f];
                memcpy(s_flags, sl->flags, sizeof s_flags);
                memcpy(s_zoneDone, sl->zones, sizeof s_zoneDone);
                s_frames = sl->frames;
#ifdef HDK_GAME
                game_state_set(sl->game);
#endif
#ifdef HDK_GAME
                loading_start(300);
#endif
                engine_goto_room(sl->room, true, sl->x, sl->y, sl->z, sl->angle);
                memset(s_inside, 0xFF, sizeof s_inside);
#ifdef HDK_GAME
                game_loaded();
#endif
                if (s_h->pc_loaded != 0xFFFFFFFF) run(s_h->pc_loaded);
                return;
            }
            s_frames = 0;
#ifdef HDK_GAME
            game_new();
#endif
            memset(s_flags, 0, sizeof s_flags); memset(s_zoneDone, 0, sizeof s_zoneDone); s_pc = -1; s_waitKind = W_NONE; g_npcOn = false;
            for (u32 i = 0; i < s_h->nwall && i < 256; i++) s_wallOn[i] = s_wall[i].on;      // the way into the forest is shut again until he has the map
#ifdef HDK_GAME
            if (s_wish) { game_new_wish(); memset(s_inside, 0xFF, sizeof s_inside); return; }
#endif
            s32 *st = (s32 *)(s_data + s_h->o_start);
            engine_goto_room(roomName(st[0]), st[1], CM2FX(st[2]), CM2FX(st[3]), CM2FX(st[4]), DEG(st[5]));
            memset(s_inside, 0xFF, sizeof s_inside);      // starting inside a zone does not fire it
            if (s_h->pc_new != 0xFFFFFFFF) run(s_h->pc_new);
            return;
        }
    }
}

// walk.c asks before every step: true = a script wall covers (x, z) in this room
bool script_blocked(fx x, fx z) {
    if (!s_data) return false;
    int px = (int)((int64_t)x * 100 >> 12), pz = (int)((int64_t)z * 100 >> 12);
    for (u32 i = 0; i < s_h->nwall && i < 256; i++) {
        HksWall *w = &s_wall[i];
        if (!s_wallOn[i] || strcmp(roomName(w->room), g_room.name)) continue;
        if (px >= w->x0 && px <= w->x1 && pz >= w->z0 && pz <= w->z1) {
            s_bumpX = px; s_bumpZ = pz; s_bumpAge = 0;
            return true;
        }
    }
    return false;
}
// the hand-built opening: a place where A does something, for the button sign
bool script_action_near(void) {
    if (s_pc >= 0 || !s_h) return false;
    int px = (int)((int64_t)g_e.pl.x * 100 >> 12), pz = (int)((int64_t)g_e.pl.z * 100 >> 12);
    for (u32 i = 0; i < s_h->nzone && i < MAXZONE; i++) {
        const HksZone *z = &s_zone[i]; if (!(z->flags & 1) || (z->flags & 4) || px < z->x0 || px > z->x1 || pz < z->z0 || pz > z->z1) continue;
        if ((z->flags & 2) && (s_zoneDone[i >> 3] >> (i & 7)) & 1) continue;
        const u32 *c = &s_code[z->pc]; if ((c[0] == OP_IF && flag(c[1])) || (c[0] == OP_IFNOT && !flag(c[1]))) continue;      // nothing to do here now (the map is taken, Angela not met yet): no sign
        if (!strcmp(roomName(z->room), g_room.name)) return true;
    }
    return false;
}

static void check_zones(int down) {
#ifdef HDK_GAME
    if (game_on()) return;                              // the game's own tables run this room
#endif
    if (s_bumpAge < 99) s_bumpAge++;
    if (s_pc >= 0) return;
    int px = (int)((int64_t)g_e.pl.x * 100 >> 12), pz = (int)((int64_t)g_e.pl.z * 100 >> 12);
    for (u32 i = 0; i < s_h->nzone && i < MAXZONE; i++) {
        HksZone *z = &s_zone[i];
        if (strcmp(roomName(z->room), g_room.name)) continue;
        bool in = px >= z->x0 && px <= z->x1 && pz >= z->z0 && pz <= z->z1;
        if (z->flags & 8) {                                 // an area of the game's own table: starts whenever he stands in it, its label asks the flags
            const s16 *v = (const s16 *)(s_data + s_h->o_poly) + z->poly * 8; bool c = false;
            if (in) for (int k = 0, j = 3; k < 4; j = k++) if ((v[2 * k + 1] > pz) != (v[2 * j + 1] > pz) && px < (v[2 * j] - v[2 * k]) * (pz - v[2 * k + 1]) / (v[2 * j + 1] - v[2 * k + 1]) + v[2 * k]) c = !c;
            const u32 *o = &s_code[z->pc]; if (c && !((o[0] == OP_IF && flag(o[1])) || (o[0] == OP_IFNOT && !flag(o[1])))) { run(z->pc); return; }
            continue;
        }
        bool was = (s_inside[i >> 5] >> (i & 31)) & 1;
        if (in) s_inside[i >> 5] |= 1u << (i & 31); else s_inside[i >> 5] &= ~(1u << (i & 31));
        bool done = (s_zoneDone[i >> 3] >> (i & 7)) & 1;
        if ((z->flags & 2) && done) continue;
        bool fire;
        if (z->flags & 4) {      // touch: inside, or bumped a wall inside it in the last frames
            bool bump = s_bumpAge <= 2 && s_bumpX >= z->x0 && s_bumpX <= z->x1 && s_bumpZ >= z->z0 && s_bumpZ <= z->z1;
            bool armed = (s_touchArmed[i >> 5] >> (i & 31)) & 1;
            fire = armed && (in || bump);
            if (fire) s_touchArmed[i >> 5] &= ~(1u << (i & 31));
            else if (!in && s_bumpAge > 20) s_touchArmed[i >> 5] |= 1u << (i & 31);   // backed off: re-arm
        } else fire = (z->flags & 1) ? (in && (down & KEY_A)) : (in && !was);
        if (fire) {
            s_zoneDone[i >> 3] |= 1 << (i & 7);
            run(z->pc);
            return;
        }
    }
}

// one step per frame; returns true while an event holds the walker
bool script_update(int down) {
#ifdef HDK_GAME
    if (g_loadStay) return true;                            // the steps are on the screen: the story waits
#endif
    demo_tick();
    if (!s_data) return false;
    s_tick += VBL_PER_FRAME; if (s_tick >= (u32)TICK_VBL) { s_tick -= TICK_VBL; s_frames++; }
    if (s_pc < 0) { check_zones(down); return g_scriptLock = false; }
    switch (s_waitKind) {
    case W_TEXT:
        if (!(down & (KEY_A | KEY_B | KEY_TOUCH))) return true;
        if (s_rest) { s_rest = ui_dialog(s_restSpk, s_rest); return true; }       // next page of a long line
        ui_dialog_clear();
        break;
    case W_WAIT:
        if (--s_waitFrames > 0) return true;
        break;
    case W_VOICE:
        if (audio_playing() && !(down & (KEY_A | KEY_B | KEY_START))) return true;
        audio_stop();
        break;
    case W_VSUB: {
        bool skip = down & (KEY_A | KEY_B | KEY_START);
        if (audio_playing() && !skip) {
            u32 ms = audio_ms(); int cur = -1;
            for (int i = 0; i < s_nsub; i++) if (ms >= s_sub[i].a && ms < s_sub[i].b) cur = i;
            if (cur != s_subCur) { s_subCur = cur; if (cur >= 0) ui_caption(s_sub[cur].spk, s_sub[cur].txt); else ui_dialog_clear(); }
            return true;
        }
        audio_stop(); ui_dialog_clear(); s_subCur = -1; g_scriptBlank = false;
        break; }
    case W_WALK:
        if (g_scriptWalk) return true;
        break;
    case W_SAVE:
        if (down & KEY_A) {      // A = accept
            { char m[64]; snprintf(m, sizeof m, save_write() ? "Save completed." : "Save error occurred."); ui_dialog("", m); }
            s_waitKind = W_TEXT;
            return true;
        }
        if (!(down & KEY_B)) return true;
        ui_dialog_clear();
        break;
    }
    s_waitKind = W_NONE;
    for (int guard = 0; guard < 256; guard++) {
        if (s_pc < 0 || (u32)s_pc >= s_h->ncode) { s_pc = -1; break; }
        u32 *c = &s_code[s_pc];
        switch (c[0]) {
        case OP_END: s_pc = -1; ui_dialog_clear(); return g_scriptLock = false;
        case OP_TEXT: s_restSpk = ""; s_rest = ui_dialog("", str(c[1])); s_pc += 2; s_waitKind = W_TEXT; return true;
        case OP_SAY: s_restSpk = str(c[1]); s_rest = ui_dialog(s_restSpk, str(c[2])); s_pc += 3; s_waitKind = W_TEXT; return true;
        case OP_MSG: s_restSpk = ""; s_rest = ui_dialog("", msg_line(str(c[1]), (int)c[2])); s_pc += 3; s_waitKind = W_TEXT; return true;   // text from the user's own message files
        case OP_VOICE: audio_play(str(c[1])); s_pc += 2; s_waitKind = W_VOICE; return true;
        case OP_SOUND: audio_play(str(c[1])); s_pc += 2; break;
        case OP_MOVIE: g_scriptBlank = true; render_frame(); swiWaitForVBlank(); render_frame(); { int v0_ = g_vbl; movie_play(str(c[1])); demo_pause(g_vbl - v0_); } g_scriptBlank = false; s_pc += 2; break;   // no 3D behind a movie
        case OP_SET: s_flags[c[1] >> 3] |= 1 << (c[1] & 7); s_pc += 2; ui_game_refresh(); break;
        case OP_CLEAR: s_flags[c[1] >> 3] &= ~(1 << (c[1] & 7)); s_pc += 2; ui_game_refresh(); break;
        case OP_IF: s_pc = flag(c[1]) ? (int)c[2] : s_pc + 3; break;
        case OP_IFNOT: s_pc = !flag(c[1]) ? (int)c[2] : s_pc + 3; break;
        case OP_DEMO: demo_start(str(c[1])); s_pc += 2; break;
        case OP_DEMOOFF: demo_stop(); s_pc += 1; break;
        case OP_RAND: s_pc = (((rand() ^ g_vbl) >> 3) & 1) ? (int)c[1] : s_pc + 2; break;     // 3DS: random talk choice
        case OP_GOTO: s_pc = (int)c[1]; break;
        case OP_ROOM:
#ifdef HDK_GAME
            game_way_begin(roomName(c[1]));
#endif
            engine_goto_room(roomName(c[1]), c[2], CM2FX((s32)c[3]), CM2FX((s32)c[4]), CM2FX((s32)c[5]), DEG((s32)c[6]));
            memset(s_inside, 0xFF, sizeof s_inside);          // arriving inside a zone does not fire it
            s_pc += 7;
#ifdef HDK_GAME
            game_way_end();
#endif
            return true;
        case OP_WAIT: s_waitFrames = (int)c[1] / VBL_PER_FRAME; s_pc += 2; s_waitKind = W_WAIT; return true;
        case OP_LOCK: g_scriptLock = true; s_pc += 1; break;
        case OP_UNLOCK: g_scriptLock = false; s_pc += 1; break;
        case OP_WALLON: if (c[1] < 256) s_wallOn[c[1]] = 1; s_pc += 2; break;
        case OP_WALLOFF: if (c[1] < 256) s_wallOn[c[1]] = 0; s_pc += 2; break;
        case OP_VSUB: sub_load(str(c[1])); audio_play(str(c[1])); s_pc += 2; s_waitKind = W_VSUB; return true;
        case OP_CAMSET: for (int i = 0; i < 6; i++) g_scriptEye[i] = (s32)c[1 + i]; g_scriptEyeOn = true; s_pc += 7; break;
        case OP_PIC: g_scriptBlank = true; render_frame(); pic_show(str(c[1])); s_pc += 2; break;
        case OP_PICOFF: pic_hide(); g_scriptBlank = false; s_pc += 1; break;
        case OP_NPC:
            actor_slot(1); if (!actor_ready()) actor_load(str(c[1])); actor_slot(0);
            g_npcPos[0] = (s32)c[2]; g_npcPos[1] = (s32)c[3]; g_npcPos[2] = (s32)c[4]; g_npcPos[3] = (s32)c[5];
            g_npcOn = true; snprintf(g_npcRoom, sizeof g_npcRoom, "%s", g_room.name); s_pc += 6; break;
        case OP_NPCOFF: g_npcOn = false; s_pc += 1; break;
        case OP_WALKSPEED: g_walkPct = (int)c[1]; s_pc += 2; break;
        case OP_WALK: case OP_WALKBG:
            if (g_walkN < 4) { g_walkQ[g_walkN][0] = (s32)c[1]; g_walkQ[g_walkN][1] = (s32)c[2]; g_walkN++; }
            g_scriptWalk = true; s_pc += 3;
            if (c[0] == OP_WALK) { s_waitKind = W_WALK; return true; }
            break;
        case OP_CAMERA: g_scriptEyeOn = false; g_scriptCam = c[1] == 0xFFFF ? -1 : (int)c[1]; s_pc += 2; break;
        case OP_SAVE:
            s_area = str(c[1]);
            ui_dialog("", s_sf.slot[s_slot].used ? "Do you wish to overwrite?|A: yes   B: no" : "Save to new file.|A: yes   B: no");
            s_pc += 2; s_waitKind = W_SAVE; return true;
        default: s_pc = -1; break;
        }
    }
    return g_scriptLock;
}
