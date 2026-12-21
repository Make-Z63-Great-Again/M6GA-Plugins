/* DOOM's system layer on the camera: replaces i_main, i_system, i_net, i_video and i_sound.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "cam_port.h"
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "d_event.h"
#include "d_net.h"
#include "g_game.h"
#include "i_net.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_misc.h"
#include "v_video.h"
#include "w_wad.h"
#include "plat.h"

#ifdef DOOM_PC
static int leave_code;
#define cam_setjmp(b) (__builtin_setjmp((void **)(b)) ? leave_code : 0)
#define cam_longjmp(b, v) (leave_code = (v), __builtin_longjmp((void **)(b), 1))
#else
int cam_setjmp(uint64_t *buf) __attribute__((returns_twice));
__attribute__((noreturn)) void cam_longjmp(uint64_t *buf, int value);
#endif

int cam_autorun;
int mb_used = 6;
static ticcmd_t emptycmd;
static int ended;                       /* the engine is on its way out: no second error */

/* what outlives a game: not in the engine's own sections */
#if defined(__aarch64__)
#pragma clang section data = "" bss = ""
#endif
char doom_error[160];
static uint64_t leave[32];
static char wad_name[96], folder_name[64];

char *cam_wadname(void) { return wad_name; }

/* ---- files: names without a drive are in the game's folder ---- */
#undef open
#undef d_open
int cam_path(char *out, int cap, const char *name)
{
    int n = 0;
    if (!(name[0] && name[1] == ':')) for (const char *s = folder_name; *s && n < cap - 1; ++s) out[n++] = *s;
    for (; *name && n < cap - 1; ++name) out[n++] = (char)toupper((unsigned char)*name);
    out[n] = 0;
    return *name == 0;
}

/* ---- version: from the map names in the WAD directory ---- */
int cam_gamemode(void)
{
    struct { char id[4]; int count, at; } head;
    struct { int pos, size; char name[8]; } e[64];
    int h = plat_open(wad_name, 0), mode = indetermined, maps = 0;
    if (h < 0) I_Error("Can't open %s", wad_name);
    if (plat_read(h, &head, sizeof head) != (int)sizeof head || (strncmp(head.id, "IWAD", 4) && strncmp(head.id, "PWAD", 4)) ||
        head.count <= 0 || head.count > 65536 || head.at < 12 || plat_seek(h, head.at) < 0) {
        plat_close(h);
        I_Error("%s is not a WAD file", wad_name);
    }
    for (int left = head.count; left > 0;) {
        int k = left < 64 ? left : 64;
        if (plat_read(h, e, k * 16) != k * 16) break;
        for (int i = 0; i < k; ++i) {
            const char *s = e[i].name;
            if (!strncmp(s, "MAP01", 8)) maps |= 16;
            else if (s[0] == 'E' && s[1] >= '1' && s[1] <= '4' && s[2] == 'M' && s[3] == '1' && !s[4]) maps |= 1 << (s[1] - '1');
        }
        left -= k;
    }
    plat_close(h);
    if (maps & 16) mode = commercial;
    else if (maps & 8) mode = retail;
    else if (maps & 4) mode = registered;
    else if (maps & 1) mode = shareware;
    return mode;
}

/* ---- i_system ---- */
void I_Tactile(int on, int off, int total) {}
ticcmd_t *I_BaseTiccmd(void) { return &emptycmd; }
int I_GetHeapSize(void) { return mb_used * 1024 * 1024; }
byte *I_ZoneBase(int *size)
{
    byte *p = plat_zone(size);
    if (!p) I_Error("Not enough free memory");
    printf("zone %d KiB\n", *size / 1024);
    return p;
}
int I_GetTime(void) { return (int)((uint64_t)plat_ms() * TICRATE / 1000u); }
void I_Init(void) { I_InitSound(); }
/* 70 per second; the long one is the last sound before the game ends */
void I_WaitVBL(int count) { plat_sleep((uint32_t)(count < 1 ? 1 : count > 105 ? 105 : count) * 14u); }
void I_BeginRead(void) {}
void I_EndRead(void) {}
byte *I_AllocLow(int length)
{
    byte *p = malloc((size_t)length);
    if (!p) I_Error("Not enough free memory");
    memset(p, 0, (size_t)length);
    return p;
}
void d_exit(int code) { cam_longjmp(leave, code ? 2 : 1); }
void I_Quit(void)
{
    if (!ended) { ended = 1; M_SaveDefaults(); }
    d_exit(0);
}
void I_Error(char *error, ...)
{
    if (!ended) {
        ended = 1;
        va_list ap;
        va_start(ap, error);
        d_vsnprintf(doom_error, sizeof doom_error, error, ap);
        va_end(ap);
        plat_log("error: "); plat_log(doom_error); plat_log("\n");
    }
    d_exit(1);
}

