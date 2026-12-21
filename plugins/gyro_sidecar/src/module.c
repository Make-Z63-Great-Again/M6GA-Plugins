#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_sidecar_policy.h"
#include "movie_trace_runtime.h"

#define MT_RETRY_MS 250u

static const char *const gyro_sidecar_services[] = {
    "camera.video.movie_trace",
    "camera.motion.gyro",
};

enum {
    MT_OPEN = 1,
    MT_STATUS,
    MT_SET,
    MT_COMMAND,
    GY_OPEN = 20,
    GY_STATUS,
    GY_PATH,
    GY_REMOVE_TEMP,
    GY_FILE_OPEN,
    GY_WRITE_HEADER,
    GY_SAMPLE,
    GY_WRITE_BATCH,
    GY_FILE_CLOSE,
    GY_REMOVE_FINAL,
    GY_REMOVE_FAILED,
    GY_RENAME,
    GY_PUBLISH,
    GY_CLIP_DONE,
    GY_CLOSE_BINDING,
};

static FxSdkClient client;
static uint64_t binding;
static uint64_t retry_at;
static uint32_t owner, generation, session_ready;
static uint32_t phase;
static uint32_t status_revision;
static uint32_t stopping, stopped, stop_phase;
static GyroMovieTraceState movie;
static GyroMovieTraceAction pending;
static uint64_t gyro_binding;
static FxZ63GyroStatus gyro;
static uint32_t next_gyro = 1u;
static uint32_t gyro_was_live, gyro_need_clip;
static uint32_t gyro_last_path_sequence;
static char gyro_video_path[GYRO_SIDECAR_MOVIE_PATH_MAX];
static char gyro_path[GYRO_SIDECAR_PATH_MAX];
static char gyro_temp[GYRO_SIDECAR_PATH_MAX];
static char gyro_header[GYRO_SIDECAR_HEADER_MAX];
static uint32_t gyro_header_length;
static uint32_t gyro_fd, gyro_fd_open, gyro_clip_ready;
static uint32_t gyro_rows, gyro_pending_rows, gyro_clips_done;
static uint32_t gyro_last_error, gyro_start_events, gyro_end_events, gyro_path_captured;
static uint32_t gyro_fail;
static gyro_sidecar_clip_results gyro_clip;
static uint8_t gyro_batch[FX_Z63_GYRO_WRITE_BYTES];
static uint32_t gyro_batch_bytes;
static uint32_t gyro_publish_then_clip;

static void zero_bytes(void *out, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)out;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

static void reset_session(const FxServiceModule *api)
{
    zero_bytes(&client, (uint32_t)sizeof(client));
    zero_bytes(&pending, (uint32_t)sizeof(pending));
    binding = 0u;
    retry_at = 0u;
    owner = api->owner;
    generation = api->generation;
    session_ready = 1u;
    phase = 0u;
    status_revision = 0u;
    stopping = stopped = stop_phase = 0u;
    gyro_movie_trace_reset(&movie);
    gyro_binding = 0u;
    zero_bytes(&gyro, (uint32_t)sizeof(gyro));
    next_gyro = 1u;
    gyro_was_live = gyro_need_clip = 0u;
    gyro_last_path_sequence = 0u;
    gyro_video_path[0] = '\0';
    gyro_path[0] = '\0';
    gyro_temp[0] = '\0';
    gyro_header[0] = '\0';
    gyro_header_length = gyro_fd = gyro_fd_open = gyro_clip_ready = 0u;
    gyro_rows = gyro_pending_rows = gyro_clips_done = 0u;
    gyro_last_error = gyro_start_events = gyro_end_events = gyro_path_captured = 0u;
    gyro_fail = gyro_batch_bytes = gyro_publish_then_clip = 0u;
    zero_bytes(&gyro_clip, (uint32_t)sizeof(gyro_clip));
    gyro_clip = gyro_sidecar_clip_results_begin();
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms)
{
    retry_at = api->time_ms > UINT64_MAX - delay_ms
        ? UINT64_MAX : api->time_ms + delay_ms;
    phase = 0u;
}

static void clear_pending(void)
{
    zero_bytes(&pending, (uint32_t)sizeof(pending));
}

