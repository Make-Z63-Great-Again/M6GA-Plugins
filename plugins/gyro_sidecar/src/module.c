#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "movie_trace_runtime.h"

#define MT_RETRY_MS 250u

static const char *const gyro_sidecar_services[] = {
    "camera.video.movie_trace",
    "camera.motion.gyro",
    "card.files",
    "z63.menu",
    "z63.gate",
};

enum {
    MT_OPEN = 1,
    MT_STATUS,
    MT_SET,
    MT_COMMAND,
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

static int stop_step(const FxServiceModule *api)
{
    if (phase == 999u) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            binding = 0u;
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
        }
        stop_phase = 0u;
        phase = 0u;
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
    if (pending.want_set) return queue_set(api);
    if (pending.want_command) return queue_command(api);
    return queue_status(api);
}
