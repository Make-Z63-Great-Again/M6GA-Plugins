/* Four double-width or eight single-width output lines per band. The Port exchanges opaque decoder histories
 * and bounded I/O windows only. All NEF processing stays in the WLM. */
#include "pixel_shift_run.h"
#include "pixel_shift_he.h"
#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif
#include "pixel_shift_dng.h"

enum { LINES = 4u, MAX_WIDTH = 2u * PXS_HE_WIDTH, BLOCK_MAX = PXS_HE_MAX_BODY + 18u };
typedef struct {
    uint16_t carry[3][PXS_HE_WIDTH];
    pxs_he_state he;
} Stream;
/* At each four-row boundary only the newly decoded cell pair is live.
 * Keep it in cell[0..1] while suspended. Never transfer input or pointers. */
#define HISTORY_BYTES ((uint32_t)offsetof(Stream, he.cell[2]))
_Static_assert(HISTORY_BYTES <= FX_Z63_PIXEL_SHIFT_HISTORY, "HE history capacity");
_Static_assert(3u * BLOCK_MAX + PXS_HE_HEADER_BYTES <= FX_Z63_PIXEL_SHIFT_WINDOW, "first band");
_Static_assert(2u * LINES * MAX_WIDTH * 3u * sizeof(uint16_t) >=
               6u * MAX_WIDTH * 2u, "band buffer capacity");

typedef struct {
    uint32_t index, strip, length, next, rows;
} Input;
static struct {
    Input source[NEFX_MAX_FRAMES];
    nefx_job job;
    nefx_output image;
    uint32_t number, scale, row, rows, frame, wanted, op;
    uint32_t window, staged, length, sent, chunk;
    Stream stream;
    uint8_t data[3u * BLOCK_MAX + PXS_HE_HEADER_BYTES];
    uint16_t rgb[LINES * MAX_WIDTH * 3u];
} run;

static int source_valid(const Input *src)
{
    if (!src || !src->length || src->index >= FX_Z63_PIXEL_SHIFT_MAX_FRAMES ||
        src->strip > UINT32_MAX - src->length)
        return 0;
    const uint32_t end = src->strip + src->length;
    return src->next >= src->strip && src->next <= end &&
           src->rows <= PXS_HE_HEIGHT;
}

void pxs_run_frame(uint32_t index, const pxs_nef_frame *f)
{
    if (f && f->ordinal && f->ordinal <= NEFX_MAX_FRAMES)
        run.source[f->ordinal - 1u] = (Input){index, f->strip, f->length, f->strip, 0u};
}

FxResult pxs_run_begin(const pxs_nef_burst *burst)
{
    if (!pxs_nef_job(burst, &run.job) || nefx_merge_plan(&run.job, &run.image) != NEFX_OK ||
        run.image.width > MAX_WIDTH || run.image.byte_count > UINT32_MAX - PXS_DNG_HEADER ||
        !pxs_dng_header((uint8_t *)run.rgb, &run.image, &burst->first)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < run.job.frame_count; ++i)
        if (!source_valid(&run.source[i])) return FX_INTEGRITY;
    run.number = burst->first.shutter - burst->first.ordinal + 1u;
    run.scale = run.image.layout == NEFX_LAYOUT_RGB_2X ? 2u : 1u;
    run.frame = run.row = run.rows = run.staged = run.sent = 0u;
    run.length = PXS_DNG_HEADER;
    run.op = FX_Z63_PIXEL_SHIFT_RUN;
    return FX_OK;
}

static FxResult next_band(void)
{
    run.row += run.rows;
    if (run.row == run.image.height) {
        run.op = FX_Z63_PIXEL_SHIFT_COMMIT;
        return FX_OK;
    }
    run.rows = run.image.height - run.row;
    /* The first band also reads the header and a lookahead precinct. */
    const uint32_t limit = run.row && run.scale == 1u ? 2u * LINES : LINES;
    if (run.rows > limit) run.rows = limit;
    if (!run.rows || run.rows > 2u * LINES ||
        run.image.width > UINT32_MAX / (6u * run.rows)) return FX_BOUNDS;
    run.frame = run.sent = 0u;
    run.length = 6u * run.image.width * run.rows;
    if (run.length > sizeof(run.rgb) || run.length % (3u * sizeof(uint16_t)))
        return FX_BOUNDS;
    memset(run.rgb, 0, run.length);
    run.op = FX_Z63_PIXEL_SHIFT_SLICE;
    return FX_OK;
}

