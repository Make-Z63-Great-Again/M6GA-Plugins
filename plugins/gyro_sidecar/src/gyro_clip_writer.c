#include "gyro_clip_writer.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    GW_POLL = 0,
    GW_PATH,
    GW_REMOVE_TEMP,
    GW_OPEN,
    GW_HEADER,
    GW_SAMPLES,
    GW_BATCH,
    GW_CLOSE,
    GW_REMOVE_FINAL,
    GW_RENAME,
    GW_REMOVE_FAILED,
    GW_PUBLISH,
    GW_CLIP_DONE
};

static void reset_clip(GyroClipWriter *w)
{
    w->step = GW_POLL;
    w->need_clip = 0u;
    w->failed = 0u;
    w->file_open = 0u;
    w->rows = 0u;
    w->pending_rows = 0u;
    w->batch_bytes = 0u;
    w->header_length = 0u;
    w->video_path[0] = '\0';
    w->path[0] = '\0';
    w->temp[0] = '\0';
    w->results = gyro_sidecar_clip_results_begin();
}

void gyro_writer_reset(GyroClipWriter *w)
{
    memset(w, 0, sizeof(*w));
    reset_clip(w);
}

int gyro_writer_busy(const GyroClipWriter *w)
{
    return w->step != GW_POLL;
}

static void note_result(GyroClipWriter *w, uint32_t *slot, uint32_t rc)
{
    w->last_error = gyro_sidecar_record_io_result(slot, w->last_error, rc);
}

/* The recording has ended: check what is known about it, then start its file. */
static void begin_clip(GyroClipWriter *w)
{
    w->step = GW_POLL;
    if (!w->need_clip)
        return;
    w->path[0] = '\0';
    if (gyro_sidecar_movie_file(w->video_path))
        (void)gyro_sidecar_derive_path(w->video_path, w->path,
                                       sizeof(w->path));
    gyro_sidecar_stop_plan plan = gyro_sidecar_plan_stop(
        w->path, w->status.ring_count, w->status.start_ticks,
        w->status.tick_hz);
    if (plan.status != GYRO_SIDECAR_STOP_READY) {
        note_result(w, &w->results.open_rc, (uint32_t)FX_STATE);
        w->failed = 1u;
        w->step = GW_PUBLISH;
        return;
    }
    memcpy(w->temp, plan.temp, sizeof(w->temp));
    memcpy(w->header, plan.header, sizeof(w->header));
    w->header_length = plan.header_length;
    w->step = GW_REMOVE_TEMP;
}

static void fill_publish(const GyroClipWriter *w, FxZ63GyroPublish *publish)
{
    memset(publish, 0, sizeof(*publish));
    publish->clips_done = w->clips_done;
    publish->rows = w->rows;
    publish->last_error = w->last_error;
    publish->open_rc = w->results.open_rc;
    publish->write_rc = w->results.write_rc;
    publish->close_rc = w->results.close_rc;
    publish->commit_rc = w->results.commit_rc;
    publish->video_start_events = w->start_events;
    publish->video_end_events = w->end_events;
    publish->path_captured = w->status.path_captured;
    publish->last_movie_state = w->status.movie_state;
    publish->last_live = w->was_live;
    publish->route_installed = w->status.route_installed;
}

int gyro_writer_submit(GyroClipWriter *w, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding)
{
    FxResult result = FX_STATE;
    if (api->time_ms < w->retry_at)
        return 0;
    switch (w->step) {
    case GW_POLL:
        result = fx_sdk_z63_gyro_status_v2(client, api, binding);
        break;
    case GW_PATH:
        result = fx_sdk_z63_gyro_video_path(client, api, binding);
        break;
    case GW_REMOVE_TEMP:
    case GW_REMOVE_FAILED:
        result = fx_sdk_z63_gyro_file_remove(client, api, binding, w->temp);
        break;
    case GW_OPEN:
        result = fx_sdk_z63_gyro_file_open(client, api, binding, w->temp,
                                           0x302u, 0u);
        break;
    case GW_HEADER:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->header, w->header_length);
        break;
    case GW_SAMPLES:
        result = fx_sdk_z63_gyro_samples(client, api, binding,
                                         GYRO_WRITER_READ_SAMPLES);
        break;
    case GW_BATCH:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->batch, w->batch_bytes);
        break;
    case GW_CLOSE:
        result = fx_sdk_z63_gyro_file_close(client, api, binding, w->fd);
        break;
    case GW_REMOVE_FINAL:
        result = fx_sdk_z63_gyro_file_remove(client, api, binding, w->path);
        break;
    case GW_RENAME:
        result = fx_sdk_z63_gyro_file_rename(client, api, binding, w->temp,
                                             w->path);
        break;
    case GW_PUBLISH: {
        FxZ63GyroPublish publish;
        fill_publish(w, &publish);
        result = fx_sdk_z63_gyro_publish(client, api, binding, &publish);
        break;
    }
    case GW_CLIP_DONE:
        result = fx_sdk_z63_gyro_clip_done(client, api, binding);
        break;
    default:
        w->step = GW_POLL;
        return 0;
    }
    return result == FX_OK;
}

