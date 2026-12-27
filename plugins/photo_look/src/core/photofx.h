/* Miniature, mist and one-colour effects on the camera's finished picture, before it is compressed.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 * No camera code here: the same file is tested on a PC. No allocation, no library calls. */
#ifndef PHOTOFX_H
#define PHOTOFX_H
#include <stdint.h>

/* 8 bit full range picture, 4:2:2: one luma plane, one chroma plane with alternating Cb Cr (Cr Cb when swap) */
typedef struct {
    uint8_t *y, *c;
    uint32_t y_stride, c_stride, w, h;       /* w even, PFX_MIN..PFX_MAX both ways */
    uint32_t swap;
    /* for a picture that is not in memory as a whole; all 0 when it is. y and c then hold `ring` rows, picture row r in
     * row r % ring. While row r is made they hold rows r..end-1; what lies further ahead is fetched. */
    uint32_t ring, end;
    /* rows first, first + every, ... of the camera's picture into ahead_y and ahead_c, w bytes from row to row */
    void (*fetch)(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c);
    uint8_t *ahead_y, *ahead_c; uint32_t ahead_rows;
} PfxImage;

enum { PFX_MINIS = 4, PFX_MISTS = 4, PFX_KEEPS = 5 };        /* 0 is off in each */
/* miniature: 1 band in the middle, 2 higher, 3 lower; mist: weak, medium, strong; keep: red, yellow, green, blue */
typedef struct { uint32_t mini, mist, keep; } PfxSet;
/* which side of the stored picture is the scene's top */
enum { PFX_TOP = 0, PFX_RIGHT = 1, PFX_LEFT = 2, PFX_BOTTOM = 3 };

#define PFX_MIN 256u
#define PFX_MAX 8256u
#define PFX_LEVELS 5u                        /* three blurs for the miniature, two glows for the mist */
#define PFX_WIDEST 2272u
#define PFX_CELLS (PFX_WIDEST + 760u + 288u + 568u + 144u)

/* a blurred copy of the picture, one value per u x u pixels, made row by row just ahead of the output */
typedef struct {
    uint32_t u, cw, ch, next, glow, cap;     /* next: first cell row not read yet */
    int32_t have[2];                         /* which cell rows are in line[] */
    int16_t *ring[8][3], *line[2][3];
} PfxLevel;

typedef struct {
    PfxImage im;
    PfxSet set;
    PfxLevel level[PFX_LEVELS];
    uint32_t used, row;                      /* bit per level; next row to make */
    uint32_t across;                         /* the band runs along the columns */
    int16_t cells[PFX_CELLS * 3u * 10u];
    int16_t mid[PFX_WIDEST];                 /* one channel of one level at a time */
    /* All fetches and cell sums finish before the three blurs and output row are needed. */
    union {
        struct { uint8_t ahead[16u * 6048u * 2u]; int32_t sum[3][PFX_WIDEST]; };
        struct { int16_t e[3][3][PFX_MAX], out[3][PFX_MAX]; };
    };
    uint16_t blur[PFX_MAX];                 /* step in high bits, low 9 bits retain 0..256 inclusive */
    uint8_t shine[256];                      /* how much a luma counts as a light source */
    uint8_t keep[256u * 256u];               /* [cr][cb]: how much of the colour stays */
    uint32_t keep_made, keep_for, keep_next;
} PfxWork;

/* with a ring: rows before `end` are in it now */
static inline void pfx_have(PfxWork *k, uint32_t end) { k->im.end = end; }
/* 0 when the picture or the settings leave nothing to do */
/* The table of the colour that stays, `rows` of its 256 rows at a time: again while the answer is 1. pfx_begin makes what
 * is missing at once, which is too long for a module on the camera (see fxh_breathe). */
int pfx_keep(PfxWork *k, uint32_t keep, uint32_t rows);
int pfx_begin(PfxWork *k, const PfxImage *im, const PfxSet *set, uint32_t top);
/* the next `count` rows, in place; rows below them must still hold the camera's picture */
void pfx_rows(PfxWork *k, uint32_t count);
#endif
