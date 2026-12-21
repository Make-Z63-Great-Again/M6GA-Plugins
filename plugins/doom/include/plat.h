/* What the DOOM engine needs from the machine: implemented by src/module.c (camera) and tests/pc_main.c (PC).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PLAT_H
#define PLAT_H
#include <stdint.h>

/* camera buttons as the engine sees them */
enum {
    B_UP = 1u << 0, B_DOWN = 1u << 1, B_LEFT = 1u << 2, B_RIGHT = 1u << 3,          /* multi selector */
    B_SUP = 1u << 4, B_SDOWN = 1u << 5, B_SLEFT = 1u << 6, B_SRIGHT = 1u << 7,      /* sub-selector (AF stick) */
    B_OK = 1u << 8, B_MENU = 1u << 9, B_PLAY = 1u << 10, B_I = 1u << 11,
    B_FULL = 1u << 12, B_AFON = 1u << 13, B_ZIN = 1u << 14, B_ZOUT = 1u << 15,
    B_DEL = 1u << 16, B_FN1 = 1u << 17, B_FN2 = 1u << 18,
};
typedef struct { uint32_t held; int32_t dial; } PlatKeys;   /* dial: detents turned since the last report */

int plat_open(const char *path, int write);
int plat_read(int fd, void *buf, int bytes);                /* bytes read, -1 on error */
int plat_write(int fd, const void *buf, int bytes);
int plat_seek(int fd, int offset);
int plat_size(int fd);
int plat_close(int fd);
void *plat_alloc(uint32_t bytes);                           /* all blocks are given back when the game ends */
void plat_free(void *p);
uint32_t plat_ms(void);                                     /* game clock: stands still while the game is paused */
void plat_sleep(uint32_t ms);
void plat_log(const char *text);
/* The next key report in order; 0 when there is none. */
int plat_keys(PlatKeys *out);
/* 1 when the game has to end (module switched off, screen off for long). */
int plat_stop(void);
void plat_palette(const uint8_t *rgb768);
void plat_frame(const uint8_t *screen320x200);
/* memory for the engine's zone: the largest block that leaves the camera enough */
void *plat_zone(int *bytes);

/* The next frames of the game's sound, 48 kHz stereo; called on the game's task, only while doom_run is running. */
void snd_mix(int16_t *out, uint32_t frames);

/* Runs the game from its start; returns when the player quits (0) or on an error (1, text in doom_error). */
int doom_run(const char *wad, const char *folder);
extern char doom_error[160];
#endif
