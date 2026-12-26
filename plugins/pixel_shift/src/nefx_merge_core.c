#include "nefx_merge_core.h"

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

typedef char nefx_workspace_checked[
    sizeof(nefx_workspace) < NEFX_WORKSPACE_LIMIT_BYTES ? 1 : -1];

static int allowed_count(uint32_t n)
{
    return n == 4u || n == 8u || n == 16u || n == 32u;
}

/* Color index for each Bayer site (even row first, even column first). */
static const uint8_t color_at[4][4] = {
    {0u, 1u, 1u, 2u}, {1u, 0u, 2u, 1u}, {1u, 2u, 0u, 1u}, {2u, 1u, 1u, 0u}
};

static void count_rgb(const nefx_job *job, uint8_t counts[4][3])
{
    uint32_t frame, site, parity;
    memset(counts, 0, 4u * 3u * sizeof(counts[0][0]));
    for (frame = 0; frame < job->frame_count; ++frame) {
        parity = ((uint32_t)job->shift[frame].dx & 1u) |
                (((uint32_t)job->shift[frame].dy & 1u) << 1);
        for (site = 0; site < 4u; ++site)
            ++counts[site][color_at[job->cfa][site ^ parity]];
    }
}

static nefx_status plan(const nefx_job *job, nefx_output *output,
                        uint8_t counts[4][3])
{
    uint32_t i, x, y, bytes_per_pixel;
    int64_t left = 0, top = 0, right, bottom;
    int64_t dx, dy;
    uint64_t pixels;
    nefx_output o;

    if (job == NULL || output == NULL || job->width == 0u || job->height == 0u)
        return NEFX_INVALID_ARGUMENT;
    if (!allowed_count(job->frame_count) ||
        (job->sample_bits != 14u && job->sample_bits != 16u) ||
        (job->layout != NEFX_LAYOUT_BAYER && job->layout != NEFX_LAYOUT_RGB) ||
        (job->cfa != NEFX_RGGB && job->cfa != NEFX_GRBG &&
         job->cfa != NEFX_GBRG && job->cfa != NEFX_BGGR))
        return NEFX_UNSUPPORTED_FORMAT;
    if (job->shift[0].dx != 0 || job->shift[0].dy != 0)
        return NEFX_UNSUPPORTED_SHIFT;

    right = (int64_t)job->width;
    bottom = (int64_t)job->height;
    for (i = 0; i < job->frame_count; ++i) {
        dx = job->shift[i].dx;
        dy = job->shift[i].dy;
        if (job->layout == NEFX_LAYOUT_BAYER && (dx % 2 != 0 || dy % 2 != 0))
            return NEFX_UNSUPPORTED_SHIFT;
        if (-dx > left)
            left = -dx;
        if (-dy > top)
            top = -dy;
        if ((int64_t)job->width - dx < right)
            right = (int64_t)job->width - dx;
        if ((int64_t)job->height - dy < bottom)
            bottom = (int64_t)job->height - dy;
    }
    if (left >= right || top >= bottom)
        return NEFX_NO_COMMON_AREA;

    o.ref_x = (uint32_t)left;
    o.ref_y = (uint32_t)top;
    o.width = (uint32_t)(right - left);
    o.height = (uint32_t)(bottom - top);
    o.sample_bits = job->sample_bits;
    o.cfa = job->cfa; /* In Bayer mode left and top are even. */
    o.layout = job->layout;
    o.channels = o.layout == NEFX_LAYOUT_RGB ? 3u : 1u;
    bytes_per_pixel = 2u * o.channels;
    pixels = (uint64_t)o.width * o.height;
    if (pixels > UINT64_MAX / bytes_per_pixel)
        return NEFX_SIZE_OVERFLOW;
    o.byte_count = pixels * bytes_per_pixel;

    if (o.layout == NEFX_LAYOUT_RGB) {
        count_rgb(job, counts);
        /* A crop dimension of 1 contains only its origin's parity. */
        for (y = 0; y < 2u && y < o.height; ++y) {
            for (x = 0; x < 2u && x < o.width; ++x) {
                i = ((o.ref_x + x) & 1u) | (((o.ref_y + y) & 1u) << 1);
                if (counts[i][0] == 0u || counts[i][1] == 0u || counts[i][2] == 0u)
                    return NEFX_INCOMPLETE_COLOR;
            }
        }
    }
    *output = o;
    return NEFX_OK;
}

nefx_status nefx_merge_plan(const nefx_job *job, nefx_output *output)
{
    uint8_t counts[4][3];
    return plan(job, output, counts);
}

