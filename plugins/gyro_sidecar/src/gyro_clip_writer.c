#include "gyro_clip_writer.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    GW_POLL = 0,
    GW_META,
    GW_TIMING,
    GW_OPEN,
    GW_RAW_OPEN,
    GW_RAW_HEADER,
    GW_RAW_BATCH,
    GW_HEADER,
    GW_SAMPLES,
    GW_BATCH,
    GW_CLOSE,
    GW_RAW_CLOSE,
    GW_RAW_RENAME,
    GW_RAW_REMOVE,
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
    w->fd = w->raw_fd = FX_Z63_GYRO_HANDLE_ANY;
    w->raw = w->raw_pending = 0u;
    w->clip_samples = 0u;
    w->clip_tick_hz = 0u;
    w->clip_dropped = 0u;
    memset(&w->raw_header, 0, sizeof(w->raw_header));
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
    case GW_TIMING:
    case GW_META:
    case GW_OPEN:
        w->step = GW_RELEASE;
        break;
    case GW_RAW_OPEN:
    case GW_RAW_HEADER:
    case GW_RAW_BATCH:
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
        if (w->step == GW_OPEN) w->step = GW_CLOSE;
        if (w->step == GW_RAW_OPEN) w->raw_pending = 1u;
        if (w->step == GW_CLOSE || w->step == GW_RAW_CLOSE) w->failed = 1u;
        /* After a lost rename reply only the still-owned temporary can be removed. */
        if (w->step == GW_RAW_RENAME) w->step = GW_RAW_REMOVE;
        if (w->step == GW_RENAME) w->step = GW_REMOVE_FAILED;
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
    const FxZ63GyroClipMeta *m = &w->raw_header.meta;
    gyro_sidecar_header_meta hmeta;
    memset(&hmeta, 0, sizeof(hmeta));
    hmeta.tick_hz = w->clip_tick_hz;
    hmeta.tscale_fs = m->tscale_fs;
    hmeta.gscale_ppb = m->gscale_ppb != 0u
        ? m->gscale_ppb : GYRO_SIDECAR_BASE_GSCALE_PPB;
    hmeta.fps_num = m->fps_num;
    hmeta.fps_den = m->fps_den;
    hmeta.sample_rate_hz = m->sample_rate_hz;
    hmeta.scale_flags = m->scale_flags;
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
            w->raw_header.meta.fps_num = (uint32_t)(fps_packed >> 32);
            w->raw_header.meta.fps_den = (uint32_t)(fps_packed & UINT32_MAX);
            w->raw_header.meta.gscale_ppb = gscale_ppb;
            w->raw_header.meta.sample_rate_hz = sample_rate_hz;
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
    case GW_TIMING:
        result = fx_sdk_z63_gyro_clip_timing(client, api, binding, w->clip);
        break;
    case GW_RAW_OPEN:
        result = fx_sdk_z63_gyro_file_open(client, api, binding, w->raw_temp,
                                           FX_Z63_GYRO_OPEN_FLAGS, 0u);
        break;
    case GW_RAW_HEADER:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->raw_fd,
                                            &w->raw_header, sizeof(w->raw_header));
        break;
    case GW_RAW_BATCH:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->raw_fd,
                                            w->raw_samples, w->sample_count * sizeof(FxZ63GyroRawWire));
        break;
    case GW_RAW_CLOSE:
        result = fx_sdk_z63_gyro_file_close(client, api, binding, w->raw_fd);
        break;
    case GW_RAW_RENAME:
        result = fx_sdk_z63_gyro_file_rename(client, api, binding, w->raw_temp, w->raw_path);
        break;
    case GW_RAW_REMOVE:
        result = fx_sdk_z63_gyro_file_remove(client, api, binding, w->raw_temp);
        break;
    case GW_REMOVE_FAILED:
        result = fx_sdk_z63_gyro_file_remove(client, api, binding, w->temp);
        break;
    case GW_OPEN:
        result = fx_sdk_z63_gyro_file_open(client, api, binding, w->temp,
                                           FX_Z63_GYRO_OPEN_FLAGS, 0u);
        break;
    case GW_HEADER:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->header, w->header_length);
        break;
    case GW_SAMPLES:
        result = w->raw
            ? fx_sdk_z63_gyro_clip_raw_samples(client, api, binding, w->clip, GYRO_RAW_BATCH)
            : fx_sdk_z63_gyro_clip_samples(client, api, binding, w->clip, GYRO_WRITER_READ_SAMPLES);
        break;
    case GW_BATCH:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->batch, w->batch_bytes);
        break;
    case GW_CLOSE:
        result = fx_sdk_z63_gyro_file_close(client, api, binding, w->fd);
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
            !meta.reserved && meta.start_ticks == w->start_ticks && meta.dropped == w->clip_dropped &&
            meta.tick_hz == w->clip_tick_hz && meta.samples == w->clip_samples &&
            (!meta.fps_num || meta.fps_den) &&
            (!(meta.scale_flags & FX_Z63_GYRO_SCALE_CALIBRATED) || meta.gscale_ppb)) {
            w->has_meta = 1u;
            w->raw_header.meta = meta;
            prepare_clip_file(w);
            if (w->step == GW_OPEN) w->step = GW_TIMING;
            return;
        }
    }
    note_result(w, &w->results.open_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = GW_RELEASE;
}

