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
    GW_HEADER,
    GW_SAMPLES,
    GW_BATCH,
    GW_DRAIN,
    GW_CLOSE,
    GW_RENAME,
    GW_REMOVE_FAILED,
    GW_RELEASE,
    GW_PUBLISH
};

static void reset_clip(GyroClipWriter *w)
{
    w->step = GW_POLL;
    w->busy_tries = w->rename_tries = 0u;
    w->prewritten = 0u;
    w->fd = FX_Z63_GYRO_HANDLE_ANY;
    memset(&w->binary, 0, sizeof(w->binary));
    w->csv_pass = 0u;
    w->failed = 0u;
    w->rows = 0u;
    w->pending_rows = 0u;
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
    case GW_HEADER:
    case GW_SAMPLES:
    case GW_DRAIN:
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
        /* A lost reply cannot establish whether CLOSE/RENAME ran. Only
         * the owner of the descriptor may retire it during RELEASE. */
        if (w->step == GW_OPEN) {
            w->step = GW_CLOSE;
            w->failed = 1u;
        } else if (w->step == GW_CLOSE || w->step == GW_RENAME) w->step = GW_RELEASE;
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

static void begin_clip(GyroClipWriter *w, const FxZ63GyroClip *clip)
{
    reset_clip(w);
    w->clip = clip->id;
    w->start_ticks = clip->start_ticks;
    w->clip_samples = clip->samples;
    w->clip_tick_hz = clip->tick_hz;
    w->clip_dropped = clip->dropped;
    w->step = GW_RELEASE;
    if (!clip->samples && !clip->dropped) return;
    ++w->clips_seen;
    w->last_error = 0u;
    if (clip->path[0]) ++w->paths_seen;
    if (clip->reserved || !clip->samples || !clip->tick_hz ||
        !gyro_sidecar_movie_file(clip->path) ||
        !gyro_sidecar_derive_path(clip->path, w->path, sizeof(w->path))) {
        note_result(w, &w->results.open_rc, FX_INTEGRITY);
        return;
    }
    size_t stem = 0;
    while (w->path[stem]) ++stem;
    stem -= sizeof(".gcsv") - 1u;
    memcpy(w->temp, w->path, stem);
    memcpy(w->temp + stem, ".grt", sizeof(".grt"));
    memcpy(w->path + stem, ".graw", sizeof(".graw"));
    memcpy(w->binary.magic, "M6GAGRY2", sizeof(w->binary.magic));
    w->step = GW_META;
}

/* The Port selects the VR correction for this clip after committing GRAW. */
static void start_csv(GyroClipWriter *w)
{
    size_t stem = 0;
    while (w->temp[stem]) ++stem;
    stem -= sizeof(".grt") - 1u;
    if (stem + sizeof(".gcsv") > sizeof(w->path)) {
        note_result(w, &w->results.open_rc, FX_ARGUMENT);
        return;
    }
    w->csv_pass = 1u;
    w->rename_tries = 0u;
    memcpy(w->temp + stem, ".gct", sizeof(".gct"));
    memcpy(w->path + stem, ".gcsv", sizeof(".gcsv"));
    w->prewritten = 0u;
    w->fd = FX_Z63_GYRO_HANDLE_ANY;
    w->rows = 0u;
    w->step = GW_OPEN;
}

static void fill_publish(const GyroClipWriter *w, FxZ63GyroPublish *publish)
{
    memset(publish, 0, sizeof(*publish));
    publish->clips_done = w->clips_done;
    publish->rows = w->csv_pass ? w->clip_samples : w->rows;
    publish->last_error = w->last_error;
    publish->open_rc = w->results.open_rc;
    publish->write_rc = w->results.write_rc;
    publish->close_rc = w->results.close_rc;
    publish->commit_rc = w->results.commit_rc;
    publish->video_start_events = w->clips_seen;
    publish->video_end_events = w->clips_seen;
    publish->path_captured = w->paths_seen;
}

static uint32_t drain_count(const GyroClipWriter *w)
{
    uint32_t left = w->clip_samples - w->rows;
    return left < FX_Z63_GYRO_DRAIN_ROWS ? left : FX_Z63_GYRO_DRAIN_ROWS;
}

int gyro_writer_submit(GyroClipWriter *w, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding)
{
    FxResult result = FX_STATE;
    if (api->time_ms < w->retry_at || (w->ending && w->step == GW_POLL))
        return 0;
    switch (w->step) {
    case GW_POLL: {
        const FxZ63GyroClipRequest live = {0u, FX_Z63_GYRO_DRAIN_ROWS};
        result = w->legacy_poll ? fx_sdk_z63_gyro_clip_get(client, api, binding) :
            fx_sdk_platform(client, api, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_GET,
                            0u, &live, sizeof(live));
        break;
    }
    case GW_META:
        result = fx_sdk_z63_gyro_clip_meta(client, api, binding, w->clip);
        break;
    case GW_TIMING:
        result = fx_sdk_z63_gyro_clip_timing(client, api, binding, w->clip);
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
                                            &w->binary, sizeof(w->binary));
        break;
    case GW_DRAIN:
        result = fx_sdk_z63_gyro_write_packets(client, api, binding, w->clip, drain_count(w));
        break;
    case GW_SAMPLES:
        result = fx_sdk_z63_gyro_clip_packets(client, api, binding, w->clip,
                                               FX_Z63_GYRO_MAX_PACKETS);
        break;
    case GW_BATCH:
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->fd,
                                            w->batch, w->pending_rows * FX_Z63_GYRO_PACKET_BYTES);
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
        w->retry_at = api->time_ms + (reply->value[1] ? 0u : GYRO_WRITER_POLL_MS);
        return;
    }
    memcpy(&clip, reply->data, sizeof(clip));
    begin_clip(w, &clip);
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
            w->binary.meta = meta;
            w->step = GW_TIMING;
            return;
        }
    }
    note_result(w, &w->results.open_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = GW_RELEASE;
}

