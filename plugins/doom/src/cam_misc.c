/* Settings and files for DOOM on the camera: replaces m_misc.c (whose settings table keeps pointers in an int).
 * M_WriteFile, M_ReadFile and M_DrawText are id Software's. SPDX-License-Identifier: GPL-2.0-or-later */
#include "cam_port.h"
#include "doomdef.h"
#include "z_zone.h"
#include "m_swap.h"
#include "w_wad.h"
#include "i_system.h"
#include "v_video.h"
#include "hu_stuff.h"
#include "doomstat.h"
#include "m_misc.h"
#include "plat.h"

extern patch_t *hu_font[HU_FONTSIZE];
int M_DrawText(int x, int y, boolean direct, char *string)
{
    while (*string) {
        int c = toupper(*string) - HU_FONTSTART;
        string++;
        if (c < 0 || c >= HU_FONTSIZE) { x += 4; continue; }
        int w = SHORT(hu_font[c]->width);
        if (x + w > SCREENWIDTH) break;
        if (direct) V_DrawPatchDirect(x, y, 0, hu_font[c]);
        else V_DrawPatch(x, y, 0, hu_font[c]);
        x += w;
    }
    return x;
}

boolean M_WriteFile(char const *name, void *source, int length)
{
    int h = open(name, O_WRONLY);
    if (h < 0) return false;
    int n = write(h, source, length);
    int c = close(h);
    return n == length && c == 0;
}

int M_ReadFile(char const *name, byte **buffer)
{
    int h = open(name, O_RDONLY);
    if (h < 0) I_Error("Couldn't read file %s", name);
    int length = cam_filesize(h);
    byte *buf = length > 0 ? Z_Malloc(length, PU_STATIC, NULL) : NULL;
    int n = buf ? read(h, buf, length) : -1;
    close(h);
    if (n < length || !buf) I_Error("Couldn't read file %s", name);
    *buffer = buf;
    return length;
}

/* What m_misc.c owned. Keys are fixed (cam_sys.c turns the camera's buttons into them). */
int usemouse, usejoystick;
extern int key_right, key_left, key_up, key_down, key_strafeleft, key_straferight, key_fire, key_use, key_strafe, key_speed;
extern int mousebfire, mousebstrafe, mousebforward, joybfire, joybstrafe, joybuse, joybspeed;
extern int mouseSensitivity, showMessages, detailLevel, screenblocks, numChannels, snd_SfxVolume, snd_MusicVolume;
extern int cam_autorun;

typedef struct { const char *name; int *at; int value, lo, hi; } setting_t;
static const setting_t settings[] = {
    {"sfx_volume", &snd_SfxVolume, 8, 0, 15}, {"music_volume", &snd_MusicVolume, 8, 0, 15},
    {"show_messages", &showMessages, 1, 0, 1}, {"mouse_sensitivity", &mouseSensitivity, 5, 0, 9},
    {"screenblocks", &screenblocks, 10, 3, 11}, {"detaillevel", &detailLevel, 0, 0, 1},
    {"usegamma", &usegamma, 1, 0, 4}, {"always_run", &cam_autorun, 1, 0, 1},
};
#define SETTINGS ((int)(sizeof settings / sizeof settings[0]))

void M_SaveDefaults(void)
{
    char t[512]; int n = 0;
    for (int i = 0; i < SETTINGS; ++i) n += sprintf(t + n, "%s %d\r\n", settings[i].name, *settings[i].at);
    M_WriteFile("doom.cfg", t, n);
}

void M_LoadDefaults(void)
{
    key_right = KEY_RIGHTARROW; key_left = KEY_LEFTARROW; key_up = KEY_UPARROW; key_down = KEY_DOWNARROW;
    key_strafeleft = ','; key_straferight = '.';
    key_fire = KEY_RCTRL; key_use = ' '; key_strafe = KEY_RALT; key_speed = KEY_RSHIFT;
    usemouse = usejoystick = 0; numChannels = 8;
    for (int i = 0; i < SETTINGS; ++i) *settings[i].at = settings[i].value;
    char t[513];
    int h = open("doom.cfg", O_RDONLY);
    if (h < 0) return;
    int n = read(h, t, 512);
    close(h);
    if (n < 0) n = 0;
    t[n] = 0;
    for (char *p = t; *p;) {
        char *name = p;
        while (*p && *p != ' ' && *p != '\r' && *p != '\n') ++p;
        size_t len = (size_t)(p - name);
        if (*p == ' ')
            for (int i = 0; i < SETTINGS; ++i)
                if (len == strlen(settings[i].name) && !strncmp(name, settings[i].name, len)) {
                    int v = atoi(p);
                    if (v >= settings[i].lo && v <= settings[i].hi) *settings[i].at = v;
                }
        while (*p && *p != '\n') ++p;
        while (*p == '\n') ++p;
    }
}

void M_ScreenShot(void) {}
