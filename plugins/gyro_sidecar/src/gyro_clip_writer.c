#include "gyro_clip_writer.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    GW_POLL = 0,
    GW_REMOVE_TEMP,
    GW_OPEN,
    GW_HEADER,
    GW_SAMPLES,
    GW_BATCH,
    GW_CLOSE,
    GW_REMOVE_FINAL,
    GW_RENAME,
    GW_REMOVE_FAILED,
    GW_RELEASE,
    GW_PUBLISH,
    GW_LATE
};

static void reset_clip(GyroClipWriter *w)
{
    w->step = GW_POLL;
    w->busy_tries = 0u;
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

/* The next name still owed, from late_next on; GYRO_WRITER_LATE_MAX for none. */
static uint32_t late_pick(const GyroClipWriter *w)
{
    for (uint32_t i = 0u; i < GYRO_WRITER_LATE_MAX; ++i) {
        uint32_t at = (w->late_next + i) % GYRO_WRITER_LATE_MAX;
        if (w->late[at].tries)
            return at;
    }
    return GYRO_WRITER_LATE_MAX;
}

/* From wherever the clip is, go to the step that leaves no file open and no
 * temporary file behind. Steps from the close on are simply finished: doing
 * one twice because its reply was lost does no harm. */
static void apply_finish(GyroClipWriter *w)
{
    switch (w->step) {
    case GW_OPEN:
    case GW_HEADER:
    case GW_SAMPLES:
    case GW_BATCH:
        w->failed = w->rows == 0u;
        w->step = GW_CLOSE;
        return;
    case GW_CLOSE:
    case GW_REMOVE_FINAL:
    case GW_RENAME:
    case GW_REMOVE_FAILED:
    case GW_LATE:
        return;
    default:
        w->step = late_pick(w) < GYRO_WRITER_LATE_MAX ? GW_LATE : GW_POLL;
        return;
    }
}

/* The camera does not always find a file of ours while it has the next video
 * open; it does once that video is closed. The rows are all on the card, so
 * keep the file and give it its name later instead of throwing it away. */
static void keep_for_later(GyroClipWriter *w, const FxServiceModule *api)
{
    GyroLateName *slot = &w->late[0];
    for (uint32_t i = 0u; i < GYRO_WRITER_LATE_MAX; ++i) {
        if (!w->late[i].tries) {
            slot = &w->late[i];
            break;
        }
        if (w->ended - w->late[i].number > w->ended - slot->number)
            slot = &w->late[i];
    }
    memcpy(slot->path, w->path, sizeof(slot->path));
    memcpy(slot->temp, w->temp, sizeof(slot->temp));
    slot->number = w->ended;
    slot->tries = GYRO_WRITER_LATE_TRIES;
    w->late_at = api->time_ms + GYRO_WRITER_LATE_MS;
}

static void take_late(GyroClipWriter *w, const FxServiceModule *api, uint32_t rc)
{
    GyroLateName *slot = &w->late[w->late_next];
    w->late_next = (w->late_next + 1u) % GYRO_WRITER_LATE_MAX;
    w->late_at = api->time_ms + GYRO_WRITER_LATE_MS;
    w->step = GW_POLL;
    if (!rc) {
        slot->tries = 0u;
        (void)gyro_sidecar_commit_clip(1, &w->clips_done);
        if (w->ended - slot->number <= GYRO_WRITER_HISTORY)
            w->history[slot->number % GYRO_WRITER_HISTORY].results.commit_rc = 0u;
        ++w->late_done;
        w->step = GW_PUBLISH;
    } else if (w->ending) {
        slot->tries = 0u;    /* the file stays on the card under its first name */
    } else if (w->ended - slot->number > GYRO_WRITER_LATE_MAX) {
        --slot->tries;       /* many recordings later it is not the video any more */
    }
}

void gyro_writer_finish(GyroClipWriter *w, int reply_lost)
{
    w->ending = 1u;
    w->retry_at = 0u;
    if (reply_lost)
        w->in_flight = 0u;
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

static void begin_note(GyroClipWriter *w, const FxZ63GyroClip *clip)
{
    memset(&w->note, 0, sizeof(w->note));
    w->note.samples = clip->samples;
    w->note.dropped = clip->dropped;
    memcpy(w->note.path, clip->path, sizeof(w->note.path) - 1u);
    w->tick_hz = clip->tick_hz;
    w->last_ticks = 0u;
}

static void end_note(GyroClipWriter *w)
{
    w->note.results = w->results;
    w->note.rows = w->rows;
    w->note.span_ms = w->tick_hz >= 1000u ?
        (uint32_t)(w->last_ticks / (w->tick_hz / 1000u)) : 0u;
    w->history[w->ended % GYRO_WRITER_HISTORY] = w->note;
    ++w->ended;
}

/* A finished recording: check what is known about it, then start its file. */
static void begin_clip(GyroClipWriter *w, const FxZ63GyroClip *clip)
{
    reset_clip(w);
    w->clip = clip->id;
    w->start_ticks = clip->start_ticks;
    w->step = GW_RELEASE;
    begin_note(w, clip);
    if (!clip->samples && !clip->dropped)
        return;    /* the camera started and stopped without recording */
    ++w->clips_seen;
    w->last_error = 0u;
    if (clip->path[0])
        ++w->paths_seen;
    if (gyro_sidecar_movie_file(clip->path))
        (void)gyro_sidecar_derive_path(clip->path, w->path, sizeof(w->path));
    gyro_sidecar_stop_plan plan = gyro_sidecar_plan_stop(
        w->path, clip->samples, clip->start_ticks, clip->tick_hz);
    if (plan.status != GYRO_SIDECAR_STOP_READY) {
        note_result(w, &w->results.open_rc, (uint32_t)FX_STATE);
        w->failed = 1u;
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
    publish->video_start_events = w->clips_seen;
    publish->video_end_events = w->clips_seen;
    publish->path_captured = w->paths_seen;
}

int gyro_writer_submit(GyroClipWriter *w, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding)
{
    FxResult result = FX_STATE;
    if (w->step == GW_POLL && !w->ending && api->time_ms >= w->late_at &&
        late_pick(w) < GYRO_WRITER_LATE_MAX)
        w->step = GW_LATE;
    if (w->step != GW_LATE &&
        (api->time_ms < w->retry_at || (w->ending && w->step == GW_POLL)))
        return 0;
    switch (w->step) {
    case GW_POLL:
        result = fx_sdk_z63_gyro_clip_get(client, api, binding);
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
    case GW_REMOVE_FINAL:
        result = fx_sdk_z63_gyro_file_remove(client, api, binding, w->path);
        break;
    case GW_RENAME:
        result = fx_sdk_z63_gyro_file_rename(client, api, binding, w->temp,
                                             w->path);
        break;
    case GW_LATE:
        w->late_next = late_pick(w) % GYRO_WRITER_LATE_MAX;
        result = fx_sdk_z63_gyro_file_rename(client, api, binding,
                                             w->late[w->late_next].temp,
                                             w->late[w->late_next].path);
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
    if (!reply->value[0] || reply->bytes != (uint32_t)sizeof(clip)) {
        w->retry_at = api->time_ms + GYRO_WRITER_POLL_MS;
        return;
    }
    memcpy(&clip, reply->data, sizeof(clip));
    clip.path[sizeof(clip.path) - 1u] = '\0';
    begin_clip(w, &clip);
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
        if (gyro_sidecar_relative_ticks(sample->ticks, w->start_ticks,
                                        &relative)) {
            int line = gyro_sidecar_format_row(
                (char *)w->batch + w->batch_bytes,
                sizeof(w->batch) - w->batch_bytes, relative, axes);
            if (line < 0) {
                w->step = GW_BATCH;
                return;
            }
            w->batch_bytes += (uint32_t)line;
            ++w->pending_rows;
            w->last_ticks = relative;
        }
        ++w->next_sample;
    }
    w->step = GW_SAMPLES;
}

static void take_samples(GyroClipWriter *w, const FxServiceReply *reply)
{
    uint32_t count = reply->bytes / (uint32_t)sizeof(w->samples[0]);
    if (count > GYRO_WRITER_READ_SAMPLES)
        count = GYRO_WRITER_READ_SAMPLES;
    w->next_sample = 0u;
    w->sample_count = count;
    if (!count) {
        w->step = w->batch_bytes ? GW_BATCH : GW_CLOSE;
        return;
    }
    memcpy(w->samples, reply->data, count * (uint32_t)sizeof(w->samples[0]));
    fill_batch(w);
}

/* The Port refused the request. The clip is given up, but never with its file
 * left open. STALE means the Port closed it, as it does when the user switches
 * the feature off: what was written by then stays. */
static void take_refusal(GyroClipWriter *w, const FxServiceModule *api,
                         uint32_t result)
{
    switch (w->step) {
    case GW_POLL:
        w->retry_at = api->time_ms + GYRO_WRITER_RETRY_MS;
        return;
    case GW_REMOVE_TEMP:
        w->step = GW_OPEN;
        return;
    case GW_OPEN:
        note_result(w, &w->results.open_rc, result);
        w->failed = 1u;
        w->step = GW_CLOSE;
        return;
    case GW_HEADER:
    case GW_SAMPLES:
    case GW_BATCH:
        note_result(w, &w->results.write_rc, result);
        w->failed = result != (uint32_t)FX_STALE || w->rows == 0u;
        w->step = GW_CLOSE;
        return;
    case GW_CLOSE:
        w->step = w->failed ? GW_REMOVE_FAILED : GW_REMOVE_FINAL;
        return;
    case GW_REMOVE_FINAL:
        w->step = GW_RENAME;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, result);
        w->step = GW_REMOVE_FAILED;
        return;
    case GW_LATE:
        take_late(w, api, result);
        return;
    case GW_REMOVE_FAILED:
        w->step = GW_RELEASE;
        return;
    case GW_RELEASE:
        end_note(w);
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
    case GW_REMOVE_TEMP:
        w->step = GW_OPEN;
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
        w->step = w->failed || value ? GW_REMOVE_FAILED : GW_REMOVE_FINAL;
        return;
    case GW_REMOVE_FINAL:
        w->step = GW_RENAME;
        return;
    case GW_RENAME:
        note_result(w, &w->results.commit_rc, value);
        (void)gyro_sidecar_commit_clip(value == 0u, &w->clips_done);
        w->step = GW_RELEASE;
        if (value && w->ending)
            w->step = GW_REMOVE_FAILED;
        else if (value)
            keep_for_later(w, api);
        return;
    case GW_LATE:
        take_late(w, api, value);
        return;
    case GW_REMOVE_FAILED:
        w->step = GW_RELEASE;
        return;
    case GW_RELEASE:
        end_note(w);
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
