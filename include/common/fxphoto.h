/* Shared frame for the modules that work on the camera's finished pictures (Port service "z63.photo.finish").
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The Port owns the one hook in the photo pipeline and calls every registered module in a fixed order, so the
 * modules hold no firmware address for it and cannot get in each other's way. This file does the rest that is
 * the same in each of them: menu rows, saved settings, registering only while something is switched on, the
 * status row, and a log of the last pictures. */
#ifndef FXPHOTO_H
#define FXPHOTO_H
#include "fxhost.h"

#define FXP_ROWS 3u                      /* rows with a choice; the row after them is the status */

typedef struct {
    const char *version;                 /* first line of the log */
    const char *cfg;                     /* file name in A:\FENESTRA\ for the digits; 0 with load and save */
    uint32_t rows, order;                /* 1..FXP_ROWS; FX_Z63_PHOTO_ORDER_... */
    uint32_t (*count)(uint32_t row);     /* how many choices, at most 10 when saved as digits */
    const char *(*label)(uint32_t row);
    const char *(*choice)(uint32_t row, uint32_t value);
    int (*on)(void);                     /* 1 when the settings ask for work on pictures */
    int (*apply)(void);                  /* make the settings ready; 0: no memory; on the module's own task */
    /* the picture, on the camera's photo task, never two at once; 1 when it was changed. `note` goes to the log */
    uint32_t (*work)(const FxZ63Photo *photo, uint32_t note[2]);
    const char *(*trouble)(void);        /* a status text that comes before all others, or 0; may be 0 */
    void (*load)(void), (*save)(void);   /* instead of the digits; both or none */
    void (*pressed)(uint32_t row);       /* after a row's value changed, before apply; may be 0 */
    void (*started)(void);               /* once, settings loaded and registered; may be 0 */
} FxpModule;

extern uint32_t fxp_set[FXP_ROWS];       /* the values of the rows */
extern uint32_t fxp_swap;                /* 1: the picture's chroma pairs are Cr Cb (a 'C' in the settings file) */

/* names for the FxhConfig of a photo module */
#define FXP_EXTRA_NAMES "?z63.photo.finish", "?z63.photo.log"
#define FXP_EXTRA_OUT &fxp_finish, &fxp_log
extern uintptr_t fxp_finish, fxp_log;

void fxp_main(const FxpModule *module);  /* the module's body: returns when the module stops */
int fxp_busy(void);                      /* 1 while a picture is inside work() */
void fxp_wait(void);                     /* until none is */
void fxp_breathe(uint32_t row);          /* in work(), once per 32 rows: lets the other tasks of this core run */
uint32_t fxp_done(void);
#endif