/* ---- i_net: one player ---- */
void I_InitNetwork(void)
{
    doomcom = malloc(sizeof(*doomcom));
    if (!doomcom) I_Error("Not enough free memory");
    memset(doomcom, 0, sizeof(*doomcom));
    doomcom->ticdup = 1;
    doomcom->id = DOOMCOM_ID;
    doomcom->numplayers = doomcom->numnodes = 1;
    doomcom->deathmatch = false;
    doomcom->consoleplayer = 0;
    netgame = false;
}
void I_NetCmd(void) { I_Error("no network"); }

/* ---- i_sound: effects are in cam_sound.c; there is no music yet ---- */
void I_InitMusic(void) {}
void I_ShutdownMusic(void) {}
void I_SetMusicVolume(int volume) {}
void I_PauseSong(int handle) {}
void I_ResumeSong(int handle) {}
int I_RegisterSong(void *data) { return 1; }
void I_PlaySong(int handle, int looping) {}
void I_StopSong(int handle) {}
void I_UnRegisterSong(int handle) {}
int I_QrySongPlaying(int handle) { return 0; }

/* ---- i_video ---- */
void I_InitGraphics(void) {}
void I_ShutdownGraphics(void) {}
void I_StartFrame(void) {}
void I_UpdateNoBlit(void) {}
void I_ReadScreen(byte *scr) { memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT); }
void I_SetPalette(byte *palette)
{
    byte p[768];
    for (int i = 0; i < 768; ++i) p[i] = gammatable[usegamma][palette[i]];
    plat_palette(p);
}
void I_FinishUpdate(void) { plat_frame(screens[0]); }

/* ---- buttons -> DOOM keys ----
 * Playing: selector = walk and turn, sub-selector = walk and side-step, full press or AF-ON = fire, OK = use,
 *   i = always run on/off, playback = map, dial = weapon, zoom +/- = view size (map: zoom), MENU = menu.
 * In a menu: selector, OK or full press = choose, MENU = close, i or delete = back; a yes/no question:
 *   OK = yes, MENU = no. */
#pragma clang section data = "dm_data" bss = "dm_bss"
extern boolean menuactive;
extern int messageToPrint;
extern boolean gamekeydown[];
#define PAIRS 19
static int posted[PAIRS];               /* the key sent for a button that is held, so its release matches */
static uint32_t held;
static int weapon_key, weapon_tic;

static void post(int down, int key)
{
    event_t ev = {down ? ev_keydown : ev_keyup, key, 0, 0};
    D_PostEvent(&ev);
}
static int key_for(uint32_t b)
{
    if (messageToPrint) return b == B_OK || b == B_FULL ? 'y' : b == B_MENU ? 'n' : 0;
    if (menuactive)
        switch (b) {
        case B_UP: case B_SUP: return KEY_UPARROW;
        case B_DOWN: case B_SDOWN: return KEY_DOWNARROW;
        case B_LEFT: case B_SLEFT: return KEY_LEFTARROW;
        case B_RIGHT: case B_SRIGHT: return KEY_RIGHTARROW;
        case B_OK: case B_FULL: return KEY_ENTER;
        case B_MENU: return KEY_ESCAPE;
        case B_I: case B_DEL: return KEY_BACKSPACE;
        default: return 0;
        }
    switch (b) {
    case B_UP: case B_SUP: return KEY_UPARROW;
    case B_DOWN: case B_SDOWN: return KEY_DOWNARROW;
    case B_LEFT: return KEY_LEFTARROW;
    case B_RIGHT: return KEY_RIGHTARROW;
    case B_SLEFT: return ',';
    case B_SRIGHT: return '.';
    case B_OK: return ' ';
    case B_FULL: case B_AFON: return KEY_RCTRL;
    case B_MENU: return KEY_ESCAPE;
    case B_PLAY: return KEY_TAB;
    case B_ZIN: return KEY_EQUALS;
    case B_ZOUT: return KEY_MINUS;
    default: return 0;
    }
}
static int slot_owned(player_t *p, int slot)
{
    switch (slot) {
    case 1: return 1;
    case 3: return p->weaponowned[wp_shotgun] || p->weaponowned[wp_supershotgun];
    case 6: case 7: if (gamemode == shareware) return 0;    /* fall through */
    default: return p->weaponowned[slot - 1];
    }
}
static void turn_weapon(int step)
{
    player_t *p = &players[consoleplayer];
    weapontype_t w = p->pendingweapon == wp_nochange ? p->readyweapon : p->pendingweapon;
    int slot = w == wp_chainsaw ? 1 : w == wp_supershotgun ? 3 : (int)w + 1;
    for (int i = 0; i < 7; ++i) {
        slot += step > 0 ? 1 : -1;
        if (slot > 7) slot = 1;
        if (slot < 1) slot = 7;
        if (slot_owned(p, slot)) break;
    }
    if (weapon_key) post(0, weapon_key);
    weapon_key = '0' + slot; weapon_tic = gametic;
    post(1, weapon_key);
}