static int requested_cancel(const nefx_observer *observer)
{
    return observer != NULL && observer->cancelled != NULL &&
           observer->cancelled(observer->ctx) != 0;
}

static void progress(const nefx_observer *observer, nefx_progress_phase phase,
                     uint64_t staged, uint64_t total)
{
    if (observer != NULL && observer->progress != NULL)
        observer->progress(observer->ctx, phase, staged, total);
}

nefx_status nefx_merge_run(const nefx_job *job, const nefx_source *source,
                          const nefx_sink *sink, const nefx_observer *observer,
                          nefx_workspace *workspace)
{
    nefx_output o;
    nefx_status status;
    uint32_t row, x, n, frame, j, value, src_x, src_y, count, max_sample;
    uint32_t channel, source_site, output_site, divisor, byte_index;
    uint8_t counts[4][3];
    uint64_t staged = 0, total;

    if (source == NULL || source->read_span == NULL || sink == NULL ||
        sink->begin == NULL || sink->stage == NULL || sink->commit == NULL ||
        sink->abort == NULL || workspace == NULL)
        return NEFX_INVALID_ARGUMENT;

    status = plan(job, &o, counts);
    if (status != NEFX_OK)
        return status;
    if (requested_cancel(observer))
        return NEFX_CANCELLED;

    count = job->frame_count;
    max_sample = job->sample_bits == 14u ? UINT32_C(16383) : UINT32_C(65535);
    total = (uint64_t)o.width * o.height;
    if (sink->begin(sink->ctx, &o) != 0) {
        status = NEFX_BEGIN_FAILED;
        goto abort;
    }
    progress(observer, NEFX_PROGRESS_STAGING, staged, total);

    for (row = 0; row < o.height; ++row) {
        for (x = 0; x < o.width; x += n) {
            n = o.width - x;
            if (n > NEFX_SPAN_SAMPLES)
                n = NEFX_SPAN_SAMPLES;
            for (channel = 0; channel < o.channels; ++channel)
                memset(workspace->sum[channel], 0, (size_t)n * sizeof(uint32_t));
            for (frame = 0; frame < count; ++frame) {
                if (requested_cancel(observer)) {
                    status = NEFX_CANCELLED;
                    goto abort;
                }
                src_x = (uint32_t)((int64_t)o.ref_x + x + job->shift[frame].dx);
                src_y = (uint32_t)((int64_t)o.ref_y + row + job->shift[frame].dy);
                if (source->read_span(source->ctx, frame, src_y, src_x, n,
                                      workspace->bytes) != 0) {
                    status = NEFX_READ_FAILED;
                    goto abort;
                }
                source_site = (src_x & 1u) | ((src_y & 1u) << 1);
                for (j = 0; j < n; ++j) {
                    value = (uint32_t)workspace->bytes[2u*j] |
                            ((uint32_t)workspace->bytes[2u*j+1u] << 8);
                    if (value > max_sample) {
                        status = NEFX_SAMPLE_OUT_OF_RANGE;
                        goto abort;
                    }
                    channel = o.channels == 3u
                        ? color_at[o.cfa][source_site ^ (j & 1u)] : 0u;
                    workspace->sum[channel][j] += value;
                }
            }
            output_site = ((o.ref_x + x) & 1u) | (((o.ref_y + row) & 1u) << 1);
            byte_index = 0u;
            for (j = 0; j < n; ++j) {
                for (channel = 0; channel < o.channels; ++channel) {
                    divisor = o.channels == 3u
                        ? counts[output_site ^ (j & 1u)][channel] : count;
                    /* Worst numerator: 32*65535 + 16 = 2097136. */
                    value = (workspace->sum[channel][j] + divisor/2u) / divisor;
                    workspace->bytes[byte_index++] = (uint8_t)(value & UINT32_C(255));
                    workspace->bytes[byte_index++] = (uint8_t)(value >> 8);
                }
            }
            if (requested_cancel(observer)) {
                status = NEFX_CANCELLED;
                goto abort;
            }
            if (sink->stage(sink->ctx, row, x, n, workspace->bytes) != 0) {
                status = NEFX_STAGE_FAILED;
                goto abort;
            }
            staged += n;
            progress(observer, NEFX_PROGRESS_STAGING, staged, total);
        }
    }

    if (requested_cancel(observer)) {
        status = NEFX_CANCELLED;
        goto abort;
    }
    if (sink->commit(sink->ctx) != 0) {
        status = NEFX_COMMIT_FAILED;
        goto abort;
    }
    progress(observer, NEFX_PROGRESS_COMMITTED, staged, total);
    return NEFX_OK;

abort:
    sink->abort(sink->ctx);
    return status;
}