static void take_status(GyroClipWriter *w, const FxServiceModule *api,
                        const FxServiceReply *reply)
{
    w->retry_at = api->time_ms + GYRO_WRITER_POLL_MS;
    if (reply->bytes != (uint32_t)sizeof(w->status))
        return;
    memcpy(&w->status, reply->data, sizeof(w->status));
    gyro_sidecar_tick_events events = gyro_sidecar_tick_events_for(
        w->status.movie_state, w->was_live);
    w->was_live = events.live;
    if (events.started) {
        ++w->start_events;
        reset_clip(w);
        w->last_error = 0u;
    }
    if (events.ended) {
        ++w->end_events;
        w->need_clip = 1u;
        w->retry_at = 0u;
    }
    if (w->status.path_sequence != w->path_sequence) {
        w->retry_at = 0u;
        w->step = GW_PATH;
        return;
    }
    begin_clip(w);
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    uint32_t count = reply->bytes / (uint32_t)sizeof(FxZ63GyroSampleWire);
    if (!count) {
        w->step = GW_CLOSE;
        return;
    }
    w->batch_bytes = 0u;
    w->pending_rows = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63GyroSampleWire sample;
        uint64_t relative = 0u;
        memcpy(&sample, reply->data + i * (uint32_t)sizeof(sample),
               sizeof(sample));
        if (!gyro_sidecar_relative_ticks(sample.ticks, w->status.start_ticks,
                                         &relative))
            continue;
        const int16_t axes[6] = {
            sample.v[0], sample.v[1], sample.v[2], 0, 0, 0,
        };
        int line = gyro_sidecar_format_row(
            (char *)w->batch + w->batch_bytes,
            sizeof(w->batch) - w->batch_bytes, relative, axes);
        if (line < 0) {
            note_result(w, &w->results.write_rc, (uint32_t)FX_BOUNDS);
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        w->batch_bytes += (uint32_t)line;
        ++w->pending_rows;
    }
    w->step = w->batch_bytes ? GW_BATCH : GW_SAMPLES;
}

void gyro_writer_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    uint32_t value = (uint32_t)reply->value[0];
    if (reply->result != FX_OK) {
        reset_clip(w);
        w->was_live = 0u;
        w->retry_at = api->time_ms + GYRO_WRITER_RETRY_MS;
        return;
    }
    switch (w->step) {
    case GW_POLL:
        take_status(w, api, reply);
        return;
    case GW_PATH:
        if (reply->bytes == GYRO_SIDECAR_MOVIE_PATH_MAX) {
            memcpy(w->video_path, reply->data, sizeof(w->video_path));
            w->video_path[sizeof(w->video_path) - 1u] = '\0';
        }
        w->path_sequence = value;
        begin_clip(w);
        return;
    case GW_REMOVE_TEMP:
        w->step = GW_OPEN;
        return;
    case GW_OPEN:
        if ((int32_t)value < 0) {
            note_result(w, &w->results.open_rc, value);
            w->failed = 1u;
            w->step = GW_PUBLISH;
            return;
        }
        w->fd = value;
        w->file_open = 1u;
        note_result(w, &w->results.open_rc, 0u);
        w->step = GW_HEADER;
        return;
    case GW_HEADER:
    case GW_BATCH:
        note_result(w, &w->results.write_rc, value);
        if (value) {
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        if (w->step == GW_BATCH)
            w->rows += w->pending_rows;
        w->pending_rows = 0u;
        w->step = GW_SAMPLES;
        return;
    case GW_SAMPLES:
        take_samples(w, reply);
        return;
    case GW_CLOSE:
        w->file_open = 0u;
        note_result(w, &w->results.close_rc, value);
        w->step = w->failed || value ? GW_REMOVE_FAILED : GW_REMOVE_FINAL;
        return;
    case GW_REMOVE_FINAL:
        w->step = GW_RENAME;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, value);
        (void)gyro_sidecar_commit_clip(value == 0u, &w->clips_done);
        w->step = value ? GW_REMOVE_FAILED : GW_PUBLISH;
        return;
    case GW_REMOVE_FAILED:
        w->step = GW_PUBLISH;
        return;
    case GW_PUBLISH:
        w->step = GW_CLIP_DONE;
        return;
    default:
        reset_clip(w);
        return;
    }
}
