/* DOOM's 320x200 picture on the monitor's screen layer. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef VIDEO_H
#define VIDEO_H
#include <stdint.h>
/* the layer: 1024 x 682, colour Y0 Y1 U V per pixel pair, alpha one byte a pixel in a plane of its own */
#define SCR_W 1024u
#define SCR_H 682u
#define C_STRIDE 2048u
#define A_STRIDE 1024u
#define PIC_X 32u                       /* the picture: 320 x 3 = 960 wide, the full height (close to 4:3) */
void vid_palette(const uint8_t *rgb768);
/* everything black and opaque; the next picture is drawn whole */
void vid_clear(uint8_t *colour, uint8_t *alpha, void (*flush)(const void *, uint32_t));
/* draws the source rows that changed since the last call; returns how many */
uint32_t vid_draw(uint8_t *colour, const uint8_t *src, void (*flush)(const void *, uint32_t));
/* The camera's own picture, packed: runs of equal 32-bit words. Bytes used, 0 when it does not fit. */
uint32_t vid_pack(const uint8_t *plane, uint32_t bytes, uint32_t *out, uint32_t cap_words);
void vid_unpack(uint8_t *plane, uint32_t bytes, const uint32_t *in);
#endif
