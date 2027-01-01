#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_clip_writer.h"
#include "gyro_sidecar_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "gyroside.gate",
    .gate_id = "gyro_gcsv",
    .place = FX_Z63_MENU_PLACE_CAT_VIDEO,
    .order = 10,
    .title_zh = u"动作数据导出",
    .title_en = u"Gyro sidecar",
    .help_zh = u"录像时记录机身抖动数据，便于后期增稳。",
    .help_en = u"Save gyro data for video.",
};

/*
 * Portable Z6III C2.01 gyro sidecar adapter.
 *
 * Policy decisions stay in gyro_sidecar_policy.c. All runtime effects go
 * through copied FxModuleServices requests:
 *   camera.motion.gyro  v1 status, recordings and the .graw file
 *   card.files          v1 provider query
 *   z63.menu            v1 row registration/show/dispatch
 *   z63.gate            v1 GET/SET/PERSIST
 *
 * GET reports effective switch state. The Port guards file operations and
 * gate persistence until APP_READY. On unload the bindings are closed,
 * so the Port rolls back to stock operation; the switch stays as the user set
 * it and is not saved as off.
 */

#define GYRO_FEATURE_ID 5u
#define GYRO_MOTION_BINDING "camera.motion.gyro"
#define GYRO_CARD_BINDING "card.files"
#define GYRO_MOTION_VERSION 1u
#define GYRO_CARD_VERSION 1u
#define GYRO_MOTION_STATUS_OP 0u
#define GYRO_BUSY_RETRY_MS 33u
/* A clip takes thousands of requests: the switch and the menu get a turn
 * after this many. */
#define GYRO_WRITER_TURNS 16u

