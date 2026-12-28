#include "gyro_clip_writer.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    GW_POLL = 0,
    GW_META,
    GW_OPEN,
    GW_HEADER,
    GW_SAMPLES,
    GW_BATCH,
    GW_CLOSE,
    GW_RENAME,
    GW_REMOVE_FAILED,
    GW_RELEASE,
    GW_PUBLISH
};

static void reset_clip(GyroClipWriter *w)
{
    w->step = GW_POLL;
    w->busy_tries = 0u;
    w->last_ticks = 0u;
    w->tscale_fs = 0u;
    w->clip_samples = 0u;
    w->clip_tick_hz = 0u;
    w->clip_dropped = 0u;
    w->sample_rate_hz = 0u;
    w->fps_num = 0u;
    w->fps_den = 0u;
    w->gscale_ppb = 0u;
    w->scale_flags = 0u;
    w->has_meta = 0u;
    w->next_sample = 0u;
    w->sample_count = 0u;
    w->failed = 0u;
    w->rows = 0u;
    w->pending_rows = 0u;
    w->batch_bytes = 0u;
    w->header_length = 0u;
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

/* A partial or unconfirmed batch cannot become the finished sidecar. */
static void apply_finish(GyroClipWriter *w)
{
    switch (w->step) {
    case GW_META:
        w->step = GW_RELEASE;
        break;
    case GW_OPEN:
    case GW_HEADER:
    case GW_SAMPLES:
    case GW_BATCH:
        w->failed = 1u;
        w->step = GW_CLOSE;
        break;
    case GW_PUBLISH:
        w->step = GW_POLL;
        break;
    default:
        break;
    }
}

void gyro_writer_finish(GyroClipWriter *w, int reply_lost)
{
    w->ending = 1u;
    w->retry_at = 0u;
    if (reply_lost && w->in_flight) {
        w->in_flight = 0u;
        if (w->step == GW_CLOSE) w->failed = 1u;
        if (w->step == GW_RENAME) w->step = GW_RELEASE;
    }
    if (!w->in_flight)
        apply_finish(w);
}

void gyro_writer_start(GyroClipWriter *w)
{
    w->ending = 0u;
    w->retry_at = 0u;
}

static void note_result(GyroClipWriter *w, uint32_t *slot, uint32_t rc)
{
    w->last_error = gyro_sidecar_record_io_result(slot, w->last_error, rc);
}

/* Format the sidecar header from clip metadata (or fallback 0.001) and start
 * writing the temporary file. */
static void prepare_clip_file(GyroClipWriter *w)
{
    gyro_sidecar_header_meta hmeta;
    memset(&hmeta, 0, sizeof(hmeta));
    hmeta.tick_hz = w->clip_tick_hz;
    hmeta.tscale_fs = w->tscale_fs;
    hmeta.gscale_ppb = w->gscale_ppb != 0u
        ? w->gscale_ppb : GYRO_SIDECAR_BASE_GSCALE_PPB;
    hmeta.fps_num = w->fps_num;
    hmeta.fps_den = w->fps_den;
    hmeta.sample_rate_hz = w->sample_rate_hz;
    hmeta.scale_flags = w->scale_flags;
    hmeta.dropped = w->clip_dropped;
    hmeta.has_meta = w->has_meta;
    gyro_sidecar_stop_plan plan = gyro_sidecar_plan_stop_ex(
        w->path, w->clip_samples, w->start_ticks, w->clip_tick_hz, &hmeta);
    if (plan.status != GYRO_SIDECAR_STOP_READY) {
        note_result(w, &w->results.open_rc, (uint32_t)FX_STATE);
        w->failed = 1u;
        w->step = GW_RELEASE;
        return;
    }
    memcpy(w->temp, plan.temp, sizeof(w->temp));
    memcpy(w->header, plan.header, sizeof(w->header));
    w->header_length = plan.header_length;
    w->step = GW_OPEN;
}

/* A finished recording: record CLIP_GET info and optional value[1..3], then
 * query CLIP_META (op 14) for full dynamic scale/fps metadata. */
static void begin_clip(GyroClipWriter *w, const FxZ63GyroClip *clip,
                       const FxServiceReply *reply)
{
    reset_clip(w);
    w->clip = clip->id;
    w->start_ticks = clip->start_ticks;
    w->clip_samples = clip->samples;
    w->clip_tick_hz = clip->tick_hz;
    w->clip_dropped = clip->dropped;
    w->step = GW_RELEASE;
    if (clip->reserved) {
        note_result(w, &w->results.open_rc, FX_INTEGRITY);
        w->failed = 1u;
        return;
    }
    if (!clip->samples && !clip->dropped)
        return;    /* the camera started and stopped without recording */
    ++w->clips_seen;
    w->last_error = 0u;
    if (clip->path[0])
        ++w->paths_seen;
    if (gyro_sidecar_movie_file(clip->path))
        (void)gyro_sidecar_derive_path(clip->path, w->path, sizeof(w->path));
    if (reply) {
        uint64_t fps_packed = reply->value[1];
        uint32_t gscale_ppb = (uint32_t)reply->value[2];
        uint32_t sample_rate_hz = (uint32_t)reply->value[3];
        if (fps_packed != 0u || gscale_ppb != 0u || sample_rate_hz != 0u) {
            w->fps_num = (uint32_t)(fps_packed >> 32);
            w->fps_den = (uint32_t)(fps_packed & UINT32_MAX);
            w->gscale_ppb = gscale_ppb;
            w->sample_rate_hz = sample_rate_hz;
            w->has_meta = 1u;
        }
    }
    w->step = GW_META;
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
    publish->video_start_events = w->clips_seen;
    publish->video_end_events = w->clips_seen;
    publish->path_captured = w->paths_seen;
}

int gyro_writer_submit(GyroClipWriter *w, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding)
{
    FxResult result = FX_STATE;
    if (api->time_ms < w->retry_at || (w->ending && w->step == GW_POLL))
        return 0;
    switch (w->step) {
    case GW_POLL:
        result = fx_sdk_z63_gyro_clip_get(client, api, binding);
        break;
    case GW_META:
        result = fx_sdk_z63_gyro_clip_meta(client, api, binding, w->clip);
        break;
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
        result = fx_sdk_z63_gyro_clip_samples(client, api, binding, w->clip,
                                              GYRO_WRITER_READ_SAMPLES);
        break;
    case GW_BATCH:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->batch, w->batch_bytes);
        break;
    case GW_CLOSE:
        result = fx_sdk_z63_gyro_file_close(client, api, binding,
                                            FX_Z63_GYRO_HANDLE_ANY);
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
    case GW_RELEASE:
        result = fx_sdk_z63_gyro_clip_release(client, api, binding, w->clip);
        break;
    default:
        w->step = GW_POLL;
        return 0;
    }
    w->in_flight = result == FX_OK;
    return result == FX_OK;
}