static int queue_open(const FxServiceModule *api)
{
    FxResult result = fx_sdk_open(&client, api, FX_Z63_MOVIE_TRACE_BINDING,
                                  FX_Z63_MOVIE_TRACE_VERSION);
    if (result != FX_OK) return (int)result;
    phase = MT_OPEN;
    return 0;
}

static int queue_status(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_movie_trace_status(&client, api, binding);
    if (result != FX_OK) return (int)result;
    phase = MT_STATUS;
    return 0;
}

static int queue_set(const FxServiceModule *api)
{
    pending.set.revision = status_revision;
    FxResult result = fx_sdk_z63_movie_trace_set(&client, api, binding,
                                                 &pending.set);
    if (result != FX_OK) return (int)result;
    phase = MT_SET;
    return 0;
}

static int queue_command(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_movie_trace_command(
        &client, api, binding, pending.command.flush_request,
        pending.command.stop_request);
    if (result != FX_OK) return (int)result;
    phase = MT_COMMAND;
    return 0;
}

static int queue_gyro_open(const FxServiceModule *api)
{
    FxResult result = fx_sdk_open(&client, api, FX_Z63_GYRO_BINDING,
                                  FX_Z63_GYRO_VERSION);
    if (result != FX_OK) return (int)result;
    phase = GY_OPEN;
    return 0;
}

static int queue_gyro_status(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_status_v2(&client, api, gyro_binding);
    if (result != FX_OK) return (int)result;
    phase = GY_STATUS;
    return 0;
}

static int queue_gyro_path(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_video_path(&client, api, gyro_binding);
    if (result != FX_OK) return (int)result;
    phase = GY_PATH;
    return 0;
}

static int queue_gyro_remove(const FxServiceModule *api, const char *path,
                             uint32_t next_phase)
{
    FxResult result = fx_sdk_z63_gyro_file_remove(
        &client, api, gyro_binding, path);
    if (result != FX_OK) return (int)result;
    phase = next_phase;
    return 0;
}

static int queue_gyro_open_file(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_file_open(
        &client, api, gyro_binding, gyro_temp, 0x302u, 0u);
    if (result != FX_OK) return (int)result;
    phase = GY_FILE_OPEN;
    return 0;
}

static int queue_gyro_write(const FxServiceModule *api, const void *data,
                            uint32_t bytes, uint32_t next_phase)
{
    FxResult result = fx_sdk_z63_gyro_file_write(
        &client, api, gyro_binding, gyro_fd, data, bytes);
    if (result != FX_OK) return (int)result;
    phase = next_phase;
    return 0;
}

static int queue_gyro_sample(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_samples(&client, api, gyro_binding, 12u);
    if (result != FX_OK) return (int)result;
    phase = GY_SAMPLE;
    return 0;
}

static int queue_gyro_close_file(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_file_close(
        &client, api, gyro_binding, gyro_fd);
    if (result != FX_OK) return (int)result;
    phase = GY_FILE_CLOSE;
    return 0;
}

static int queue_gyro_rename(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_file_rename(
        &client, api, gyro_binding, gyro_temp, gyro_path);
    if (result != FX_OK) return (int)result;
    phase = GY_RENAME;
    return 0;
}

static uint32_t gyro_result(uint32_t *slot, uint32_t rc)
{
    gyro_last_error = gyro_sidecar_record_io_result(slot, gyro_last_error, rc);
    return gyro_last_error;
}

static void gyro_publish_fields(FxZ63GyroPublish *publish, uint32_t recording)
{
    zero_bytes(publish, (uint32_t)sizeof(*publish));
    publish->clips_done = gyro_clips_done;
    publish->rows = gyro_rows;
    publish->recording = recording;
    publish->last_error = gyro_last_error;
    publish->open_rc = gyro_clip.open_rc;
    publish->write_rc = gyro_clip.write_rc;
    publish->close_rc = gyro_clip.close_rc;
    publish->commit_rc = gyro_clip.commit_rc;
    publish->video_start_events = gyro_start_events;
    publish->video_end_events = gyro_end_events;
    publish->path_captured = gyro_path_captured;
    publish->last_movie_state = gyro.last_movie_state;
    publish->last_live = gyro_was_live;
    publish->route_installed = gyro.route_installed;
}