_Static_assert(FX_Z63_MENU_VERSION == 1u, "gyro menu ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "gyro gate ABI");
_Static_assert(FX_SDK_FILES == (1u << 18), "gyro file capability");

enum {
    GY_OP_IDLE = 0,
    GY_OP_OPEN_GATE,
    GY_OP_OPEN_MENU,
    GY_OP_OPEN_CARD,
    GY_OP_OPEN_MOTION,
    GY_OP_GATE_GET,
    GY_OP_MENU_REGISTER,
    GY_OP_MENU_SHOW,
    GY_OP_MENU_DISPATCH,
    GY_OP_GATE_SET,
    GY_OP_CARD_QUERY,
    GY_OP_MOTION_STATUS,
    GY_OP_WRITER,
    GY_OP_CLOSE_MOTION,
    GY_OP_CLOSE_CARD,
    GY_OP_WAIT,
    GY_OP_STOP_WRITER,
    GY_OP_STOP_MENU,
    GY_OP_STOP_HIDE,
    GY_OP_STOP_UNREGISTER,
    GY_OP_STOP_CLOSE_MOTION,
    GY_OP_STOP_CLOSE_CARD,
    GY_OP_STOP_CLOSE_MENU,
    GY_OP_STOP_CLOSE_GATE,
    GY_OP_STOP_FINISH,
    GY_OP_STOP_DRAIN,
    GY_OP_STOPPED
};

enum {
    GY_STOP_WRITER = 1,
    GY_STOP_MENU,
    GY_STOP_HIDE,
    GY_STOP_UNREGISTER,
    GY_STOP_CLOSE_MOTION,
    GY_STOP_CLOSE_CARD,
    GY_STOP_CLOSE_MENU,
    GY_STOP_CLOSE_GATE,
    GY_STOP_DONE,
    GY_STOP_DRAIN
};

typedef struct {
    FxSdkClient client;
    GyroClipWriter writer;
    uint32_t writer_turns;
    gyro_sidecar_capture capture;
    gyro_sidecar_clip_results clip_results;
    char clip_path[GYRO_SIDECAR_PATH_MAX];
    char status_text[GYRO_SIDECAR_PATH_MAX];
    uint64_t gate_binding;
    uint64_t menu_binding;
    uint64_t card_binding;
    uint64_t motion_binding;
    uint64_t clip_origin;
    uint32_t owner;
    uint32_t generation;
    uint32_t op;
    uint32_t resume_op;
    uint32_t after_motion_op;
    uint32_t stop_step;
    uint32_t retry_at_ms;
    uint32_t motion_retry_at_ms;
    uint32_t status_delay;
    uint32_t menu_handle;
    uint32_t menu_visible;
    uint32_t menu_desired;
    uint32_t menu_sent;
    uint32_t gate_set_value;
    uint32_t pending_gate_set;
    uint32_t ready;
    uint32_t setup_done;
    uint32_t gate_on;
    uint32_t enabled;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t close_motion;
    uint32_t card_checked;
    uint32_t card_available;
    uint32_t clip_samples;
    uint32_t clip_tick_hz;
    uint32_t file_open;
    uint32_t clips_done;
    uint32_t rows;
    uint32_t port_recording;
    uint32_t last_error;
    uint32_t was_live;
    uint32_t stop_status;
} GyroRuntime;

static GyroRuntime gyro;

static void zero_bytes(void *destination, uint32_t bytes)
{
    uint8_t *out = (uint8_t *)destination;
    for (uint32_t i = 0u; i < bytes; ++i)
        out[i] = 0u;
}

static void copy_bytes(void *destination, const void *source, uint32_t bytes)
{
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (uint32_t i = 0u; i < bytes; ++i)
        out[i] = in[i];
}

static void copy_text(char *out, uint32_t capacity, const char *text)
{
    if (!out || !capacity)
        return;
    uint32_t pos = 0u;
    if (text) {
        while (text[pos] && pos + 1u < capacity) {
            out[pos] = text[pos];
            ++pos;
        }
    }
    out[pos] = '\0';
}

static uint32_t now_ms(const FxServiceModule *api)
{
    return (uint32_t)api->time_ms;
}

static void mark_unavailable(void)
{
    gyro_sidecar_status_reply status =
        gyro_sidecar_status_from_reply(0, 0, 0u);
    if (gyro_sidecar_format_status_text(
            gyro.status_text, sizeof(gyro.status_text), &status) < 0)
        copy_text(gyro.status_text, sizeof(gyro.status_text),
                  "Gyro status unavailable");
}

static void reset_runtime(const FxServiceModule *api)
{
    zero_bytes(&gyro, (uint32_t)sizeof(gyro));
    gyro.owner = api->owner;
    gyro.generation = api->generation;
    gyro.op = GY_OP_IDLE;
    gyro.clip_origin = UINT64_MAX;
    gyro.menu_sent = UINT32_MAX;
    gyro_sidecar_capture_init(&gyro.capture);
    gyro.clip_results = gyro_sidecar_clip_results_begin();
    gyro_writer_reset(&gyro.writer);
    mark_unavailable();
}

static void begin_wait(uint32_t resume_op, uint32_t at_ms)
{
    gyro.resume_op = resume_op;
    gyro.retry_at_ms = at_ms;
    gyro.op = GY_OP_WAIT;
}

static void apply_enabled(void)
{
    gyro_sidecar_enable_plan plan =
        gyro_sidecar_plan_enable(1, gyro.ready, gyro.enabled,
                                 gyro.port_recording || gyro.file_open);
    if (!plan.enabled)
        return;
    gyro.enabled = plan.enabled;
    gyro_writer_start(&gyro.writer);
    if (plan.reset_capture)
        gyro_sidecar_capture_reset(&gyro.capture);
    if (plan.clear_path) {
        gyro.clip_path[0] = '\0';
        gyro.clip_samples = 0u;
        gyro.clip_origin = UINT64_MAX;
        gyro.clip_tick_hz = 0u;
    }
    if (plan.reset_clip_results)
        gyro.clip_results = gyro_sidecar_clip_results_begin();
    gyro.status_delay = 0u;
    gyro.motion_retry_at_ms = 0u;
    gyro.card_checked = 0u;
}

static void apply_disabled(void)
{
    gyro_sidecar_enable_plan plan =
        gyro_sidecar_plan_enable(0, gyro.ready, gyro.enabled,
                                 gyro.port_recording || gyro.file_open);
    gyro.enabled = plan.enabled;
    gyro_writer_finish(&gyro.writer, 0);
    if (plan.close_recording) {
        gyro_sidecar_stop_plan stop = gyro_sidecar_plan_stop(
            gyro.clip_path, gyro.clip_samples, gyro.clip_origin,
            gyro.clip_tick_hz);
        gyro.stop_status = (uint32_t)stop.status;
    }
    if (plan.reset_capture)
        gyro_sidecar_capture_reset(&gyro.capture);
    if (plan.clear_path) {
        gyro.clip_path[0] = '\0';
        gyro.clip_samples = 0u;
        gyro.clip_origin = UINT64_MAX;
        gyro.clip_tick_hz = 0u;
        gyro.file_open = 0u;
    }
    if (plan.disarm_hook)
        gyro.close_motion = 1u;
    gyro.status_delay = 0u;
    gyro.port_recording = 0u;
    gyro.was_live = 0u;
    mark_unavailable();
}

static void handle_open_reply(const FxServiceReply *reply, uint64_t *binding,
                              uint32_t next_op, uint32_t resume_op,
                              uint32_t now)
{
    gyro_sidecar_open_plan plan = gyro_sidecar_plan_open_reply(
        (int32_t)reply->result, reply->result == FX_CAPABILITY,
        reply->value[0], now);
    if (plan.outcome == GYRO_SIDECAR_OPEN_ACCEPT) {
        *binding = plan.binding;
        gyro.op = next_op;
        gyro.retry_at_ms = 0u;
    } else {
        gyro.retry_at_ms = plan.retry_at_ms ? plan.retry_at_ms :
            now + GYRO_SIDECAR_OPEN_RETRY_MS;
        begin_wait(resume_op, gyro.retry_at_ms);
    }
}

static int is_stop_operation(uint32_t op)
{
    return op >= GY_OP_STOP_WRITER && op <= GY_OP_STOP_DRAIN;
}

static void finish_reply(const FxServiceModule *api, FxServiceReply *reply)
{
    uint32_t op = gyro.op;
    uint32_t now = now_ms(api);
    switch (op) {
    case GY_OP_OPEN_GATE:
        handle_open_reply(reply, &gyro.gate_binding, GY_OP_GATE_GET,
                          GY_OP_OPEN_GATE, now);
        return;
    case GY_OP_OPEN_MENU:
        handle_open_reply(reply, &gyro.menu_binding, GY_OP_GATE_GET,
                          GY_OP_OPEN_MENU, now);
        return;
    case GY_OP_OPEN_CARD:
        handle_open_reply(reply, &gyro.card_binding, GY_OP_IDLE, GY_OP_IDLE, now);
        return;
    case GY_OP_OPEN_MOTION: {
        gyro_sidecar_open_plan plan = gyro_sidecar_plan_open_reply(
            (int32_t)reply->result, reply->result == FX_CAPABILITY,
            reply->value[0], now);
        if (plan.outcome == GYRO_SIDECAR_OPEN_ACCEPT) {
            gyro.motion_binding = plan.binding;
            gyro.motion_retry_at_ms = 0u;
            gyro.status_delay = 0u;
        } else {
            gyro.motion_binding = 0u;
            gyro.motion_retry_at_ms = plan.retry_at_ms ?
                plan.retry_at_ms : now + GYRO_SIDECAR_OPEN_RETRY_MS;
        }
        gyro.op = gyro.after_motion_op;
        gyro.setup_done = 1u;
        return;
    }
    case GY_OP_GATE_GET:
        if (reply->result != FX_OK) {
            gyro_sidecar_open_plan plan = gyro_sidecar_plan_open_reply(
                (int32_t)reply->result, reply->result == FX_CAPABILITY,
                0u, now);
            gyro.ready = 0u;
            gyro.gate_on = 0u;
            if (gyro.enabled)
                apply_disabled();
            begin_wait(GY_OP_GATE_GET, plan.retry_at_ms ?
                       plan.retry_at_ms :
                       now + GYRO_SIDECAR_OPEN_RETRY_MS);
            return;
        }
        gyro.ready = 1u;
        gyro.retry_at_ms = 0u;
        {
            uint32_t observed = reply->value[0] == 1u ? 1u : 0u;
            if (!gyro.setup_done) {
                gyro.gate_on = observed;
                if (observed)
                    apply_enabled();
                else
                    gyro.enabled = 0u;
                gyro.setup_done = 1u;
                gyro.op = GY_OP_IDLE;
                return;
            }
            if (observed != gyro.gate_on) {
                gyro.gate_on = observed;
                if (observed)
                    apply_enabled();
                else
                    apply_disabled();
            }
        }
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_MENU_REGISTER:
        gyro.setup_done = 1u;
        if (reply->result == FX_OK && reply->value[0] != 0u &&
            reply->value[0] <= UINT32_MAX) {
            gyro.menu_handle = (uint32_t)reply->value[0];
            gyro.menu_visible = 0u;
            gyro.menu_sent = UINT32_MAX;
            gyro.op = GY_OP_MENU_SHOW;
            return;
        }
        gyro.menu_handle = 0u;
        gyro.menu_visible = 0u;
        if (gyro.gate_on) {
            gyro.gate_set_value = 0u;
            gyro.pending_gate_set = 1u;
        }
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_MENU_SHOW:
        gyro.setup_done = 1u;
        if (reply->result == FX_OK) {
            gyro.menu_visible = 1u;
        } else {
            gyro.menu_visible = 0u;
            if (reply->result == FX_STALE)
                gyro.menu_handle = 0u;
            if (gyro.gate_on) {
                gyro.gate_set_value = 0u;
                gyro.pending_gate_set = 1u;
            }
        }
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_MENU_DISPATCH:
        if (reply->result == FX_STALE) {
            gyro.menu_handle = 0u;
            gyro.menu_visible = 0u;
        }
        gyro.menu_sent = gyro.menu_desired;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_GATE_SET:
        if (reply->result == FX_OK) {
            gyro.pending_gate_set = 0u;
            gyro.gate_on = gyro.gate_set_value == 1u ? 1u : 0u;
            if (gyro.gate_on)
                apply_enabled();
            else
                apply_disabled();
            gyro.op = GY_OP_IDLE;
        } else if (reply->result == FX_BUSY) {
            begin_wait(GY_OP_GATE_SET, now + GYRO_BUSY_RETRY_MS);
        } else {
            gyro.pending_gate_set = 0u;
            gyro.card_checked = 0u;
            gyro.op = GY_OP_IDLE;
        }
        return;
    case GY_OP_CARD_QUERY:
        gyro.card_checked = 1u;
        gyro.card_available = 0u;
        if (reply->result == FX_OK &&
            reply->bytes == (uint32_t)sizeof(FxFileInfo)) {
            FxFileInfo info;
            copy_bytes(&info, reply->data, (uint32_t)sizeof(info));
            const uint32_t need = (1u << FX_FILE_OPEN) | (1u << FX_FILE_WRITE) |
                                  (1u << FX_FILE_CLOSE);
            if (info.abi == 1u && info.bytes == (uint32_t)sizeof(info) &&
                info.max_chunk && (info.operations & need) == need) {
                gyro.card_available = 1u;
            }
        }
        if (!gyro.card_available) {
            gyro.card_checked = 0u;
            if (reply->result == FX_STALE) gyro.card_binding = 0u;
            begin_wait(GY_OP_IDLE, now + GYRO_SIDECAR_OPEN_RETRY_MS);
        } else gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_MOTION_STATUS: {
        gyro_sidecar_status_reply status =
            gyro_sidecar_status_from_reply(reply->result == FX_OK,
                                           reply->data, reply->bytes);
        if (gyro_sidecar_format_status_text(
                gyro.status_text, sizeof(gyro.status_text), &status) < 0)
            copy_text(gyro.status_text, sizeof(gyro.status_text),
                      "Gyro status unavailable");
        if (api->base.log)
            api->base.log(api->base.context, gyro.status_text);
        gyro.status_delay = status.auto_delay;
        if (status.available) {
            gyro.clips_done = status.status.clips_done;
            gyro.rows = status.status.rows;
            gyro.port_recording = status.status.recording;
            gyro.last_error = status.status.last_error;
            {
                gyro_sidecar_tick_events tick =
                    gyro_sidecar_tick_events_for(
                        gyro.port_recording ? GYRO_MOVIE_LIVE :
                                              GYRO_MOVIE_IDLE,
                        gyro.was_live);
                gyro.was_live = tick.live;
            }
        } else {
            gyro.port_recording = 0u;
            gyro.was_live = 0u;
        }
        if (reply->result == FX_CAPABILITY ||
            reply->result == FX_INTERRUPTED ||
            reply->result == FX_STALE) {
            gyro_sidecar_open_plan plan = gyro_sidecar_plan_open_reply(
                (int32_t)reply->result, reply->result == FX_CAPABILITY,
                0u, now);
            gyro.motion_retry_at_ms = plan.retry_at_ms ?
                plan.retry_at_ms : now + GYRO_SIDECAR_OPEN_RETRY_MS;
            gyro.close_motion = 1u;
        }
        gyro.op = GY_OP_IDLE;
        return;
    }
    case GY_OP_WRITER:
    case GY_OP_STOP_WRITER:
        gyro.op = GY_OP_IDLE;
        gyro_writer_reply(&gyro.writer, api, reply);
        if (reply->result == FX_INTERRUPTED || reply->result == FX_STALE) {
            /* The Port can revoke capture between two gate polls. Drop the
             * Core lease before a later OPEN can reuse its stale token. */
            gyro.close_motion = 1u;
            gyro.motion_retry_at_ms = now + GYRO_BUSY_RETRY_MS;
        }
        return;
    case GY_OP_CLOSE_CARD:
        if (reply->result == FX_OK || reply->result == FX_STALE) {
            gyro.card_binding = 0u;
            gyro.card_checked = gyro.card_available = 0u;
        }
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_CLOSE_MOTION:
        if (reply->result != FX_OK && reply->result != FX_STALE) {
            begin_wait(GY_OP_IDLE, now + GYRO_BUSY_RETRY_MS);
            return;
        }
        gyro.motion_binding = 0u;
        gyro.card_checked = gyro.card_available = 0u;
        gyro.close_motion = 0u;
        gyro.status_delay = 0u;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_MENU:
        gyro.stop_step = GY_STOP_HIDE;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_HIDE:
        gyro.menu_visible = 0u;
        gyro.stop_step = GY_STOP_UNREGISTER;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_UNREGISTER:
        gyro.menu_handle = 0u;
        gyro.stop_step = GY_STOP_CLOSE_MOTION;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_CLOSE_MOTION:
        if (reply->result == FX_BUSY) { gyro.op = GY_OP_IDLE; return; }
        gyro.motion_binding = 0u;
        gyro.stop_step = GY_STOP_CLOSE_CARD;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_CLOSE_CARD:
        if (reply->result == FX_BUSY) { gyro.op = GY_OP_IDLE; return; }
        gyro.card_binding = 0u;
        gyro.stop_step = GY_STOP_CLOSE_MENU;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_CLOSE_MENU:
        if (reply->result == FX_BUSY) { gyro.op = GY_OP_IDLE; return; }
        gyro.menu_binding = 0u;
        gyro.stop_step = GY_STOP_CLOSE_GATE;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_CLOSE_GATE:
        if (reply->result == FX_BUSY) { gyro.op = GY_OP_IDLE; return; }
        gyro.gate_binding = 0u;
        gyro.stop_step = GY_STOP_DONE;
        gyro.op = GY_OP_IDLE;
        return;
    case GY_OP_STOP_FINISH:
        /* The current Core accepts FINISH for apps only. Extension workers
         * also acknowledge a fully drained notification queue. */
        if (reply->result == FX_STATE)
            gyro.stop_step = GY_STOP_DRAIN;
        gyro.stopped = reply->result == FX_OK;
        gyro.op = gyro.stopped ? GY_OP_STOPPED : GY_OP_IDLE;
        return;
    case GY_OP_STOP_DRAIN:
        gyro.stopped = reply->result == FX_EMPTY;
        gyro.op = gyro.stopped ? GY_OP_STOPPED : GY_OP_IDLE;
        return;
    default:
        gyro.op = GY_OP_IDLE;
        return;
    }
}

static FxResult submit_open(const FxServiceModule *api, const char *name,
                            uint32_t version)
{
    return fx_sdk_open(&gyro.client, api, name, version);
}

static FxResult submit_close(const FxServiceModule *api, uint64_t binding)
{
    if (!binding)
        return FX_STATE;
    return fx_sdk_platform(&gyro.client, api, FX_BIND_CLOSE, binding,
                           0u, 0u, 0, 0u);
}

static FxResult submit_card_query(const FxServiceModule *api)
{
    return fx_sdk_platform(&gyro.client, api, FX_BIND_CALL,
                           gyro.card_binding, FX_FILE_QUERY, 0u, 0, 0u);
}

static FxResult submit_motion_status(const FxServiceModule *api)
{
    return fx_sdk_platform(&gyro.client, api, FX_BIND_CALL,
                           gyro.motion_binding, GYRO_MOTION_STATUS_OP,
                           0u, 0, 0u);
}

static void submit_open_motion(const FxServiceModule *api, uint32_t after_op)
{
    gyro.after_motion_op = after_op;
    gyro.op = GY_OP_OPEN_MOTION;
    if (submit_open(api, GYRO_MOTION_BINDING, GYRO_MOTION_VERSION) != FX_OK)
        gyro.op = after_op;
}

static void submit_stop(const FxServiceModule *api)
{
    if (gyro.stopped)
        return;
    for (;;) {
        switch (gyro.stop_step) {
        case GY_STOP_WRITER:
            if (gyro.motion_binding && gyro_writer_busy(&gyro.writer)) {
                gyro.op = GY_OP_STOP_WRITER;
                if (!gyro_writer_submit(&gyro.writer, &gyro.client, api,
                                        gyro.motion_binding))
                    gyro.op = GY_OP_IDLE;
                return;
            }
            gyro.stop_step = GY_STOP_MENU;
            break;
        case GY_STOP_MENU:
            if (gyro.menu_binding && gyro.menu_handle) {
                gyro.op = GY_OP_STOP_MENU;
                if (fx_sdk_z63_menu_dispatch(
                        &gyro.client, api, gyro.menu_binding,
                        gyro.menu_handle, FX_INPUT_CHANGE, 0u) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_HIDE;
            break;
        case GY_STOP_HIDE:
            if (gyro.menu_binding && gyro.menu_handle &&
                gyro.menu_visible) {
                gyro.op = GY_OP_STOP_HIDE;
                if (fx_sdk_z63_menu_show(
                        &gyro.client, api, gyro.menu_binding,
                        gyro.menu_handle, 0u) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_UNREGISTER;
            break;
        case GY_STOP_UNREGISTER:
            if (gyro.menu_binding && gyro.menu_handle) {
                gyro.op = GY_OP_STOP_UNREGISTER;
                if (fx_sdk_z63_menu_unregister(
                        &gyro.client, api, gyro.menu_binding,
                        gyro.menu_handle) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_CLOSE_MOTION;
            break;
        case GY_STOP_CLOSE_MOTION:
            if (gyro.motion_binding) {
                gyro.op = GY_OP_STOP_CLOSE_MOTION;
                if (submit_close(api, gyro.motion_binding) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_CLOSE_CARD;
            break;
        case GY_STOP_CLOSE_CARD:
            if (gyro.card_binding) {
                gyro.op = GY_OP_STOP_CLOSE_CARD;
                if (submit_close(api, gyro.card_binding) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_CLOSE_MENU;
            break;
        case GY_STOP_CLOSE_MENU:
            if (gyro.menu_binding) {
                gyro.op = GY_OP_STOP_CLOSE_MENU;
                if (submit_close(api, gyro.menu_binding) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_CLOSE_GATE;
            break;
        case GY_STOP_CLOSE_GATE:
            if (gyro.gate_binding) {
                gyro.op = GY_OP_STOP_CLOSE_GATE;
                if (submit_close(api, gyro.gate_binding) == FX_OK)
                    return;
                gyro.op = GY_OP_IDLE;
            }
            gyro.stop_step = GY_STOP_DONE;
            break;
        case GY_STOP_DONE:
            gyro.motion_binding = 0u;
            gyro.card_binding = 0u;
            gyro.menu_binding = 0u;
            gyro.gate_binding = 0u;
            gyro.menu_handle = 0u;
            gyro.gate_on = 0u;
            gyro.enabled = 0u;
            if (fx_sdk_lifecycle(&gyro.client, api, FX_LIFE_FINISH, 0u) == FX_OK)
                gyro.op = GY_OP_STOP_FINISH;
            return;
        case GY_STOP_DRAIN:
            if (fx_sdk_submit(&gyro.client, api, FX_S_EVENT, 0, 0, 0u) == FX_OK)
                gyro.op = GY_OP_STOP_DRAIN;
            return;
        default:
            gyro.stopped = 1u;
            gyro.op = GY_OP_STOPPED;
            return;
        }
    }
}

static void request_gate(uint32_t on)
{
    gyro_sidecar_enable_plan plan =
        gyro_sidecar_plan_enable((int)on, gyro.ready, gyro.enabled,
                                 gyro.port_recording || gyro.file_open);
    if (on) {
        if (plan.enabled) {
            gyro.gate_set_value = 1u;
            gyro.pending_gate_set = 1u;
        }
    } else if (gyro.gate_on || gyro.enabled) {
        gyro.gate_set_value = 0u;
        gyro.pending_gate_set = 1u;
        apply_disabled();
    }
}

/* The file being written goes on ahead of everything else, up to its turns. */
static int submit_writer(const FxServiceModule *api)
{
    if (!gyro.motion_binding ||
        (!gyro_writer_busy(&gyro.writer) && (!gyro.enabled || !gyro.gate_on)))
        return 0;
    gyro.op = GY_OP_WRITER;
    if (gyro_writer_submit(&gyro.writer, &gyro.client, api,
                           gyro.motion_binding))
        return 1;
    gyro.op = GY_OP_IDLE;
    return 0;
}

static int writer_has_turn(void)
{
    if (!gyro_writer_busy(&gyro.writer))
        return 0;
    if (++gyro.writer_turns < GYRO_WRITER_TURNS)
        return 1;
    gyro.writer_turns = 0u;
    return 0;
}

static void submit_idle(const FxServiceModule *api)
{
    uint32_t now = now_ms(api);
    if (gyro.pending_gate_set && gyro.ready && gyro.gate_binding) {
        gyro.op = GY_OP_GATE_SET;
        if (fx_sdk_z63_gate_set(&gyro.client, api, gyro.gate_binding,
                                GYRO_FEATURE_ID,
                                gyro.gate_set_value) == FX_OK)
            return;
        gyro.op = GY_OP_IDLE;
    }
    if (gyro.close_motion &&
        !(gyro.motion_binding && gyro_writer_busy(&gyro.writer))) {
        if (gyro.motion_binding) {
            gyro.op = GY_OP_CLOSE_MOTION;
            if (submit_close(api, gyro.motion_binding) != FX_OK) gyro.op = GY_OP_IDLE;
            return;
        }
        gyro.close_motion = 0u;
    }
    if (gyro.menu_handle && gyro.menu_visible &&
        gyro.menu_sent != gyro.gate_on) {
        gyro.menu_desired = gyro.gate_on;
        gyro.op = GY_OP_MENU_DISPATCH;
        if (fx_sdk_z63_menu_dispatch(
                &gyro.client, api, gyro.menu_binding, gyro.menu_handle,
                FX_INPUT_CHANGE, gyro.menu_desired) == FX_OK)
            return;
        gyro.op = GY_OP_IDLE;
    }
    int active = gyro_sidecar_tick_allowed(gyro.ready,
                                           gyro.gate_on && gyro.enabled);
    if (!active && gyro.card_binding && !gyro.motion_binding) {
        gyro.op = GY_OP_CLOSE_CARD;
        if (submit_close(api, gyro.card_binding) != FX_OK) gyro.op = GY_OP_IDLE;
        return;
    }
    if (active && !gyro.card_binding) {
        gyro.op = GY_OP_OPEN_CARD;
        return;
    }
    if (active && gyro.card_binding && !gyro.card_checked) {
        gyro.op = GY_OP_CARD_QUERY;
        if (submit_card_query(api) != FX_OK) gyro.op = GY_OP_IDLE;
        return;
    }
    if (active && gyro.card_available && !gyro.close_motion) {
        if (!gyro.motion_binding) {
            if (gyro_sidecar_retry_due(now, gyro.motion_retry_at_ms)) {
                submit_open_motion(api, GY_OP_IDLE);
                if (gyro.op != GY_OP_IDLE)
                    return;
            }
        } else if (gyro_sidecar_poll_step(&gyro.status_delay) ==
                   GYRO_SIDECAR_POLL_SUBMIT_STATUS) {
            gyro.op = GY_OP_MOTION_STATUS;
            if (submit_motion_status(api) == FX_OK)
                return;
            gyro.op = GY_OP_IDLE;
        } else if (!gyro_writer_busy(&gyro.writer) && submit_writer(api)) {
            return;
        }
    }
}

static int submit_current(const FxServiceModule *api)
{
    switch (gyro.op) {
    case GY_OP_OPEN_GATE:
        return submit_open(api, FX_Z63_GATE_BINDING,
                           FX_Z63_GATE_VERSION) == FX_OK;
    case GY_OP_OPEN_MENU:
        return submit_open(api, FX_Z63_MENU_BINDING,
                           FX_Z63_MENU_VERSION) == FX_OK;
    case GY_OP_OPEN_CARD:
        return submit_open(api, GYRO_CARD_BINDING,
                           GYRO_CARD_VERSION) == FX_OK;
    case GY_OP_OPEN_MOTION:
        return submit_open(api, GYRO_MOTION_BINDING,
                           GYRO_MOTION_VERSION) == FX_OK;
    case GY_OP_GATE_GET:
        return gyro.gate_binding &&
            fx_sdk_z63_gate_get(&gyro.client, api, gyro.gate_binding,
                                GYRO_FEATURE_ID) == FX_OK;
    case GY_OP_MENU_REGISTER:
        return gyro.menu_binding &&
            fx_sdk_z63_menu_register(&gyro.client, api,
                                     gyro.menu_binding,
                                     GYRO_FEATURE_ID) == FX_OK;
    case GY_OP_MENU_SHOW:
        return gyro.menu_binding && gyro.menu_handle &&
            fx_sdk_z63_menu_show(&gyro.client, api, gyro.menu_binding,
                                 gyro.menu_handle, 1u) == FX_OK;
    case GY_OP_MENU_DISPATCH:
        return gyro.menu_binding && gyro.menu_handle &&
            fx_sdk_z63_menu_dispatch(&gyro.client, api,
                                     gyro.menu_binding, gyro.menu_handle,
                                     FX_INPUT_CHANGE,
                                     gyro.menu_desired) == FX_OK;
    case GY_OP_GATE_SET:
        return gyro.gate_binding &&
            fx_sdk_z63_gate_set(&gyro.client, api, gyro.gate_binding,
                                GYRO_FEATURE_ID,
                                gyro.gate_set_value) == FX_OK;
    case GY_OP_CARD_QUERY:
        return gyro.card_binding && submit_card_query(api) == FX_OK;
    case GY_OP_MOTION_STATUS:
        return gyro.motion_binding && submit_motion_status(api) == FX_OK;
    case GY_OP_CLOSE_MOTION:
        return submit_close(api, gyro.motion_binding) == FX_OK;
    default:
        return 0;
    }
}

int fenestra_module_entry(const FxModuleServices *sdk)
{
    if (!sdk || sdk->abi != FX_ABI ||
        sdk->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)sdk;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    uint32_t required =
        FX_SDK_QUERY | FX_SDK_FILES | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;

    if (gyro.owner != api->owner || gyro.generation != api->generation)
        reset_runtime(api);
    if (gyro.stopped)
        return 0;

    if (api->event == FX_EVENT_STOP) {
        if (!gyro.stopping) {
            gyro.stopping = 1u;
            gyro.pending_gate_set = 0u;
            apply_disabled();
            gyro.close_motion = 0u;
            gyro.stop_step = GY_STOP_WRITER;
            /* The Port wipes the reply to the last request when it stops a
             * plugin. Waiting for it would use up the time left. */
            m2.client.pending = 0u;
            if (m2.owner == api->owner && m2.generation == api->generation) {
                gyro.menu_binding = m2.menu_binding;
                gyro.gate_binding = m2.gate_binding;
            }
            if (gyro.client.pending &&
                api->exchange->reply.sequence != gyro.client.pending) {
                gyro.client.pending = 0u;
                gyro_writer_finish(&gyro.writer, 1);
                gyro.op = GY_OP_IDLE;
            } else if (gyro.op == GY_OP_WRITER && gyro.client.pending) {
                gyro.op = GY_OP_STOP_WRITER;
            }
            /* An already delivered OPEN reply still owns a lease. Consume
             * it under its original operation before submitting cleanup. */
            if (!gyro.client.pending && !is_stop_operation(gyro.op)) gyro.op = GY_OP_IDLE;
        }
    } else if (api->event == FX_EVENT_ACTION) {
        gyro_sidecar_ui_plan ui = gyro_sidecar_plan_ui_event(
            1, api->event_value != 0u);
        if (ui.reset_auto_delay)
            gyro.status_delay = 0u;
        if (!gyro.stopping) {
            if (api->event_value == 0u)
                request_gate(0u);
            else if (api->event_value == 1u)
                request_gate(1u);
            else if (gyro.motion_binding && gyro.gate_on)
                gyro.status_delay = 0u;
        }
    }

    if (mm2_waiting(&m2, api))
        return 0;
    if (gyro.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&gyro.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            gyro.client.pending = 0u;
            reply = (FxServiceReply){.result = FX_INTEGRITY};
        }
        finish_reply(api, &reply);
        if (gyro.stopping && !gyro.stopped &&
            !is_stop_operation(gyro.op))
            gyro.op = GY_OP_IDLE;
        /* Without a new request the worker sleeps: while a file is being
         * written the next request goes out at once. */
        if (!gyro.stopping && !gyro_writer_busy(&gyro.writer))
            return 0;
    }

    if (gyro.stopping && !gyro.stopped) {
        submit_stop(api);
        return 0;
    }

    if (gyro.op == GY_OP_IDLE && !m2.client.pending && writer_has_turn() &&
        submit_writer(api))
        return 0;

    if (mm2_step(&m2, &gyro.client, api, &k_m2_spec))
        return 0;

    /* The shared client has already resolved gyro_gcsv. A failed lookup or
     * GET must never be replaced by a successful read of a hard-coded code. */
    gyro.gate_binding = m2.gate_binding;
    gyro.ready = m2.value_ready && m2.feature_code == GYRO_FEATURE_ID;
    uint32_t active = gyro.ready && m2.gate_value == 1u;
    if (!gyro.pending_gate_set && gyro.gate_on != active) {
        gyro.gate_on = active;
        if (active) apply_enabled();
        else {
            apply_disabled();
            gyro.op = GY_OP_IDLE;
        }
    }
    if (gyro.op == GY_OP_WAIT) {
        if (!gyro_sidecar_retry_due(now_ms(api), gyro.retry_at_ms))
            return 0;
        gyro.op = gyro.resume_op;
        gyro.retry_at_ms = 0u;
    }

    if (gyro.op != GY_OP_IDLE) {
        uint32_t current = gyro.op;
        if (!submit_current(api)) {
            if (current == GY_OP_OPEN_GATE ||
                current == GY_OP_OPEN_MENU ||
                current == GY_OP_OPEN_CARD ||
                current == GY_OP_OPEN_MOTION ||
                current == GY_OP_GATE_GET ||
                current == GY_OP_MENU_REGISTER ||
                current == GY_OP_MENU_SHOW) {
                begin_wait(current,
                           now_ms(api) + GYRO_SIDECAR_OPEN_RETRY_MS);
            } else {
                gyro.op = GY_OP_IDLE;
            }
        }
        return 0;
    }

    submit_idle(api);
    return 0;
}
