/* Shared frame for the portable modules that work on the camera's finished pictures (service "camera.photo.finish",
 * see port_photo_finish.h).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The Port owns the hook in the photo pipeline and hands a picture to each registered module in a fixed order. This
 * file does what is the same in each of them: menu rows, saved settings, registering only while something is switched
 * on, taking pictures, copying their rows, the status row, and a log of the last pictures. */
#ifndef FXPHOTO_H
#define FXPHOTO_H
#include "fxhost.h"
#include "port_photo_finish.h"

#define FXP_ROWS 3u                      /* rows with a choice; the row after them is the status */

typedef struct {
    const char *version;                 /* first line of the log */
    const char *cfg;                     /* file name in A:\FENESTRA\ for the digits; 0 with load and save */
    uint32_t rows, order;                /* 1..FXP_ROWS; FX_PHOTO_ORDER_... */
    uint8_t *window; uint32_t window_bytes;      /* memory for rows of the picture; every picture overwrites it */
    uint32_t band;                           /* most rows fxp_next gives at a time, 0: as many as fit. The work on one band is one
                                                run of the module; the Core stops it after 100 ms, and the camera is slow */
    uint32_t (*count)(uint32_t row);     /* how many choices, at most 10 when saved as digits */
    const char *(*label)(uint32_t row);
    const char *(*choice)(uint32_t row, uint32_t value);
    int (*on)(void);                     /* 1 when the settings ask for work on pictures */
    int (*apply)(void);                  /* make the settings ready; 0: no memory. No picture comes meanwhile: the camera
                                          * waits for a short time. Call fxp_pause() first when it takes longer */
    /* the picture, on the module's own task; 1 when it was changed. `note` goes to the log */
    uint32_t (*work)(const FxPhotoPicture *picture, uint32_t note[2]);
    const char *(*trouble)(void);        /* a status text that comes before all others, or 0; may be 0 */
    void (*load)(void), (*save)(void);   /* instead of the digits; both or none */
    void (*pressed)(uint32_t row);       /* after a row's value changed, before apply; may be 0 */
} FxpModule;

extern uint32_t fxp_set[FXP_ROWS];       /* the values of the rows */
extern uint32_t fxp_swap;                /* 1: the picture's chroma pairs are Cr Cb (a 'C' in the settings file) */

void fxp_main(const FxpModule *module);  /* the module's body: returns when the module stops */
void fxp_pause(void);                    /* in apply(): photos pass untouched until apply() has returned */
uint32_t fxp_seen(void);                 /* pictures taken so far */
FxResult fxp_log(uint32_t on);           /* "camera.photo.log"; FX_CAPABILITY when the Port does not have it */

/* ---- in work() ---- */
typedef struct { uint8_t *y, *c; uint32_t stride, first, rows; } FxpBand;
/* Goes through the picture from top to bottom in bands of at most 32 rows: writes the band before back and reads the
 * next one. Start with a zeroed band. 0 after the last band, or when the camera no longer waits. */
int fxp_next(FxpBand *band);
/* Single rows for a module that needs more than a band. 0 when the camera no longer waits; every later call is 0 too. */
int fxp_read(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c, uint32_t stride);
int fxp_write(uint32_t first, uint32_t rows, const uint8_t *y, const uint8_t *c, uint32_t stride);
#endif