static void add_row(const uint16_t *samples, uint32_t y)
{
    uint32_t line = y * run.scale - (uint32_t)run.job.shift[run.frame].dy - run.image.ref_y - run.row;
    if (line >= run.rows) return;
    uint16_t *dst = run.rgb + 3u * line * run.image.width;
    uint32_t xout = 0u - (uint32_t)run.job.shift[run.frame].dx - run.image.ref_x;
    /* Complete RGGB cycles supply at most four greens per site, so the
     * maximum accumulated value is 4 * 16383, even for a 32-frame set. */
    for (uint32_t x = 0; x < PXS_HE_WIDTH; ++x, xout += run.scale) {
        if (xout < run.image.width) {
            uint32_t at = 3u * xout + (x & 1u) + (y & 1u);
            dst[at] = (uint16_t)(dst[at] + samples[x]);
        }
    }
}

static FxResult finish_band(void)
{
    const uint32_t repeats = run.job.frame_count / (4u * run.scale * run.scale);
    if (!repeats || run.length > sizeof(run.rgb) ||
        run.length % (3u * sizeof(uint16_t))) return FX_BOUNDS;
    for (uint32_t i = 0; i < run.length / 2u; i += 3u) {
        uint16_t *rgb = run.rgb + i;
        rgb[0] = (uint16_t)((rgb[0] + repeats / 2u) / repeats);
        rgb[1] = (uint16_t)((rgb[1] + repeats) / (2u * repeats));
        rgb[2] = (uint16_t)((rgb[2] + repeats / 2u) / repeats);
    }
    run.op = FX_Z63_PIXEL_SHIFT_STAGE;
    return FX_OK;
}

static uint32_t input_window(Input *src)
{
    if (!source_valid(src) || run.row > run.image.height ||
        run.rows > run.image.height - run.row ||
        run.image.ref_y > UINT32_MAX - run.row ||
        run.image.ref_y + run.row > UINT32_MAX - run.rows)
        return 0u;
    uint32_t end = run.image.ref_y + run.row + run.rows;
    uint32_t shift = (uint32_t)-run.job.shift[run.frame].dy;
    /* Decode whole precincts, including the unused edge at EOF. */
    if (end < shift) return 0u;
    uint32_t target = (end - shift + run.scale - 1u) / run.scale;
    if (target > UINT32_MAX - 3u) return 0u;
    run.wanted = (target + 3u) & ~3u;
    if (run.row + run.rows == run.image.height) run.wanted = PXS_HE_HEIGHT;
    if (run.wanted < src->rows || run.wanted > PXS_HE_HEIGHT) return 0u;
    uint32_t blocks = (run.wanted - src->rows) / 4u;
    uint32_t n = blocks * BLOCK_MAX + (src->rows ? 0u : BLOCK_MAX + PXS_HE_HEADER_BYTES);
    uint32_t left = src->strip + src->length - src->next;
    return left < n ? left : n;
}

/* Only the last three rows survive a band. Consume them before reuse. */
static uint16_t *carry(uint32_t row)
{
    return run.stream.carry[row % 3u];
}

