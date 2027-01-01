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
    GW_IBIS,
    GW_RELEASE,
    GW_PUBLISH
};

enum { GVR_HISTORY = 1u, GVR_RESULTS = 2u };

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
    w->motion = w->motion_left = 0u;
    w->ibis_published = 0u;
    memset(&w->stats, 0, sizeof(w->stats));
    ibis_observer_reset(&w->ibis);
    memset(&w->binary, 0, sizeof(w->binary));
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
        if (w->motion) w->step = w->raw_pending ? GW_RAW_CLOSE : GW_RELEASE;
        else w->step = GW_CLOSE;
        break;
    case GW_IBIS:
        w->step = GW_RELEASE;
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
        if (w->step == GW_IBIS) w->step = GW_RELEASE;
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

static void apply_ibis_drop_policy(GyroClipWriter *w)
{
    if (!w->clip_dropped) return;
    w->ibis.status = IBIS_OBSERVER_REJECT;
    w->ibis.fallback = IBIS_FALLBACK_DROPPED_SAMPLES;
    w->ibis.bias[0] = 0;
    w->ibis.bias[1] = 0;
    w->ibis.bias[2] = 0;
}

static void fill_ibis_observer(const GyroClipWriter *w,
                               FxZ63GyroIbisObserver *out)
{
    memset(out, 0, sizeof(*out));
    out->version = FX_Z63_GYRO_IBIS_VERSION;
    out->status = w->ibis.status;
    out->fallback = w->ibis.fallback;
    out->flags = w->clip_dropped ? FX_Z63_GYRO_IBIS_FLAG_DROPPED_SAMPLES : 0u;
    out->clip_id = w->clip;
    out->samples = w->ibis.samples;
    out->stable_run = w->ibis.stable_run;
    out->rejected = w->ibis.rejected;
    out->dropped = w->clip_dropped;
    out->bias_internal[0] = w->ibis.bias[0];
    out->bias_internal[1] = w->ibis.bias[1];
    out->bias_internal[2] = w->ibis.bias[2];
    out->first_ticks = w->ibis.first_ticks;
    out->last_ticks = w->ibis.last_ticks;
}

/* Format the sidecar header from clip metadata (or fallback 0.001) and start
 * writing the temporary file. */
static void prepare_clip_file(GyroClipWriter *w)
{
    apply_ibis_drop_policy(w);
    const FxZ63GyroClipMeta *m = &w->binary.base.meta;
    gyro_sidecar_header_meta hmeta;
    memset(&hmeta, 0, sizeof(hmeta));
    hmeta.tick_hz = w->clip_tick_hz;
    hmeta.tscale_fs = m->tscale_fs;
    hmeta.gscale_ppb = m->gscale_ppb;
    hmeta.fps_num = m->fps_num;
    hmeta.fps_den = m->fps_den;
    hmeta.sample_rate_hz = m->sample_rate_hz;
    hmeta.scale_flags = m->scale_flags;
    hmeta.dropped = w->clip_dropped;
    hmeta.has_meta = w->has_meta;
    hmeta.ibis = &w->ibis;
    if (w->motion) {
        /* Preserve the original header if optional diagnostics do not fit. */
        if (w->binary.overflow || w->stats.fresh + w->stats.repeated != w->clip_samples)
            w->stats.incomplete = 1u;
        hmeta.packets = &w->stats;
        int length = gyro_sidecar_format_header_ex((char *)w->batch, sizeof(w->batch), &hmeta);
        if (length > 0) {
            memcpy(w->header, w->batch, (size_t)length + 1u);
            w->header_length = (uint32_t)length;
        }
        return;
    }
    gyro_sidecar_stop_plan plan = gyro_sidecar_plan_stop_ex(
        w->path, w->clip_samples, w->start_ticks, w->clip_tick_hz, &hmeta);
    if (plan.status != GYRO_SIDECAR_STOP_READY) {
        note_result(w, &w->results.open_rc, (uint32_t)FX_STATE);
        w->failed = 1u;
        w->step = GW_RELEASE;
        return;
    }
    memcpy(w->temp, plan.temp, sizeof(w->temp));
    memcpy(w->header, plan.header, sizeof(plan.header));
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
            w->binary.base.meta.fps_num = (uint32_t)(fps_packed >> 32);
            w->binary.base.meta.fps_den = (uint32_t)(fps_packed & UINT32_MAX);
            w->binary.base.meta.gscale_ppb = gscale_ppb;
            w->binary.base.meta.sample_rate_hz = sample_rate_hz;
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
    case GW_RAW_HEADER: {
        uint32_t size = sizeof(w->binary.base);
        if (w->motion)
            size = w->binary.result_version ? sizeof(w->binary) : offsetof(GyroMotionHeader, result_version);
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->raw_fd,
                                            &w->binary, size);
        break;
    }
    case GW_RAW_BATCH: {
        const void *data = w->raw_samples;
        uint32_t stride = sizeof(*w->raw_samples);
        if (w->motion == GVR_HISTORY) {
            data = w->packets;
            stride = sizeof(*w->packets);
        } else if (w->motion == GVR_RESULTS) {
            data = w->outputs;
            stride = sizeof(*w->outputs);
        }
        result = fx_sdk_z63_gyro_file_write(client, api, binding, w->raw_fd,
                                            data, w->sample_count * stride);
        break;
    }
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
        if (w->motion == GVR_RESULTS) {
            result = fx_sdk_z63_gyro_clip_results(client, api, binding, w->clip, GYRO_RESULT_BATCH);
            break;
        }
        if (w->motion == GVR_HISTORY) {
            result = fx_sdk_z63_gyro_clip_motion(client, api, binding, w->clip, GYRO_MOTION_BATCH);
            break;
        }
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
    case GW_IBIS: {
        FxZ63GyroIbisObserver state;
        apply_ibis_drop_policy(w);
        fill_ibis_observer(w, &state);
        result = fx_sdk_z63_gyro_ibis_observer(client, api, binding, &state);
        if (result != FX_OK) w->step = GW_RELEASE;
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
            w->binary.base.meta = meta;
            prepare_clip_file(w);
            if (w->step == GW_OPEN) w->step = GW_TIMING;
            return;
        }
    }
    note_result(w, &w->results.open_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = GW_RELEASE;
}