void I_StartTic(void)
{
    PlatKeys k;
    int playing = gamestate == GS_LEVEL && !menuactive && !demoplayback;
    if (plat_stop()) I_Quit();
    if (weapon_key && gametic - weapon_tic >= 2) { post(0, weapon_key); weapon_key = 0; }
    while (plat_keys(&k)) {
        uint32_t changed = k.held ^ held;
        held = k.held;
        for (int i = 0; i < PAIRS; ++i) {
            uint32_t b = 1u << i;
            if (!(changed & b)) continue;
            if (k.held & b) {
                if (b == B_I && playing) {
                    cam_autorun = !cam_autorun;
                    if (!cam_autorun) post(0, KEY_RSHIFT);
                    players[consoleplayer].message = cam_autorun ? "always run on" : "always run off";
                    continue;
                }
                if ((posted[i] = key_for(b)) != 0) post(1, posted[i]);
            } else if (posted[i]) {
                int other = 0;                              /* two buttons with one meaning: the last one lets go */
                for (int j = 0; j < PAIRS; ++j) if (j != i && (held & 1u << j) && posted[j] == posted[i]) other = 1;
                if (!other) post(0, posted[i]);
                posted[i] = 0;
            }
        }
        if (k.dial && playing) turn_weapon(k.dial);
    }
    if (playing && cam_autorun && !gamekeydown[KEY_RSHIFT]) post(1, KEY_RSHIFT);
}

/* ---- start and end ---- */
#pragma clang section data = "" bss = ""
#if defined(__aarch64__)
/* hidden: reached relative to the code, no table entry that points at the end of the module */
__attribute__((visibility("hidden"))) extern char __start_dm_data[], __stop_dm_data[], __start_dm_bss[], __stop_dm_bss[];
static char *first;                     /* the engine's data as it was before the first game */
extern void *plat_keep(uint32_t bytes);
static int fresh(void)
{
    size_t d = (size_t)(__stop_dm_data - __start_dm_data);
    if (!first) {
        if (!(first = plat_keep((uint32_t)d))) return 0;
        memcpy(first, __start_dm_data, d);
    }
    else memcpy(__start_dm_data, first, d);
    memset(__start_dm_bss, 0, (size_t)(__stop_dm_bss - __start_dm_bss));
    return 1;
}
#else
static int fresh(void) { return 1; }
#endif

int doom_run(const char *wad, const char *folder)
{
    static char *args[] = {"doom", NULL};
    doom_error[0] = 0;
    if (!fresh()) { strcpy(doom_error, "Not enough free memory"); return 1; }
    strncpy(wad_name, wad, sizeof wad_name - 1);
    strncpy(folder_name, folder, sizeof folder_name - 1);
    int r = cam_setjmp(leave);
    if (r) return r - 1;
    extern int pc_argc; extern char **pc_argv;
#ifdef DOOM_PC
    myargc = pc_argc; myargv = pc_argv;
#else
    myargc = 1; myargv = args;
#endif
    D_DoomMain();
    return 0;
}