static void take_timing(GyroClipWriter *w, const FxServiceReply *reply)
{
    FxZ63GyroClipTiming *t = &w->raw_header.timing;
    if (reply->value[0] == 1u && reply->bytes == sizeof(*t)) {
        memcpy(t, reply->data, sizeof(*t));
        if (t->version == FX_Z63_GYRO_TIMING_VERSION && t->id == w->clip &&
            t->tick_hz == w->clip_tick_hz && (t->flags & FX_Z63_GYRO_TIMING_SAMPLES) &&
            t->first_ticks == w->start_ticks && t->last_ticks >= t->first_ticks &&
            t->last_ticks - t->first_ticks == w->raw_header.meta.duration_ticks) {
            /* prepare_clip_file has validated the stem and both suffix lengths. */
            size_t stem = 0;
            while (w->path[stem]) ++stem;
            stem -= sizeof(".gcsv") - 1u;
            memcpy(w->raw_path, w->path, stem);
            memcpy(w->raw_path + stem, ".graw", sizeof(".graw"));
            memcpy(w->raw_temp, w->path, stem);
            memcpy(w->raw_temp + stem, ".grt", sizeof(".grt"));
            memcpy(w->raw_header.magic, "M6GAGRY1", 8u);
            w->raw = 1u;
            w->step = GW_OPEN;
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
        uint32_t i = w->next_sample;
        uint64_t ticks = w->raw ? w->raw_samples[i].ticks : w->samples[i].ticks;
        const int16_t *v = w->raw ? w->raw_samples[i].v : w->samples[i].v;
        const int16_t axes[6] = {v[0], v[1], v[2], 0, 0, 0};
        uint64_t relative = 0u;
        if (ticks == UINT64_MAX ||
            !gyro_sidecar_relative_ticks(ticks, w->start_ticks, &relative) ||
            ((w->rows || w->pending_rows) ? ticks <= w->last_ticks : relative != 0u)) {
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
        w->last_ticks = ticks;
        w->batch_bytes += (uint32_t)line;
        ++w->pending_rows;
        ++w->next_sample;
    }
    w->step = GW_SAMPLES;
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    uint32_t stride = w->raw ? sizeof(FxZ63GyroRawWire) : sizeof(FxZ63GyroSampleWire);
    uint32_t count = reply->bytes / stride;
    if (reply->bytes % stride || count > (w->raw ? GYRO_RAW_BATCH : GYRO_WRITER_READ_SAMPLES) ||
        reply->value[0] != count || count > w->clip_samples || (!count && w->clip_samples))
        goto malformed;
    w->clip_samples -= count;
    w->next_sample = 0u;
    w->sample_count = count;
    if (!count) {
        if (w->raw && w->last_ticks != w->raw_header.timing.last_ticks) goto malformed;
        w->step = w->batch_bytes ? GW_BATCH : GW_CLOSE;
        return;
    }
    if (w->raw) {
        memcpy(w->raw_samples, reply->data, reply->bytes);
        for (uint32_t i = 0u; i < count; ++i)
            if (w->raw_samples[i].reserved) goto malformed;
        w->step = GW_RAW_BATCH;
    } else {
        memcpy(w->samples, reply->data, reply->bytes);
        fill_batch(w);
    }
    return;
malformed:
    note_result(w, &w->results.write_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = GW_CLOSE;
}

static void take_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    uint32_t rc = reply->result;
    uint32_t value = (uint32_t)reply->value[0];
    /* STOP has a short drain budget. After a busy reply DETACH lets the Port
     * close and discard its own temporaries without waiting out the retry loop. */
    if (rc == (uint32_t)FX_BUSY && w->ending && api->event == FX_EVENT_STOP) {
        reset_clip(w);
        return;
    }
    if (rc == (uint32_t)FX_BUSY && w->step != GW_POLL &&
        w->busy_tries < GYRO_WRITER_BUSY_TRIES) {
        ++w->busy_tries;
        w->retry_at = api->time_ms + GYRO_WRITER_BUSY_MS;
        return;
    }
    w->busy_tries = 0u;
    switch (w->step) {
    case GW_POLL:
        if (rc) w->retry_at = api->time_ms + GYRO_WRITER_RETRY_MS;
        else take_clip(w, api, reply);
        return;
    case GW_META:
    case GW_TIMING:
        /* Only an unsupported op permits fallback to a legacy GCSV. */
        if (rc == FX_ARGUMENT && w->step == GW_TIMING) w->step = GW_OPEN;
        else if (rc == FX_ARGUMENT) prepare_clip_file(w);
        else if (rc) {
            note_result(w, &w->results.open_rc, rc);
            w->failed = 1u;
            w->step = GW_RELEASE;
        } else if (w->step == GW_META) take_clip_meta(w, reply);
        else take_timing(w, reply);
        return;
    case GW_OPEN:
    case GW_RAW_OPEN:
        if (rc || (int32_t)value < 0) {
            note_result(w, &w->results.open_rc, rc ? rc : value);
            w->failed = 1u;
            w->step = w->step == GW_OPEN ? GW_RELEASE : GW_CLOSE;
            return;
        }
        note_result(w, &w->results.open_rc, 0u);
        if (w->step == GW_OPEN) {
            w->fd = value;
            w->step = w->raw ? GW_RAW_OPEN : GW_HEADER;
        } else {
            w->raw_fd = value;
            w->raw_pending = 1u;
            w->step = GW_HEADER;
        }
        return;
    case GW_SAMPLES:
        if (!rc) {
            take_samples(w, reply);
            return;
        }
        /* fall through */
    case GW_HEADER:
    case GW_RAW_HEADER:
    case GW_RAW_BATCH:
    case GW_BATCH:
        note_result(w, &w->results.write_rc, rc ? rc : value);
        if (rc || value) {
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        if (w->step == GW_HEADER || w->step == GW_RAW_HEADER) {
            w->step = w->step == GW_HEADER && w->raw ? GW_RAW_HEADER : GW_SAMPLES;
            return;
        }
        if (w->step == GW_BATCH) {
            w->rows += w->pending_rows;
            w->pending_rows = 0u;
            w->batch_bytes = 0u;
        }
        if (w->sample_count) fill_batch(w);
        else w->step = GW_CLOSE;
        return;
    case GW_CLOSE:
    case GW_RAW_CLOSE:
        if (w->step == GW_CLOSE || rc || value)
            note_result(w, &w->results.close_rc, rc ? rc : value);
        if (rc || value || !w->rows) w->failed = 1u;
        if (w->step == GW_CLOSE && w->raw_pending) w->step = GW_RAW_CLOSE;
        else if (w->failed) w->step = w->raw_pending ? GW_RAW_REMOVE : GW_REMOVE_FAILED;
        else w->step = w->raw_pending ? GW_RAW_RENAME : GW_RENAME;
        return;
    case GW_RAW_RENAME:
        /* Commit the lossless file first. Never delete a finished sidecar. */
        if (rc || value) {
            note_result(w, &w->results.commit_rc, rc ? rc : value);
            w->step = GW_RAW_REMOVE;
        } else w->step = GW_RENAME;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, rc ? rc : value);
        (void)gyro_sidecar_commit_clip(!rc && !value, &w->clips_done);
        w->step = rc || value ? GW_REMOVE_FAILED : GW_RELEASE;
        return;
    case GW_RAW_REMOVE:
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

void gyro_writer_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    w->in_flight = 0u;
    take_reply(w, api, reply);
    if (w->ending)
        apply_finish(w);
}