static void take_timing(GyroClipWriter *w, const FxServiceReply *reply)
{
    FxZ63GyroClipTiming *t = &w->binary.timing;
    if (reply->value[0] == 1u && reply->bytes == sizeof(*t) &&
        reply->value[1] == FX_Z63_GYRO_PACKET_FORMAT &&
        reply->value[2] == w->clip_samples && !reply->value[3]) {
        memcpy(t, reply->data, sizeof(*t));
        if (t->version == FX_Z63_GYRO_TIMING_VERSION && t->id == w->clip &&
            t->tick_hz == w->clip_tick_hz && (t->flags & FX_Z63_GYRO_TIMING_SAMPLES) &&
            t->first_ticks == w->start_ticks && t->last_ticks >= t->first_ticks &&
            t->last_ticks - t->first_ticks == w->binary.meta.duration_ticks) {
            w->step = GW_OPEN;
            return;
        }
    }
    note_result(w, &w->results.open_rc, FX_INTEGRITY);
    w->step = GW_RELEASE;
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    uint32_t count = reply->bytes / FX_Z63_GYRO_PACKET_BYTES;
    if (reply->bytes % FX_Z63_GYRO_PACKET_BYTES || count > FX_Z63_GYRO_MAX_PACKETS ||
        reply->value[0] != count || count > w->clip_samples - w->rows ||
        (!count && w->rows != w->clip_samples)) {
        note_result(w, &w->results.write_rc, FX_INTEGRITY);
        w->failed = 1u;
        w->step = GW_CLOSE;
        return;
    }
    /* Preserve all packet bytes. Only an explicit EOF confirms the clip. */
    memcpy(w->batch, reply->data, reply->bytes);
    w->pending_rows = count;
    w->step = count ? GW_BATCH : GW_CLOSE;
}

