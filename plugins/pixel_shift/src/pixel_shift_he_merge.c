#include "pixel_shift_he.h"

typedef struct {
    const pxs_he_input *input;
    const nefx_observer *observer;
    int state[NEFX_MAX_FRAMES];
    uint8_t chunk[PXS_NEF_CHUNK];
    int cancelled;
} HeGroup;

static int cancelled(HeGroup *g)
{
    const nefx_observer *o = g->observer;
    if (o && o->cancelled && o->cancelled(o->ctx)) g->cancelled = 1;
    return g->cancelled;
}

/* Raster order permits multiple spans from a row but never a rewind. */
static int advance(HeGroup *g, uint32_t index, uint32_t target)
{
    pxs_he_workspace *w = &g->input->streams[index];
    int *rc = &g->state[index];
    while (*rc == PXS_HE_MORE || *rc == PXS_HE_ROW) {
        if (cancelled(g)) return -1;
        if (*rc == PXS_HE_ROW) {
            if (w->row >= target) return w->row == target ? 0 : -1;
            *rc = pxs_he_advance(w);
        } else {
            if (g->input->read(g->input->ctx, index, w->offset, g->chunk, w->bytes)) return -1;
            *rc = pxs_he_feed(w, g->chunk, w->bytes);
        }
    }
    return *rc == PXS_HE_DONE && target == PXS_HE_HEIGHT ? 0 : -1;
}

static int read_span(void *ctx, uint32_t index, uint32_t y, uint32_t x,
                     uint32_t count, uint8_t *dst)
{
    HeGroup *g = ctx;
    if (x >= PXS_HE_WIDTH || count > PXS_HE_WIDTH - x || y >= PXS_HE_HEIGHT ||
        advance(g, index, y)) return -1;
    const uint16_t *row = &g->input->streams[index].samples[x];
    for (uint32_t i = 0; i < count; ++i) {
        dst[2u*i] = (uint8_t)row[i];
        dst[2u*i + 1u] = (uint8_t)(row[i] >> 8);
    }
    return 0;
}

static int finish(void *ctx)
{
    HeGroup *g = ctx;
    for (uint32_t i = 0; i < g->input->count; ++i)
        if (advance(g, i, PXS_HE_HEIGHT)) return -1;
    return 0;
}

nefx_status pxs_he_merge(const nefx_job *job, const pxs_he_input *input,
                         const nefx_sink *sink, const nefx_observer *observer,
                         nefx_workspace *workspace)
{
    nefx_output output;
    nefx_status status = nefx_merge_plan(job, &output);
    if (status != NEFX_OK) return status;
    if (!input || !input->sizes || !input->read || !input->streams || !workspace ||
        input->count != job->frame_count || !sink || !sink->begin || !sink->stage ||
        !sink->commit || !sink->abort) return NEFX_INVALID_ARGUMENT;
    if (job->width != PXS_HE_WIDTH || job->height != PXS_HE_HEIGHT ||
        job->sample_bits != 14u || job->cfa != NEFX_RGGB ||
        job->layout != (input->count < 16u ? NEFX_LAYOUT_RGB : NEFX_LAYOUT_RGB_2X))
        return NEFX_UNSUPPORTED_FORMAT;

    HeGroup g = {.input = input, .observer = observer};
    pxs_nef_burst set = {0};
    for (uint32_t i = 0; i < input->count; ++i) {
        pxs_nef_probe p;
        int rc = pxs_nef_start(&p, input->sizes[i]);
        while (rc == PXS_NEF_MORE) {
            if (cancelled(&g)) return NEFX_CANCELLED;
            if (input->read(input->ctx, i, p.offset, g.chunk, p.bytes)) return NEFX_READ_FAILED;
            rc = pxs_nef_feed(&p, g.chunk, p.bytes);
        }
        if (rc != PXS_NEF_READY || pxs_nef_add(&set, &p.frame, input->count) !=
            (i + 1u == input->count ? PXS_NEF_READY : PXS_NEF_MORE)) return NEFX_UNSUPPORTED_FORMAT;
        g.state[i] = pxs_he_start(&input->streams[i], &p.frame);
        if (g.state[i] != PXS_HE_MORE) return NEFX_READ_FAILED;
    }
    const nefx_source src = {&g, read_span, finish};
    status = nefx_merge_run(job, &src, sink, observer, workspace);
    return g.cancelled ? NEFX_CANCELLED : status;
}