/* Both GVR cursors finish before the raw temporary slot can be reused. */
static void start_binary(GyroClipWriter *w, uint32_t motion)
{
    size_t stem = 0;
    while (w->path[stem]) ++stem;
    stem -= sizeof(".gcsv") - 1u; /* prepare_clip_file validated stem and suffix space */
    memcpy(w->raw_path, w->path, stem);
    memcpy(w->raw_temp, w->path, stem);
    if (motion) {
        memcpy(w->raw_path + stem, ".gvr", sizeof(".gvr"));
        memcpy(w->raw_temp + stem, ".gvt", sizeof(".gvt"));
        memcpy(w->binary.base.magic, w->binary.result_version ? "M6GAVR02" : "M6GAVR01", 8u);
    } else {
        memcpy(w->raw_path + stem, ".graw", sizeof(".graw"));
        memcpy(w->raw_temp + stem, ".grt", sizeof(".grt"));
        memcpy(w->binary.base.magic, "M6GAGRY1", 8u);
    }
    w->motion = motion;
    w->raw = 1u;
    w->raw_fd = FX_Z63_GYRO_HANDLE_ANY;
    w->failed = w->raw_pending = w->sample_count = 0u;
    w->step = motion ? GW_RAW_OPEN : GW_OPEN;
}