static int queue_gyro_publish(const FxServiceModule *api, uint32_t recording)
{
    FxZ63GyroPublish publish;
    gyro_publish_fields(&publish, recording);
    FxResult result = fx_sdk_z63_gyro_publish(
        &client, api, gyro_binding, &publish);
    if (result != FX_OK) return (int)result;
    phase = GY_PUBLISH;
    return 0;
}

static int queue_gyro_clip_done(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_gyro_clip_done(&client, api, gyro_binding);
    if (result != FX_OK) return (int)result;
    phase = GY_CLIP_DONE;
    return 0;
}

static int handle_open(const FxServiceModule *api, const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : MT_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    binding = reply->value[0];
    phase = 0u;
    return 0;
}

static int continue_pending(const FxServiceModule *api)
{
    if (pending.want_set) return queue_set(api);
    if (pending.want_command) return queue_command(api);
    next_gyro = 1u;
    schedule(api, 0u);
    return 0;
}

static int handle_status(const FxServiceModule *api, const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        gyro_movie_trace_reset(&movie);
        clear_pending();
        schedule(api, reply->result == FX_BUSY ? 50u : MT_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63MovieTraceStatus))
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    FxZ63MovieTraceStatus status;
    zero_bytes(&status, (uint32_t)sizeof(status));
    for (uint32_t i = 0u; i < sizeof(status); ++i)
        ((uint8_t *)&status)[i] = reply->data[i];
    if (!status.revision) return (int)FX_INTEGRITY;
    status_revision = status.revision;
    clear_pending();
    (void)gyro_movie_trace_step(&movie, &status, &pending);
    if (pending.want_set) return queue_set(api);
    if (pending.want_command) return queue_command(api);
    next_gyro = 1u;
    schedule(api, 0u);
    return 0;
}

static int handle_set(const FxServiceModule *api, const FxServiceReply *reply)
{
    if (reply->result == FX_OK) {
        pending.want_set = 0u;
        return continue_pending(api);
    }
    if (reply->result == FX_BUSY) {
        schedule(api, 50u);
        return 0;
    }
    if (reply->result == FX_STALE) {
        clear_pending();
        schedule(api, 0u);
        return 0;
    }
    gyro_movie_trace_reset(&movie);
    clear_pending();
    schedule(api, reply->result == FX_CAPABILITY ||
        reply->result == FX_INTERRUPTED ? MT_RETRY_MS : 50u);
    return 0;
}

static int handle_command(const FxServiceModule *api, const FxServiceReply *reply)
{
    if (reply->result == FX_OK) {
        pending.want_command = 0u;
        next_gyro = 1u;
        schedule(api, 0u);
        return 0;
    }
    if (reply->result == FX_BUSY) {
        schedule(api, 50u);
        return 0;
    }
    pending.want_command = 0u;
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        gyro_movie_trace_reset(&movie);
        clear_pending();
        schedule(api, MT_RETRY_MS);
        return 0;
    }
    schedule(api, 50u);
    return 0;
}

static void gyro_reset_clip_local(void)
{
    gyro_need_clip = 0u;
    gyro_clip_ready = 0u;
    gyro_fail = 0u;
    gyro_fd_open = 0u;
    gyro_rows = 0u;
    gyro_pending_rows = 0u;
    gyro_batch_bytes = 0u;
    gyro_video_path[0] = '\0';
    gyro_path[0] = '\0';
    gyro_temp[0] = '\0';
    gyro_header[0] = '\0';
    gyro_header_length = 0u;
    gyro_clip = gyro_sidecar_clip_results_begin();
}

static int gyro_transport_error(const FxServiceModule *api,
                                const FxServiceReply *reply)
{
    if (reply->result == FX_OK) return 0;
    gyro_reset_clip_local();
    gyro_was_live = 0u;
    next_gyro = 0u;
    schedule(api, reply->result == FX_BUSY ? 50u : MT_RETRY_MS);
    return 1;
}