static void take_clip(GyroClipWriter *w, const FxServiceModule *api,
                      const FxServiceReply *reply)
{
    FxZ63GyroClip clip;
    if (reply->value[0] != 1u || reply->bytes != (uint32_t)sizeof(clip)) {
        w->retry_at = api->time_ms + GYRO_WRITER_POLL_MS;
        return;
    }
    memcpy(&clip, reply->data, sizeof(clip));
    begin_clip(w, &clip, reply);
}

static void take_clip_meta(GyroClipWriter *w, const FxServiceReply *reply)
{
    FxZ63GyroClipMeta meta;
    if (reply->value[0] == 1u && reply->bytes == (uint32_t)sizeof(meta)) {
        memcpy(&meta, reply->data, sizeof(meta));
        if (meta.version == FX_Z63_GYRO_META_VERSION && meta.id == w->clip &&
            !meta.reserved && meta.start_ticks == w->start_ticks &&
            meta.tick_hz == w->clip_tick_hz && meta.samples == w->clip_samples &&
            (!meta.fps_num || meta.fps_den) &&
            (!(meta.scale_flags & FX_Z63_GYRO_SCALE_CALIBRATED) || meta.gscale_ppb)) {
            w->tscale_fs = meta.tscale_fs;
            w->gscale_ppb = meta.gscale_ppb;
            w->sample_rate_hz = meta.sample_rate_hz;
            w->fps_num = meta.fps_num;
            w->fps_den = meta.fps_den;
            w->scale_flags = meta.scale_flags;
            w->has_meta = 1u;
            prepare_clip_file(w);
            return;
        }
    }
    note_result(w, &w->results.open_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = GW_RELEASE;
}

/* Whole rows only, as many as fit. Samples left over start the next batch. */
static void fill_batch(GyroClipWriter *w)
{
    while (w->next_sample < w->sample_count) {
        const FxZ63GyroSampleWire *sample = &w->samples[w->next_sample];
        const int16_t axes[6] = {
            sample->v[0], sample->v[1], sample->v[2], 0, 0, 0,
        };
        uint64_t relative = 0u;
        if (sample->ticks == UINT64_MAX ||
            !gyro_sidecar_relative_ticks(sample->ticks, w->start_ticks, &relative) ||
            ((w->rows || w->pending_rows) ? sample->ticks <= w->last_ticks : relative != 0u)) {
            note_result(w, &w->results.write_rc, FX_INTEGRITY);
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        int line = gyro_sidecar_format_row(
            (char *)w->batch + w->batch_bytes,
            sizeof(w->batch) - w->batch_bytes, relative, axes);
        if (line < 0) {
            w->step = GW_BATCH;
            return;
        }
        w->last_ticks = sample->ticks;
        w->batch_bytes += (uint32_t)line;
        ++w->pending_rows;
        ++w->next_sample;
    }
    w->step = GW_SAMPLES;
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    uint32_t count = reply->bytes / (uint32_t)sizeof(w->samples[0]);
    if (reply->bytes % sizeof(w->samples[0]) || count > GYRO_WRITER_READ_SAMPLES ||
        reply->value[0] != count || count > w->clip_samples || (!count && w->clip_samples)) {
        note_result(w, &w->results.write_rc, FX_INTEGRITY);
        w->failed = 1u;
        w->step = GW_CLOSE;
        return;
    }
    w->clip_samples -= count;
    w->next_sample = 0u;
    w->sample_count = count;
    if (!count) {
        w->step = w->batch_bytes ? GW_BATCH : GW_CLOSE;
        return;
    }
    memcpy(w->samples, reply->data, count * (uint32_t)sizeof(w->samples[0]));
    fill_batch(w);
}

static void take_refusal(GyroClipWriter *w, const FxServiceModule *api,
                         uint32_t result)
{
    switch (w->step) {
    case GW_POLL:
        w->retry_at = api->time_ms + GYRO_WRITER_RETRY_MS;
        return;
    case GW_META:
        /* Only an unsupported op permits fallback to the original reply. */
        if (result == FX_ARGUMENT) {
            prepare_clip_file(w);
        } else {
            note_result(w, &w->results.open_rc, result);
            w->failed = 1u;
            w->step = GW_RELEASE;
        }
        return;
    case GW_OPEN:
        note_result(w, &w->results.open_rc, result);
        w->failed = 1u;
        w->step = GW_RELEASE;
        return;
    case GW_HEADER:
    case GW_SAMPLES:
    case GW_BATCH:
        note_result(w, &w->results.write_rc, result);
        w->failed = 1u;
        w->step = GW_CLOSE;
        return;
    case GW_CLOSE:
        note_result(w, &w->results.close_rc, result);
        w->step = GW_REMOVE_FAILED;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, result);
        w->step = GW_REMOVE_FAILED;
        return;
    case GW_REMOVE_FAILED:
        w->step = GW_RELEASE;
        return;
    case GW_RELEASE:
        w->step = GW_PUBLISH;
        return;
    default:
        reset_clip(w);
        return;
    }
}

static void take_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    uint32_t value = (uint32_t)reply->value[0];
    if (reply->result == (uint32_t)FX_BUSY && w->step != GW_POLL &&
        w->busy_tries < GYRO_WRITER_BUSY_TRIES) {
        ++w->busy_tries;
        w->retry_at = api->time_ms + GYRO_WRITER_BUSY_MS;
        return;
    }
    w->busy_tries = 0u;
    if (reply->result != FX_OK) {
        take_refusal(w, api, reply->result);
        return;
    }
    switch (w->step) {
    case GW_POLL:
        take_clip(w, api, reply);
        return;
    case GW_META:
        take_clip_meta(w, reply);
        return;
    case GW_OPEN:
        if ((int32_t)value < 0) {
            note_result(w, &w->results.open_rc, value);
            w->failed = 1u;
            w->step = GW_RELEASE;
            return;
        }
        w->fd = value;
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
        if (w->step == GW_HEADER) {
            w->step = GW_SAMPLES;
            return;
        }
        w->rows += w->pending_rows;
        w->pending_rows = 0u;
        w->batch_bytes = 0u;
        if (w->sample_count)
            fill_batch(w);
        else
            w->step = GW_CLOSE;
        return;
    case GW_SAMPLES:
        take_samples(w, reply);
        return;
    case GW_CLOSE:
        note_result(w, &w->results.close_rc, value);
        /* Never unlink an existing sidecar before a rename that can fail. */
        w->step = w->failed || value || !w->rows ? GW_REMOVE_FAILED : GW_RENAME;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, value);
        (void)gyro_sidecar_commit_clip(value == 0u, &w->clips_done);
        w->step = value ? GW_REMOVE_FAILED : GW_RELEASE;
        return;
    case GW_REMOVE_FAILED:
        w->step = GW_RELEASE;
        return;
    case GW_RELEASE:
        w->step = GW_PUBLISH;
        return;
    default:
        reset_clip(w);
        return;
    }
}

void gyro_writer_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    w->in_flight = 0u;
    take_reply(w, api, reply);
    if (w->ending)
        apply_finish(w);
}