static void take_timing(GyroClipWriter *w, const FxServiceReply *reply)
{
    FxZ63GyroClipTiming *t = &w->binary.base.timing;
    if (reply->value[0] == 1u && reply->bytes == sizeof(*t)) {
        memcpy(t, reply->data, sizeof(*t));
        if (t->version == FX_Z63_GYRO_TIMING_VERSION && t->id == w->clip &&
            t->tick_hz == w->clip_tick_hz && (t->flags & FX_Z63_GYRO_TIMING_SAMPLES) &&
            t->first_ticks == w->start_ticks && t->last_ticks >= t->first_ticks &&
            t->last_ticks - t->first_ticks == w->binary.base.meta.duration_ticks) {
            uint32_t rows = (uint32_t)reply->value[2];
            uint32_t lost = (uint32_t)reply->value[3];
            uint32_t results = (uint32_t)(reply->value[2] >> 32);
            uint32_t result_lost = (uint32_t)(reply->value[3] >> 32);
            int v2 = reply->value[1] == FX_Z63_GYRO_MOTION_WITH_RESULTS;
            int v1 = reply->value[1] == FX_Z63_GYRO_MOTION_VERSION && !results && !result_lost;
            if ((v1 || v2) && results <= 16383u && rows <= 65535u &&
                (uint64_t)rows + lost <= 7ull * w->clip_samples &&
                (uint64_t)rows + lost >= w->clip_samples) {
                w->binary.version = (uint32_t)reply->value[1];
                w->binary.stride = sizeof(FxZ63GyroMotionWire);
                w->binary.rows = w->motion_left = rows;
                w->binary.overflow = lost;
                if (v2) {
                    w->binary.result_version = FX_Z63_GYRO_RESULT_VERSION;
                    w->binary.result_stride = sizeof(FxZ63GyroResultWire);
                    w->binary.result_rows = results;
                    w->binary.result_lost = result_lost;
                }
                start_binary(w, GVR_HISTORY);
            } else {
                if (reply->value[1]) note_result(w, &w->results.open_rc, FX_INTEGRITY);
                start_binary(w, 0u);
            }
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

/* Timestamped matches are packet publications, not independent IMU samples.
 * Catch-up history contributes only to the c4..6 point count. */
static void count_motion(gyro_packet_stats *s, const FxZ63GyroMotionWire *p)
{
    uint32_t f = p->flags;
    if (p->index != s->fresh + s->repeated + s->unknown)
        s->incomplete = 1u;
    if (f & GYRO_M_HISTORY) {
        int valid = !(f & (GYRO_M_REPEAT | GYRO_M_GAP | GYRO_M_SNAPSHOT)) &&
            p->stamp > p->previous && p->stamp > s->last_history &&
            (!s->last_history || p->previous == s->last_history) &&
            p->count && p->count <= 5u &&
            (!p->previous || (p->stamp - p->previous) / 8000u == p->count);
        if (p->stamp > s->last_history) s->last_history = p->stamp;
        if (!valid) s->incomplete = 1u;
        else s->points += p->count;
        if (!(f & GYRO_M_PRIMARY)) return;
        if (valid && (f & GYRO_M_MATCH) &&
            !memcmp(p->history[4], p->v + 3, sizeof(s->endpoint))) {
            if (!s->fresh) s->first = p->stamp;
            s->last = p->stamp;
            memcpy(s->endpoint, p->v + 3, sizeof(s->endpoint));
            ++s->fresh;
            return;
        }
    } else if ((f & GYRO_M_REPEAT) && !(f & (GYRO_M_GAP | GYRO_M_SNAPSHOT | GYRO_M_MATCH)) &&
               !p->previous && !p->count && s->last && p->stamp == s->last &&
               s->last_history == s->last && !memcmp(s->endpoint, p->v + 3, sizeof(s->endpoint))) {
        ++s->repeated;
        return;
    }
    ++s->unknown;
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    if (w->motion) {
        int results = w->motion == GVR_RESULTS;
        uint32_t size = results ? sizeof(*w->outputs) : sizeof(*w->packets);
        uint32_t n = reply->bytes / size;
        if (reply->bytes % size || n > (results ? GYRO_RESULT_BATCH : GYRO_MOTION_BATCH) ||
            reply->value[0] != n || n > w->motion_left || (!n && w->motion_left))
            goto malformed;
        if (!n && !results && w->binary.result_version) {
            /* An explicit EOF confirms each section, even if advertised empty. */
            w->motion = GVR_RESULTS;
            w->motion_left = w->binary.result_rows;
            return;
        }
        if (results) {
            memcpy(w->outputs, reply->data, reply->bytes);
            for (uint32_t i = 0u; i < n; ++i) {
                const FxZ63GyroResultWire *p = &w->outputs[i];
                if (p->kind < 1u || p->kind > 3u || p->reserved || p->observed > w->clip_samples ||
                    (p->flags & ~(p->kind == 1u ? 11u : 7u)))
                    goto malformed;
            }
        } else {
            memcpy(w->packets, reply->data, reply->bytes);
            for (uint32_t i = 0u; i < n; ++i) {
                const FxZ63GyroMotionWire *p = &w->packets[i];
                uint32_t ratio = p->flags >> GYRO_M_RATIO_SHIFT;
                if (p->index >= w->clip_samples || p->ticks < w->start_ticks ||
                    p->ticks > w->binary.base.timing.last_ticks ||
                    (ratio && (!w->binary.result_version || ratio > 6u || !(p->flags & GYRO_M_PRIMARY))) ||
                    !(p->flags & (GYRO_M_PRIMARY | GYRO_M_HISTORY)))
                    goto malformed;
                count_motion(&w->stats, p);
                if ((p->flags & GYRO_M_PRIMARY) &&
                    !(p->flags & (GYRO_M_REPEAT | GYRO_M_GAP | GYRO_M_SNAPSHOT)))
                    (void)ibis_observer_push(&w->ibis, p->ticks, p->v);
            }
        }
        w->motion_left -= n;
        w->sample_count = n;
        w->step = n ? GW_RAW_BATCH : GW_RAW_CLOSE;
        return;
    }
    uint32_t stride = w->raw ? sizeof(FxZ63GyroRawWire) : sizeof(FxZ63GyroSampleWire);
    uint32_t count = reply->bytes / stride;
    if (reply->bytes % stride || count > (w->raw ? GYRO_RAW_BATCH : GYRO_WRITER_READ_SAMPLES) ||
        reply->value[0] != count || count > w->clip_samples || (!count && w->clip_samples))
        goto malformed;
    w->clip_samples -= count;
    w->next_sample = 0u;
    w->sample_count = count;
    if (!count) {
        if (w->raw && w->last_ticks != w->binary.base.timing.last_ticks) goto malformed;
        w->step = w->batch_bytes ? GW_BATCH : GW_CLOSE;
        return;
    }
    if (w->raw) {
        memcpy(w->raw_samples, reply->data, reply->bytes);
        for (uint32_t i = 0u; i < count; ++i) {
            if (w->raw_samples[i].reserved) goto malformed;
            (void)ibis_observer_push(&w->ibis, w->raw_samples[i].ticks,
                                     w->raw_samples[i].v);
        }
        w->step = GW_RAW_BATCH;
    } else {
        memcpy(w->samples, reply->data, reply->bytes);
        for (uint32_t i = 0u; i < count; ++i) {
            int16_t channels[6] = {w->samples[i].v[0], w->samples[i].v[1],
                                   w->samples[i].v[2], 0, 0, 0};
            (void)ibis_observer_push(&w->ibis, w->samples[i].ticks, channels);
        }
        fill_batch(w);
    }
    return;
malformed:
    note_result(w, &w->results.write_rc, FX_INTEGRITY);
    w->failed = 1u;
    w->step = w->motion ? GW_RAW_CLOSE : GW_CLOSE;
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
            if (w->motion) start_binary(w, 0u);
            else w->step = w->step == GW_OPEN ? GW_RELEASE : GW_CLOSE;
            return;
        }
        note_result(w, &w->results.open_rc, 0u);
        if (w->step == GW_OPEN) {
            w->fd = value;
            w->step = w->raw ? GW_RAW_OPEN : GW_HEADER;
        } else {
            w->raw_fd = value;
            w->raw_pending = 1u;
            w->step = w->motion ? GW_RAW_HEADER : GW_HEADER;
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
            w->step = w->motion ? GW_RAW_CLOSE : GW_CLOSE;
            return;
        }
        if (w->motion) {
            w->step = GW_SAMPLES;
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
        if (rc || value || (w->motion ? w->motion_left != 0u : !w->rows)) w->failed = 1u;
        if (w->step == GW_CLOSE && w->raw_pending) w->step = GW_RAW_CLOSE;
        else if (w->failed) w->step = w->raw_pending ? GW_RAW_REMOVE : GW_REMOVE_FAILED;
        else w->step = w->raw_pending ? GW_RAW_RENAME : GW_RENAME;
        return;
    case GW_RAW_RENAME:
        /* Commit the lossless file first. Never delete a finished sidecar. */
        if (rc || value) {
            note_result(w, &w->results.commit_rc, rc ? rc : value);
            w->step = GW_RAW_REMOVE;
        } else if (w->motion) {
            prepare_clip_file(w);
            start_binary(w, 0u);
        }
        else w->step = GW_RENAME;
        return;
    case GW_RENAME:
        if (rc || value || w->results.commit_rc == GYRO_SIDECAR_RESULT_NONE)
            note_result(w, &w->results.commit_rc, rc ? rc : value);
        (void)gyro_sidecar_commit_clip(!rc && !value && !w->last_error, &w->clips_done);
        w->step = rc || value ? GW_REMOVE_FAILED : GW_IBIS;
        return;
    case GW_RAW_REMOVE:
        if (rc || value) note_result(w, &w->results.commit_rc, rc ? rc : value);
        if (w->motion) {
            /* Accepted REMOVE relinquishes the temporary even on a card error. */
            if (rc) w->step = GW_RELEASE;
            else start_binary(w, 0u);
        } else w->step = GW_REMOVE_FAILED;
        return;
    case GW_REMOVE_FAILED:
        if (rc || value) note_result(w, &w->results.commit_rc, rc ? rc : value);
        w->step = GW_RELEASE;
        return;
    case GW_IBIS:
        /* Advisory only: an old Port may reject this optional op. */
        if (!rc && reply->bytes == sizeof(FxZ63GyroIbisObserver))
            w->ibis_published = 1u;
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