static int gyro_continue(const FxServiceModule *api)
{
    if (!gyro_need_clip) {
        next_gyro = 0u;
        schedule(api, 0u);
        return 0;
    }
    if (!gyro_path[0] && gyro_video_path[0] &&
        gyro_sidecar_movie_file(gyro_video_path))
        (void)gyro_sidecar_derive_path(gyro_video_path, gyro_path, sizeof(gyro_path));
    if (!gyro_clip_ready) {
        gyro_sidecar_stop_plan plan = gyro_sidecar_plan_stop(
            gyro_path, gyro.ring_count, gyro.start_ticks, gyro.tick_hz);
        if (plan.status != GYRO_SIDECAR_STOP_READY) {
            (void)gyro_result(&gyro_clip.open_rc, FX_STATE);
            gyro_fail = 1u;
            return queue_gyro_publish(api, 0u);
        }
        for (uint32_t i = 0u; i < sizeof(gyro_path); ++i)
            gyro_path[i] = plan.path[i];
        for (uint32_t i = 0u; i < sizeof(gyro_temp); ++i)
            gyro_temp[i] = plan.temp[i];
        for (uint32_t i = 0u; i < sizeof(gyro_header); ++i)
            gyro_header[i] = plan.header[i];
        gyro_header_length = plan.header_length;
        gyro_clip_ready = 1u;
        return queue_gyro_remove(api, gyro_temp, GY_REMOVE_TEMP);
    }
    next_gyro = 0u;
    schedule(api, 0u);
    return 0;
}

static int gyro_after_path(const FxServiceModule *api)
{
    gyro_path[0] = '\0';
    if (gyro_sidecar_movie_file(gyro_video_path))
        (void)gyro_sidecar_derive_path(
            gyro_video_path, gyro_path, sizeof(gyro_path));
    return gyro_continue(api);
}

static int handle_gyro_status(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    if (reply->bytes != (uint32_t)sizeof(gyro))
        return (int)FX_INTEGRITY;
    zero_bytes(&gyro, (uint32_t)sizeof(gyro));
    for (uint32_t i = 0u; i < sizeof(gyro); ++i)
        ((uint8_t *)&gyro)[i] = reply->data[i];
    gyro_sidecar_tick_events events =
        gyro_sidecar_tick_events_for(gyro.movie_state, gyro_was_live);
    gyro_was_live = events.live;
    if (events.started) {
        ++gyro_start_events;
        gyro_reset_clip_local();
        gyro_last_error = 0u;
    }
    if (events.ended) {
        ++gyro_end_events;
        gyro_need_clip = 1u;
    }
    if (gyro.path_sequence != gyro_last_path_sequence)
        return queue_gyro_path(api);
    return gyro_continue(api);
}

static int handle_gyro_path(const FxServiceModule *api,
                            const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    if (reply->bytes != GYRO_SIDECAR_MOVIE_PATH_MAX)
        return (int)FX_INTEGRITY;
    for (uint32_t i = 0u; i < GYRO_SIDECAR_MOVIE_PATH_MAX; ++i)
        gyro_video_path[i] = (char)reply->data[i];
    gyro_video_path[GYRO_SIDECAR_MOVIE_PATH_MAX - 1u] = '\0';
    gyro_last_path_sequence = (uint32_t)reply->value[0];
    return gyro_after_path(api);
}

static int handle_gyro_remove(const FxServiceModule *api,
                              const FxServiceReply *reply, uint32_t next_phase)
{
    if (gyro_transport_error(api, reply)) return 0;
    if (next_phase == GY_REMOVE_TEMP) return queue_gyro_open_file(api);
    if (next_phase == GY_REMOVE_FINAL) return queue_gyro_rename(api);
    return queue_gyro_publish(api, 0u);
}

static int handle_gyro_file_open(const FxServiceModule *api,
                                 const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    int32_t fd = (int32_t)(uint32_t)reply->value[0];
    if (fd < 0) {
        (void)gyro_result(&gyro_clip.open_rc, (uint32_t)fd);
        gyro_fail = 1u;
        return queue_gyro_publish(api, 0u);
    }
    gyro_fd = (uint32_t)fd;
    gyro_fd_open = 1u;
    (void)gyro_result(&gyro_clip.open_rc, 0u);
    return queue_gyro_write(api, gyro_header, gyro_header_length,
                            GY_WRITE_HEADER);
}

static int handle_gyro_write_header(const FxServiceModule *api,
                                    const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    uint32_t rc = (uint32_t)reply->value[0];
    if (rc != 0u) {
        (void)gyro_result(&gyro_clip.write_rc, rc);
        gyro_fail = 1u;
        return queue_gyro_close_file(api);
    }
    (void)gyro_result(&gyro_clip.write_rc, 0u);
    return queue_gyro_sample(api);
}