static FxResult decode_slice(Input *src)
{
    pxs_he_state *h = &run.stream.he;
    int rc;
    if (!src->rows) {
        pxs_nef_frame f = {.width = PXS_HE_WIDTH, .height = PXS_HE_HEIGHT,
                           .strip = src->strip, .length = src->length};
        rc = pxs_he_begin(h, &f);
    } else {
        if (h->row != src->rows - (src->rows < PXS_HE_HEIGHT ? 1u : 0u) ||
            h->offset != src->next || h->end != src->strip + src->length)
            return FX_INTEGRITY;
        if (src->rows & 4u) memcpy(h->cell + 2, h->cell, 2u * sizeof(h->cell[0]));
        for (uint32_t y = src->rows - 3u; y < src->rows; ++y) add_row(carry(y), y);
        if (src->rows == run.wanted) return FX_OK;
        rc = pxs_he_next(h, carry(src->rows));
    }
    uint32_t used = 0;
    for (;;) {
        if (rc == PXS_HE_MORE) {
            if (h->offset != src->next + used || !h->need || h->need > run.window - used)
                return FX_INTEGRITY;
            uint32_t n = h->need;
            rc = pxs_he_block(h, run.data + used, n, carry(src->rows));
            used += n;
        } else if (rc == PXS_HE_ROW) {
            if (h->row != src->rows || h->row >= run.wanted) return FX_INTEGRITY;
            add_row(carry(src->rows), h->row);
            ++src->rows;
            if (src->rows == run.wanted) break;
            rc = pxs_he_next(h, carry(src->rows));
        } else return FX_INTEGRITY;
    }
    src->next += used;
    if (src->rows == PXS_HE_HEIGHT) {
        if (src->next != src->strip + src->length ||
            pxs_he_next(h, carry(src->rows)) != PXS_HE_DONE) return FX_INTEGRITY;
    } else if (src->rows & 4u) memcpy(h->cell, h->cell + 2, 2u * sizeof(h->cell[0]));
    return FX_OK;
}

FxResult pxs_run_send(FxSdkClient *client, const FxServiceModule *api, uint64_t binding)
{
    switch (run.op) {
    case FX_Z63_PIXEL_SHIFT_RUN: {
        const FxZ63PixelShiftRun q = {run.job.frame_count, run.number, HISTORY_BYTES,
                                      PXS_DNG_HEADER + (uint32_t)run.image.byte_count};
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, run.op, 0, &q, sizeof(q));
    }
    case FX_Z63_PIXEL_SHIFT_SLICE: {
        if (run.frame >= run.job.frame_count) return FX_INTEGRITY;
        Input *src = &run.source[run.frame];
        run.window = input_window(src);
        if (!run.window || run.window > sizeof(run.data))
            return FX_BOUNDS;
        const FxZ63PixelShiftSlice q = {(uintptr_t)&run.stream, (uintptr_t)run.data,
                                        src->index, src->next, run.window, 0u};
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, run.op, 0, &q, sizeof(q));
    }
    case FX_Z63_PIXEL_SHIFT_STAGE: {
        run.chunk = run.length - run.sent;
        if (run.chunk > FX_Z63_PIXEL_SHIFT_WINDOW) run.chunk = FX_Z63_PIXEL_SHIFT_WINDOW;
        const FxZ63PixelShiftStage q = {(uintptr_t)run.rgb + run.sent, run.staged, run.chunk};
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, run.op, 0, &q, sizeof(q));
    }
    case FX_Z63_PIXEL_SHIFT_COMMIT:
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, run.op, 0, NULL, 0);
    default: return FX_STATE;
    }
}

FxResult pxs_run_take(const FxServiceReply *reply, uint32_t *percent, int *done)
{
    if (!reply || !percent || !done) return FX_ARGUMENT;
    *done = 0;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes) return FX_INTEGRITY;
    switch (run.op) {
    case FX_Z63_PIXEL_SHIFT_RUN:
        if (reply->value[0] != FX_Z63_PIXEL_SHIFT_IO) return FX_CAPABILITY;
        run.op = FX_Z63_PIXEL_SHIFT_STAGE;
        break;
    case FX_Z63_PIXEL_SHIFT_SLICE:
        if (run.frame >= run.job.frame_count ||
            !source_valid(&run.source[run.frame]) ||
            reply->value[0] != run.window || decode_slice(&run.source[run.frame]) != FX_OK)
            return FX_INTEGRITY;
        if (++run.frame == run.job.frame_count && finish_band() != FX_OK)
            return FX_BOUNDS;
        break;
    case FX_Z63_PIXEL_SHIFT_STAGE:
        if (reply->value[0] != run.chunk) return FX_IO;
        run.sent += run.chunk;
        run.staged += run.chunk;
        if (run.sent == run.length && next_band() != FX_OK)
            return FX_BOUNDS;
        break;
    case FX_Z63_PIXEL_SHIFT_COMMIT:
        if (reply->value[0] != run.staged) return FX_INTEGRITY;
        *done = 1;
        break;
    default: return FX_STATE;
    }
    *percent = *done ? 100u : run.row * 99u / run.image.height;
    return FX_OK;
}
