/* .cube reader and a fast LUT for 8 bit 4:2:2 pictures. No library, no firmware: the same code runs on a PC.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef LUT_H
#define LUT_H
#include <stdint.h>

#define LUT_SIZE_MAX 65u
#define LUT_NODES(n) ((n) * (n) * (n))
enum { LUT_OK = 0, LUT_BIG = 1 /* more nodes than there is room for: size is in .n */, LUT_KIND = 2 /* 1D, or no 3D table */,
       LUT_TEXT = 3 /* not a .cube file, or damaged */ };

typedef struct {
    uint16_t *rgb;                       /* buffered nodes of 3, red fastest; value = (v + 0.5) * 32767 */
    uint32_t room, n, have, error, len;
    uint32_t first;                      /* index of the first buffered RGB node in the file */
    float lo[3], hi[3];
    char line[256];
} LutFile;
void lut_begin(LutFile *f, uint16_t *rgb, uint32_t room_nodes);
uint32_t lut_feed(LutFile *f, const uint8_t *data, uint32_t bytes);   /* LUT_OK or the error, which stays */
uint32_t lut_end(LutFile *f);

/* The table for the pictures: 33 steps of 8 codes in luma, Cb and Cr, so that every 8 bit value falls on an
 * eighth of a step. Entries are Y Cb Cr in 1/64. */
#define LUT_GRID 33u
/* Flat [cb][cr][y][Y,Cb,Cr]. One trailing halfword keeps the last SIMD load in bounds. */
#define LUT_VALUES (3u * LUT_NODES(LUT_GRID))
typedef struct { int16_t at[LUT_VALUES + 1u]; } LutTable;

/* one colour, 0..1 in and out, tetrahedral; values a little outside 0..1 follow the edge of the table */
int lut_color(const LutFile *f, const float in[3], float out[3]); /* 0 outside the buffered blue planes */
/* One Cb plane. Returns the number of entries covered by complete pairs of buffered blue planes. */
uint32_t lut_bake(LutTable *t, const LutFile *f, uint32_t percent, uint32_t cb);
/* rows of a picture in place: full range BT.601, luma plane and Cb Cr pairs (swap: Cr Cb); even width */
void lut_rows(const LutTable *t, uint8_t *y, uint8_t *c, uint32_t y_stride, uint32_t c_stride, uint32_t width,
              uint32_t rows, uint32_t swap);
/* Packed pre-scan rows: only the pairs at x=0,8,... consumed by film_haze_row. */
void lut_haze_rows(const LutTable *t, uint8_t *y, uint8_t *c, uint32_t width, uint32_t rows, uint32_t swap);
#endif