static int handle_gyro_sample(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    if ((reply->bytes % (uint32_t)sizeof(FxZ63GyroSampleWire)) != 0u ||
        reply->bytes > 12u * (uint32_t)sizeof(FxZ63GyroSampleWire))
        return (int)FX_INTEGRITY;
    uint32_t count = reply->bytes / (uint32_t)sizeof(FxZ63GyroSampleWire);
    if (!count) return queue_gyro_close_file(api);
    gyro_batch_bytes = 0u;
    gyro_pending_rows = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63GyroSampleWire sample;
        const uint8_t *p = reply->data + i * (uint32_t)sizeof(sample);
        zero_bytes(&sample, (uint32_t)sizeof(sample));
        for (uint32_t b = 0u; b < sizeof(sample); ++b)
            ((uint8_t *)&sample)[b] = p[b];
        uint64_t sample_ticks = sample.ticks;
        if (sample_ticks < gyro.start_ticks) continue;
        uint64_t relative = 0u;
        if (!gyro_sidecar_relative_ticks(sample_ticks, gyro.start_ticks, &relative))
            continue;
        int16_t axes[6] = {
            sample.v[0], sample.v[1], sample.v[2], 0, 0, 0,
        };
        int line = gyro_sidecar_format_row(
            (char *)(gyro_batch + gyro_batch_bytes),
            FX_Z63_GYRO_WRITE_BYTES - gyro_batch_bytes,
            relative, axes);
        if (line < 0) {
            (void)gyro_result(&gyro_clip.write_rc, FX_BOUNDS);
            gyro_fail = 1u;
            return queue_gyro_close_file(api);
        }
        gyro_batch_bytes += (uint32_t)line;
        ++gyro_pending_rows;
    }
    if (!gyro_batch_bytes) return queue_gyro_sample(api);
    return queue_gyro_write(api, gyro_batch, gyro_batch_bytes, GY_WRITE_BATCH);
}

static int handle_gyro_write_batch(const FxServiceModule *api,
                                   const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    uint32_t rc = (uint32_t)reply->value[0];
    if (rc != 0u) {
        (void)gyro_result(&gyro_clip.write_rc, rc);
        gyro_fail = 1u;
        return queue_gyro_close_file(api);
    }
    gyro_rows += gyro_pending_rows;
    gyro_pending_rows = 0u;
    (void)gyro_result(&gyro_clip.write_rc, 0u);
    return queue_gyro_sample(api);
}

static int handle_gyro_close(const FxServiceModule *api,
                             const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    uint32_t closed = (uint32_t)reply->value[0];
    gyro_fd_open = 0u;
    (void)gyro_result(&gyro_clip.close_rc, closed);
    if (gyro_fail || closed != 0u)
        return queue_gyro_remove(api, gyro_temp, GY_REMOVE_FAILED);
    return queue_gyro_remove(api, gyro_path, GY_REMOVE_FINAL);
}

static int handle_gyro_rename(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    uint32_t renamed = (uint32_t)reply->value[0];
    (void)gyro_result(&gyro_clip.commit_rc, renamed);
    if (renamed != 0u) {
        (void)gyro_sidecar_commit_clip(0, &gyro_clips_done);
        return queue_gyro_remove(api, gyro_temp, GY_REMOVE_FAILED);
    }
    (void)gyro_sidecar_commit_clip(1, &gyro_clips_done);
    return queue_gyro_publish(api, 0u);
}

static int handle_gyro_publish(const FxServiceModule *api,
                               const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    return queue_gyro_clip_done(api);
}

static int handle_gyro_clip_done(const FxServiceModule *api,
                                 const FxServiceReply *reply)
{
    if (gyro_transport_error(api, reply)) return 0;
    uint32_t last_sequence = gyro.path_sequence;
    gyro_reset_clip_local();
    gyro_last_path_sequence = last_sequence;
    next_gyro = 0u;
    schedule(api, 0u);
    return 0;
}

static int handle_gyro_open(const FxServiceModule *api,
                            const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : MT_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    gyro_binding = reply->value[0];
    next_gyro = 1u;
    schedule(api, 0u);
    return 0;
}

