#include "pixel_shift_file.h"

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static int ops_valid(const FxPixelNefxFileOps *ops)
{
    return ops && ops->open_write && ops->write && ops->close &&
           ops->exists && ops->rename_path && ops->remove_path;
}

static void policy_state(const FxPixelNefxFileSink *sink,
                         pxs_sink_state *state)
{
    state->state = sink->state;
    state->channels = sink->channels;
    state->fd_valid = sink->fd >= 0 ? 1u : 0u;
    state->payload_bytes = sink->payload_bytes;
    state->written = sink->written;
}

int fx_pixel_nefx_file_sink_prepare(FxPixelNefxFileSink *sink,
                                    const FxPixelNefxFileOps *ops,
                                    const char *final_path,
                                    uint32_t frame_count)
{
    if (!sink || !ops_valid(ops) || !final_path)
        return 0;
    memset(sink, 0, sizeof(*sink));
    sink->fd = -1;
    if (!pxs_sink_prepare_paths(final_path, frame_count, sink->final_path,
                                (uint32_t)sizeof(sink->final_path),
                                sink->temp_path,
                                (uint32_t)sizeof(sink->temp_path)))
        return 0;
    sink->frame_count = frame_count;
    sink->ops = ops;
    return 1;
}

static int sink_begin(void *ctx, const nefx_output *output)
{
    FxPixelNefxFileSink *sink = (FxPixelNefxFileSink *)ctx;
    if (!sink || !ops_valid(sink->ops) || !output ||
        !pxs_sink_can_begin(1, 1, sink->state))
        return -1;
    pxs_nefx_metadata metadata;
    metadata.width = output->width;
    metadata.height = output->height;
    metadata.frame_count = sink->frame_count;
    metadata.sample_bits = output->sample_bits;
    metadata.channels = output->channels;
    metadata.ref_x = output->ref_x;
    metadata.ref_y = output->ref_y;
    metadata.cfa = (uint32_t)output->cfa;
    metadata.layout = (uint32_t)output->layout;
    metadata.byte_count = output->byte_count;
    uint8_t header[PXS_NEFX_HEADER_BYTES];
    /* Never truncate or later abort someone else's staging file. */
    if (!pxs_nefx_header_encode(&metadata, header) ||
        sink->ops->exists(sink->ops->ctx, sink->temp_path) != 0)
        return -1;
    int fd = sink->ops->open_write(sink->ops->ctx, sink->temp_path);
    if (fd < 0)
        return -1;
    if (sink->ops->write(sink->ops->ctx, fd, header,
                         (uint32_t)sizeof(header)) != 0) {
        (void)sink->ops->close(sink->ops->ctx, fd);
        (void)sink->ops->remove_path(sink->ops->ctx, sink->temp_path);
        return -1;
    }
    sink->fd = fd;
    sink->state = 1u;
    sink->channels = output->channels;
    sink->payload_bytes = output->byte_count;
    sink->written = 0u;
    return 0;
}

static int sink_stage(void *ctx, uint32_t row, uint32_t x, uint32_t pixels,
                      const uint8_t *bytes)
{
    (void)row;
    (void)x;
    FxPixelNefxFileSink *sink = (FxPixelNefxFileSink *)ctx;
    if (!sink || !ops_valid(sink->ops))
        return -1;
    pxs_sink_state state;
    policy_state(sink, &state);
    uint32_t length = 0u;
    if (!pxs_sink_stage_length(&state, 1, bytes != 0, pixels, &length) ||
        sink->ops->write(sink->ops->ctx, sink->fd, bytes, length) != 0)
        return -1;
    sink->written += length;
    return 0;
}

static int sink_commit(void *ctx)
{
    FxPixelNefxFileSink *sink = (FxPixelNefxFileSink *)ctx;
    if (!sink || !ops_valid(sink->ops))
        return -1;
    pxs_sink_state state;
    policy_state(sink, &state);
    if (!pxs_sink_can_commit(&state, 1,
                             sink->ops->exists(sink->ops->ctx,
                                               sink->final_path)))
        return -1;
    int fd = sink->fd;
    sink->fd = -1;
    if (sink->ops->close(sink->ops->ctx, fd) != 0)
        return -1;
    if (sink->ops->rename_path(sink->ops->ctx, sink->temp_path,
                               sink->final_path) != 0)
        return -1;
    sink->state = 0u;
    return 0;
}

static void sink_abort(void *ctx)
{
    FxPixelNefxFileSink *sink = (FxPixelNefxFileSink *)ctx;
    if (!sink || !sink->ops)
        return;
    if (sink->fd >= 0) {
        (void)sink->ops->close(sink->ops->ctx, sink->fd);
        sink->fd = -1;
    }
    if (pxs_sink_abort_removes_temp(sink->state))
        (void)sink->ops->remove_path(sink->ops->ctx, sink->temp_path);
    sink->state = 0u;
}

void fx_pixel_nefx_file_sink_bind(FxPixelNefxFileSink *sink, nefx_sink *out)
{
    if (!out)
        return;
    out->ctx = sink;
    out->begin = sink_begin;
    out->stage = sink_stage;
    out->commit = sink_commit;
    out->abort = sink_abort;
}