static void take_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    uint32_t rc = reply->result;
    uint32_t value = (uint32_t)reply->value[0];
    /* STOP has a short drain budget. After a busy reply DETACH lets the Port
     * retire its own temporaries without waiting out the retry loop. */
    if ((rc == (uint32_t)FX_BUSY || rc == (uint32_t)FX_STATE) &&
        w->ending && api->event == FX_EVENT_STOP) {
        reset_clip(w);
        return;
    }
    /* A busy service did not consume the request. Never abandon a live
     * handle or a pending release. Back off, with STOP/DETACH as exit. */
    if ((rc == (uint32_t)FX_BUSY || (rc == (uint32_t)FX_STATE && w->step == GW_RELEASE)) &&
        w->step != GW_POLL) {
        if (w->busy_tries < GYRO_WRITER_BUSY_TRIES) ++w->busy_tries;
        w->retry_at = api->time_ms + (w->busy_tries < GYRO_WRITER_BUSY_TRIES ?
                                      GYRO_WRITER_BUSY_MS : GYRO_WRITER_RETRY_MS);
        return;
    }
    w->busy_tries = 0u;
    switch (w->step) {
    case GW_POLL:
        if (rc == (uint32_t)FX_ARGUMENT && !w->legacy_poll) w->legacy_poll = 1u;
        else if (rc) w->retry_at = api->time_ms + GYRO_WRITER_RETRY_MS;
        else take_clip(w, api, reply);
        return;
    case GW_META:
    case GW_TIMING:
        if (rc) {
            note_result(w, &w->results.open_rc, rc);
            w->step = GW_RELEASE;
        } else if (w->step == GW_META) take_clip_meta(w, reply);
        else take_timing(w, reply);
        return;
    case GW_OPEN:
        if (rc || (int32_t)value < 0) {
            note_result(w, &w->results.open_rc, rc ? rc : value);
            w->step = GW_RELEASE;
            return;
        }
        note_result(w, &w->results.open_rc, 0u);
        w->fd = value;
        if (reply->value[1] && reply->value[1] == w->clip_samples) {
            w->prewritten = 1u;
            w->rows = w->clip_samples;
            w->step = w->csv_pass ? GW_CLOSE : GW_HEADER;
        } else w->step = w->csv_pass ? GW_DRAIN : GW_HEADER;
        return;
    case GW_DRAIN:
        if (!rc && (reply->bytes || reply->value[0] != drain_count(w) ||
                    reply->value[1] != w->rows + drain_count(w)))
            rc = (uint32_t)FX_INTEGRITY;
        note_result(w, &w->results.write_rc, rc);
        if (rc) {
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        w->rows += value;
        if (w->rows == w->clip_samples) w->step = GW_CLOSE;
        return;
    case GW_SAMPLES:
        if (!rc) {
            take_samples(w, reply);
            return;
        }
        /* fall through */
    case GW_HEADER:
    case GW_BATCH:
        note_result(w, &w->results.write_rc, rc ? rc : value);
        if (rc || value) {
            w->failed = 1u;
            w->step = GW_CLOSE;
            return;
        }
        w->rows += w->pending_rows;
        w->pending_rows = 0u;
        if (w->step == GW_HEADER && w->rows == w->clip_samples) {
            w->step = GW_CLOSE;
            return;
        }
        w->step = w->step == GW_HEADER && reply->value[1] == FX_Z63_GYRO_DRAIN_ROWS
            ? GW_DRAIN : GW_SAMPLES;
        return;
    case GW_CLOSE:
        note_result(w, &w->results.close_rc, rc ? rc : value);
        if (rc || value || w->rows != w->clip_samples) w->failed = 1u;
        if (rc || value || (w->failed && w->prewritten))
            w->step = GW_RELEASE;
        else w->step = w->failed ? GW_REMOVE_FAILED : GW_RENAME;
        return;
    case GW_RENAME:
        /* A nonzero backend result is different from a lost service
         * reply. Retry the same closed temp, never open/truncate it. */
        if (!rc && value && !w->ending && w->rename_tries < 2u) {
            w->retry_at = api->time_ms + 100u * ++w->rename_tries;
            return;
        }
        note_result(w, &w->results.commit_rc, rc ? rc : value);
        w->step = GW_RELEASE;
        if (rc || value || w->last_error || w->csv_pass) return;
        (void)gyro_sidecar_commit_clip(1, &w->clips_done);
        if (reply->value[2]) note_result(w, &w->results.write_rc, (uint32_t)reply->value[2]);
        if (!w->ending && !w->clip_dropped && reply->value[1] == 0x47435356u)
            start_csv(w);
        return;
    case GW_REMOVE_FAILED:
        if (rc || value) note_result(w, &w->results.commit_rc, rc ? rc : value);
        w->step = GW_RELEASE;
        return;
    case GW_RELEASE:
        if (rc) note_result(w, &w->results.commit_rc, rc);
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