static int stop_step(const FxServiceModule *api)
{
    if (phase == 999u) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            binding = gyro_binding = 0u;
            phase = 999u;
            stopped = 1u;
            return 0;
        }
        if (stop_phase == 1u) {
            FxResult closed = fx_sdk_platform(
                &client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
            if (closed == FX_OK) {
                stop_phase = 2u;
                phase = 2u;
                return 0;
            }
            binding = 0u;
        } else if (stop_phase == 2u) {
            binding = 0u;
        } else if (stop_phase == 3u) {
            gyro_binding = 0u;
        }
        stop_phase = 0u;
        phase = 0u;
    }
    if (!binding && gyro_binding) {
        FxResult result = fx_sdk_platform(
            &client, api, FX_BIND_CLOSE, gyro_binding, 0u, 0u, 0, 0u);
        if (result == FX_OK) {
            stop_phase = 3u;
            phase = 3u;
            return 0;
        }
        gyro_binding = 0u;
    }
    if (!binding) {
        stopped = 1u;
        phase = 999u;
        return 0;
    }
    if (stop_phase == 0u) {
        FxResult result = fx_sdk_z63_movie_trace_clear(&client, api, binding);
        if (result != FX_OK) {
            binding = 0u;
            stopped = 1u;
            phase = 999u;
            return 0;
        }
        stop_phase = 1u;
        phase = 1u;
        return 0;
    }
    if (stop_phase == 1u) {
        FxResult result = fx_sdk_platform(
            &client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
        if (result != FX_OK) {
            binding = 0u;
            stopped = 1u;
            phase = 999u;
            return 0;
        }
        stop_phase = 2u;
        phase = 2u;
        return 0;
    }
    return 0;
}

static int step_reply(const FxServiceModule *api)
{
    FxServiceReply reply;
    FxResult taken = fx_sdk_take(&client, api, &reply);
    if (taken == FX_BUSY) return 0;
    if (taken != FX_OK) return (int)taken;
    switch (phase) {
    case MT_OPEN: return handle_open(api, &reply);
    case MT_STATUS: return handle_status(api, &reply);
    case MT_SET: return handle_set(api, &reply);
    case MT_COMMAND: return handle_command(api, &reply);
    case GY_OPEN: return handle_gyro_open(api, &reply);
    case GY_STATUS: return handle_gyro_status(api, &reply);
    case GY_PATH: return handle_gyro_path(api, &reply);
    case GY_REMOVE_TEMP:
        return handle_gyro_remove(api, &reply, GY_REMOVE_TEMP);
    case GY_REMOVE_FINAL:
        return handle_gyro_remove(api, &reply, GY_REMOVE_FINAL);
    case GY_REMOVE_FAILED:
        return handle_gyro_remove(api, &reply, GY_REMOVE_FAILED);
    case GY_FILE_OPEN: return handle_gyro_file_open(api, &reply);
    case GY_WRITE_HEADER: return handle_gyro_write_header(api, &reply);
    case GY_SAMPLE: return handle_gyro_sample(api, &reply);
    case GY_WRITE_BATCH: return handle_gyro_write_batch(api, &reply);
    case GY_FILE_CLOSE: return handle_gyro_close(api, &reply);
    case GY_RENAME: return handle_gyro_rename(api, &reply);
    case GY_PUBLISH: return handle_gyro_publish(api, &reply);
    case GY_CLIP_DONE: return handle_gyro_clip_done(api, &reply);
    default:
        schedule(api, MT_RETRY_MS);
        return 0;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    (void)gyro_sidecar_services;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!session_ready || owner != api->owner || generation != api->generation)
        reset_session(api);
    if (api->event == FX_EVENT_STOP) stopping = 1u;
    if (stopping) return stop_step(api);
    if (stopped) return 0;
    if (client.pending) return step_reply(api);
    if (api->time_ms < retry_at) return 0;
    if (!binding) return queue_open(api);
    if (!gyro_binding) return queue_gyro_open(api);
    if (pending.want_set) return queue_set(api);
    if (pending.want_command) return queue_command(api);
    if (next_gyro) {
        next_gyro = 0u;
        return queue_gyro_status(api);
    }
    return queue_status(api);
}
