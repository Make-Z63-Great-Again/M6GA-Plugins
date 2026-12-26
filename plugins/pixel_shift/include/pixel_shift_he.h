#ifndef PIXEL_SHIFT_HE_H
#define PIXEL_SHIFT_HE_H

#include "pixel_shift_nef.h"
#include "nefx_merge_core.h"

#define PXS_HE_HEADER_BYTES 149u
#define PXS_HE_WIDTH 6064u
#define PXS_HE_HEIGHT 4040u
#define PXS_HE_CELLS (PXS_HE_WIDTH / 2u)

enum { PXS_HE_INVALID = -1, PXS_HE_MORE, PXS_HE_ROW, PXS_HE_DONE };

/* Caller owns one workspace per stream, outside the task stack. Only read
 * offset/bytes on MORE and row/samples on ROW. No input pointer is retained. */
typedef struct {
    uint32_t offset, bytes, row;
    union {
        uint16_t samples[PXS_HE_WIDTH];
        uint8_t input[16384]; /* Verified precincts use at most 15148 bytes plus EOC. */
    };
    uint32_t end, phase, used, need, precinct;
    uint8_t qp, rp, gcli[7][760], empty[7];
    int32_t cell[4][4][PXS_HE_CELLS];
    int32_t y0[PXS_HE_CELLS], green0[PXS_HE_CELLS], green1[PXS_HE_CELLS];
} pxs_he_workspace;

/* Check the coding parameters without reserving a decoder workspace. */
int pxs_he_header_valid(const uint8_t *data, uint32_t bytes, uint32_t length);

/* Start from a PXS_NEF_READY frame. Supply exactly [offset, offset + bytes)
 * (absolute NEF offsets, at most PXS_NEF_CHUNK) until a row is ready.
 * Consume samples at zero-based row (uncropped right-aligned 14-bit RGGB)
 * before advance. Only DONE certifies a full frame. Discard on INVALID. */
int pxs_he_start(pxs_he_workspace *w, const pxs_nef_frame *frame);
int pxs_he_feed(pxs_he_workspace *w, const uint8_t *data, uint32_t bytes);
int pxs_he_advance(pxs_he_workspace *w);

/* Keep each file immutable from preflight through commit. The callback
 * returns zero only for an exact read. The caller supplies measured shifts
 * in input order, and one workspace per frame for the duration of this job. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint32_t index, uint32_t offset, uint8_t *dst, uint32_t bytes);
    const uint64_t *sizes;
    pxs_he_workspace *streams;
    uint32_t count;
} pxs_he_input;

nefx_status pxs_he_merge(const nefx_job *job, const pxs_he_input *input,
                         const nefx_sink *sink, const nefx_observer *observer,
                         nefx_workspace *workspace);
#endif
