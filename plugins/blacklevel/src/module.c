#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "blacklevel_policy.h"

/*
 * C2.01 black-level plugin. The Port only executes stock calls and the
 * mechanical rule published here; this module computes the fast/slow policy,
 * owns the stills choice, and uses only copied SDK services.
 */

#define BL_FEATURE_ID 28u
#define BL_PAGE_ID 1u
#define BL_SWITCH_ID 2u
#define BL_RETRY_MS 250u
#define BL_STATUS_MS 100u
#define BL_STOP_ATTEMPTS 4u

enum {
    BL_PH_IDLE = 0,
    BL_PH_MENU_OPEN,
    BL_PH_MENU_REGISTER,
    BL_PH_MENU_SHOW,
    BL_PH_OPEN,
    BL_PH_STATUS,
    BL_PH_SET,
    BL_PH_STILLS,
    BL_PH_PAGE,
    BL_PH_SWITCH,
    BL_PH_POLL,
    BL_PH_STOP_CLEAR,
    BL_PH_STOP_HIDE,
    BL_PH_STOP_UNREGISTER,
    BL_PH_STOP_MENU_CLOSE,
    BL_PH_STOP_CLOSE,
    BL_PH_STOPPED,
};

static FxSdkClient client;
static uint64_t binding;
static uint64_t menu_binding;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t owner;
static uint32_t generation;
static uint32_t phase;
static uint32_t session_ready;
static uint32_t stopping;
static uint32_t stopped;
static uint32_t menu_handle;
static uint32_t menu_visible;
static uint32_t revision;
static uint32_t writable;
static uint32_t stills;
static uint32_t pending_stills;
static uint32_t applied;
static uint32_t applied_stills;
static uint32_t applied_revision;
static uint32_t ui_ready;
static uint32_t shown_stills;
static uint32_t shown_enabled;
static uint32_t stop_attempts;

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void copy_text(char *out, uint32_t capacity, const char *text)
{
    uint32_t i = 0u;
    if (!out || !capacity) return;
    while (text && text[i] && i + 1u < capacity) {
        out[i] = text[i];
        ++i;
    }
    out[i] = '\0';
}

static void zero_bytes(void *out, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)out;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

static void reset_session(const FxServiceModule *api)
{
    zero_bytes(&client, (uint32_t)sizeof(client));
    zero_bytes(&binding, (uint32_t)sizeof(binding));
    zero_bytes(&menu_binding, (uint32_t)sizeof(menu_binding));
    retry_at = 0u;
    next_status_at = 0u;
    owner = api->owner;
    generation = api->generation;
    phase = BL_PH_IDLE;
    session_ready = 1u;
    stopping = stopped = 0u;
    menu_handle = menu_visible = 0u;
    revision = writable = stills = pending_stills = 0u;
    applied = applied_stills = applied_revision = 0u;
    ui_ready = shown_stills = shown_enabled = 0u;
    stop_attempts = 0u;
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms)
{
    retry_at = api->time_ms > UINT64_MAX - delay_ms ? UINT64_MAX
                                                    : api->time_ms + delay_ms;
    next_status_at = retry_at;
    phase = BL_PH_IDLE;
}

static void schedule_status(const FxServiceModule *api)
{
    next_status_at = api->time_ms > UINT64_MAX - BL_STATUS_MS
        ? UINT64_MAX : api->time_ms + BL_STATUS_MS;
}

static uint32_t packet_word(blacklevel_send_t action)
{
    uint8_t bytes[BLACKLEVEL_FRAME_BYTES] = {0};
    if (blacklevel_packet_bytes(action, bytes) != 1) return 0u;
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int build_policy(uint32_t rev, uint32_t stills_on,
                        FxZ63BlacklevelSet *set)
{
    const blacklevel_context_t ctx = {
        BLACKLEVEL_MODE_FIRST, 0u, 0u,
    };
    zero_bytes(set, (uint32_t)sizeof(*set));
    set->revision = rev;
    set->active = 1u;
    set->mode_first = BLACKLEVEL_MODE_FIRST;
    set->mode_last = BLACKLEVEL_MODE_LAST;
    set->mode_inhibit_mask = UINT32_C(0xff);
    set->mode_inhibit_allowed = 0u;
    set->capture_inhibit_mask = 0u;
    set->capture_inhibit_allowed = 0u;
    set->gain_action = (uint32_t)blacklevel_gain_action(1, 0u);
    set->publish_action =
        (uint32_t)blacklevel_publish_action(1, 0u, 1u, 0u, &ctx, 1u, 0u);
    set->pass_action =
        (uint32_t)blacklevel_pass_action(1, 0u, 2u, 0u, &ctx);
    set->start_action = (uint32_t)blacklevel_start_action(1, 0u, &ctx);
    set->capture_action = (uint32_t)blacklevel_capture_action(
        1, 0u, &ctx, stills_on ? 1 : 0);
    set->publish_selector = 1u;
    set->publish_step_blocked = 2u;
    set->publish_flags_mask = 4u;
    set->publish_flags_blocked = 4u;
    set->publish_skip_mask = 1u;
    set->publish_skip_blocked = 1u;
    set->publish_aux_mask = ~UINT32_C(0);
    set->publish_aux_blocked = 1u;
    set->pass_step_before = 2u;
    set->pass_step_after = 0u;
    set->fast_packet = packet_word(BLACKLEVEL_SEND_FAST);
    set->slow_packet = packet_word(BLACKLEVEL_SEND_SLOW);
    set->lens_word = BLACKLEVEL_LENS_WORD;
    set->row_hide_limit = 97u;
    set->row_value_id = 0x3487u;
    set->row_value_widget = 0x4dc0u;
    set->offset_group = 3u;
    set->offset_from = 2u;
    set->offset_to = 1u;
    set->blocked_code = 0x4033u;
    return set->fast_packet && set->slow_packet;
}

static int queue_menu_open(const FxServiceModule *api)
{
    FxResult result = fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                                  FX_Z63_MENU_VERSION);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_MENU_OPEN;
    return 0;
}

static int queue_menu_register(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_menu_register(
        &client, api, menu_binding, BL_FEATURE_ID);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_MENU_REGISTER;
    return 0;
}

static int queue_menu_show(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_menu_show(
        &client, api, menu_binding, menu_handle, 1u);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_MENU_SHOW;
    return 0;
}

static int queue_open(const FxServiceModule *api)
{
    FxResult result = fx_sdk_open(&client, api, FX_Z63_BLACKLEVEL_BINDING,
                                  FX_Z63_BLACKLEVEL_VERSION);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_OPEN;
    return 0;
}

static int queue_status(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_blacklevel_status(
        &client, api, binding);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_STATUS;
    return 0;
}

static int queue_page(const FxServiceModule *api)
{
    FxUiControl control;
    zero_bytes(&control, (uint32_t)sizeof(control));
    control.abi = FX_PLATFORM_ABI;
    control.bytes = (uint32_t)sizeof(control);
    control.id = BL_PAGE_ID;
    control.kind = FX_UI_PAGE;
    control.flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    copy_text(control.label, (uint32_t)sizeof(control.label),
              "Black level sequence");
    FxResult result = fx_sdk_ui(&client, api, &control);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_PAGE;
    return 0;
}

static int queue_switch(const FxServiceModule *api, uint32_t value,
                        uint32_t enabled)
{
    value = value ? 1u : 0u;
    enabled = enabled ? 1u : 0u;
    FxUiControl control;
    zero_bytes(&control, (uint32_t)sizeof(control));
    control.abi = FX_PLATFORM_ABI;
    control.bytes = (uint32_t)sizeof(control);
    control.id = BL_SWITCH_ID;
    control.parent = BL_PAGE_ID;
    control.kind = FX_UI_SWITCH;
    control.flags = FX_UI_VISIBLE | (enabled ? FX_UI_ENABLED : 0u);
    control.value = value;
    copy_text(control.label, (uint32_t)sizeof(control.label),
              "Stills black level");
    copy_text(control.text, (uint32_t)sizeof(control.text),
              enabled ? (value ? "On" : "Off") : "Unavailable");
    FxResult result = fx_sdk_ui(&client, api, &control);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_SWITCH;
    return 0;
}

static int queue_poll(const FxServiceModule *api)
{
    FxResult result = fx_sdk_events(&client, api);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_POLL;
    return 0;
}

static int queue_set(const FxServiceModule *api)
{
    FxZ63BlacklevelSet set;
    if (!build_policy(revision, stills, &set)) return (int)FX_INTEGRITY;
    pending_stills = stills;
    FxResult result = fx_sdk_z63_blacklevel_set(&client, api, binding, &set);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_SET;
    return 0;
}

static int queue_stills(const FxServiceModule *api, uint32_t value)
{
    pending_stills = value;
    FxResult result = fx_sdk_z63_blacklevel_stills(
        &client, api, binding, value);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_STILLS;
    return 0;
}

static int queue_ui(const FxServiceModule *api)
{
    if (!ui_ready) return queue_page(api);
    if (shown_stills != stills || shown_enabled != writable) {
        shown_stills = stills;
        shown_enabled = writable;
        return queue_switch(api, stills, writable);
    }
    schedule_status(api);
    return queue_poll(api);
}

static int handle_open_reply(const FxServiceModule *api,
                             const FxServiceReply *reply, uint64_t *out_binding)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    *out_binding = reply->value[0];
    phase = BL_PH_IDLE;
    return 0;
}

static int handle_menu_open(const FxServiceModule *api,
                            const FxServiceReply *reply)
{
    int rc = handle_open_reply(api, reply, &menu_binding);
    if (rc || !menu_binding) return rc;
    return queue_menu_register(api);
}

static int handle_menu_register(const FxServiceModule *api,
                                const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY || reply->result == FX_STATE) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    if (reply->value[0] > UINT32_MAX) return (int)FX_INTEGRITY;
    menu_handle = (uint32_t)reply->value[0];
    menu_visible = 0u;
    return queue_menu_show(api);
}

static int handle_menu_show(const FxServiceModule *api,
                            const FxServiceReply *reply)
{
    if (reply->result == FX_STALE) {
        menu_handle = 0u;
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK) return (int)reply->result;
    menu_visible = 1u;
    return queue_open(api);
}

static int handle_status(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        applied = 0u;
        writable = 0u;
        schedule(api, reply->result == FX_BUSY ? 50u : BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63BlacklevelStatus))
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    revision = read_u32(reply->data + 0u);
    uint32_t active = read_u32(reply->data + 4u);
    writable = read_u32(reply->data + 8u);
    stills = read_u32(reply->data + 12u) ? 1u : 0u;
    if (!revision || active > 1u || writable > 1u) return (int)FX_INTEGRITY;
    if (!writable) {
        applied = 0u;
        shown_stills = stills;
        shown_enabled = 0u;
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (!applied || applied_stills != stills || applied_revision != revision)
        return queue_set(api);
    return queue_ui(api);
}

static int handle_set(const FxServiceModule *api,
                      const FxServiceReply *reply)
{
    if (reply->result == FX_OK) {
        applied = 1u;
        applied_stills = pending_stills;
        applied_revision = revision + 1u;
        return queue_ui(api);
    }
    applied = 0u;
    if (reply->result == FX_STALE) {
        phase = BL_PH_IDLE;
        return queue_status(api);
    }
    if (reply->result == FX_BUSY) {
        schedule(api, 50u);
        return 0;
    }
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    return (int)reply->result;
}

static int handle_stills(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    if (reply->result == FX_OK) return queue_status(api);
    if (reply->result == FX_BUSY || reply->result == FX_STALE) {
        schedule(api, 50u);
        return 0;
    }
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    return (int)reply->result;
}

static int handle_page(const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    if (reply->result != FX_OK) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    shown_stills = stills;
    shown_enabled = writable;
    return queue_switch(api, stills, writable);
}

static int handle_switch(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    if (reply->result != FX_OK) {
        ui_ready = 0u;
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    ui_ready = 1u;
    schedule_status(api);
    return queue_poll(api);
}

static int handle_poll(const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        ui_ready = 0u;
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (reply->result == FX_BUSY) return queue_poll(api);
    if (reply->result == FX_EMPTY) {
        if (api->time_ms >= next_status_at) return queue_status(api);
        return queue_poll(api);
    }
    if (reply->result != FX_OK || reply->bytes < (uint32_t)sizeof(FxUiEvent)) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    FxUiEvent event;
    zero_bytes(&event, (uint32_t)sizeof(event));
    uint32_t copy = reply->bytes < sizeof(event) ? reply->bytes : (uint32_t)sizeof(event);
    for (uint32_t i = 0u; i < copy; ++i)
        ((uint8_t *)&event)[i] = reply->data[i];
    if (event.control == BL_SWITCH_ID &&
        (event.event == FX_INPUT_CHANGE || event.event == FX_INPUT_ACCEPT) &&
        event.value <= 1u && shown_enabled)
        return queue_stills(api, event.value);
    return queue_poll(api);
}

static int stop_next(const FxServiceModule *api)
{
    if (phase == BL_PH_STOPPED) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            binding = menu_binding = 0u;
            phase = BL_PH_STOPPED;
            return 0;
        }
        if (phase != BL_PH_STOP_CLEAR && phase != BL_PH_STOP_HIDE &&
            phase != BL_PH_STOP_UNREGISTER &&
            phase != BL_PH_STOP_MENU_CLOSE && phase != BL_PH_STOP_CLOSE) {
            phase = BL_PH_IDLE;
        } else if (phase == BL_PH_STOP_HIDE) {
            menu_visible = 0u;
            phase = BL_PH_IDLE;
        } else if (phase == BL_PH_STOP_UNREGISTER) {
            menu_handle = 0u;
            phase = BL_PH_IDLE;
        } else if (phase == BL_PH_STOP_MENU_CLOSE) {
            menu_binding = 0u;
            phase = BL_PH_IDLE;
        } else {
        if (phase == BL_PH_STOP_CLEAR &&
            reply.result != FX_OK && reply.result != FX_CAPABILITY &&
            reply.result != FX_INTERRUPTED)
            return (int)reply.result;
        if (phase == BL_PH_STOP_CLEAR) {
            FxResult closed = fx_sdk_platform(
                &client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
            if (closed == FX_OK) {
                phase = BL_PH_STOP_CLOSE;
                return 0;
            }
            binding = 0u;
        } else if (phase == BL_PH_STOP_CLOSE) {
            binding = 0u;
        }
        phase = BL_PH_IDLE;
        }
    }
    for (uint32_t guard = 0u; guard < 8u; ++guard) {
        if (binding) {
            if (++stop_attempts > BL_STOP_ATTEMPTS) {
                binding = 0u;
                continue;
            }
            FxResult result = fx_sdk_z63_blacklevel_clear(
                &client, api, binding);
            if (result == FX_OK) {
                phase = BL_PH_STOP_CLEAR;
                return 0;
            }
            binding = 0u;
            continue;
        }
        if (menu_binding && menu_handle && menu_visible) {
            FxResult result = fx_sdk_z63_menu_show(
                &client, api, menu_binding, menu_handle, 0u);
            if (result == FX_OK) {
                phase = BL_PH_STOP_HIDE;
                return 0;
            }
            menu_visible = 0u;
            continue;
        }
        if (menu_binding && menu_handle) {
            FxResult result = fx_sdk_z63_menu_unregister(
                &client, api, menu_binding, menu_handle);
            if (result == FX_OK) {
                phase = BL_PH_STOP_UNREGISTER;
                return 0;
            }
            menu_handle = 0u;
            continue;
        }
        if (menu_binding) {
            FxResult result = fx_sdk_platform(
                &client, api, FX_BIND_CLOSE, menu_binding, 0u, 0u, 0, 0u);
            if (result == FX_OK) {
                phase = BL_PH_STOP_MENU_CLOSE;
                return 0;
            }
            menu_binding = 0u;
            continue;
        }
        stopped = 1u;
        phase = BL_PH_STOPPED;
        return 0;
    }
    stopped = 1u;
    phase = BL_PH_STOPPED;
    return 0;
}

static int step_reply(const FxServiceModule *api)
{
    FxServiceReply reply;
    FxResult taken = fx_sdk_take(&client, api, &reply);
    if (taken == FX_BUSY) return 0;
    if (taken != FX_OK) return (int)taken;
    switch (phase) {
    case BL_PH_MENU_OPEN: return handle_menu_open(api, &reply);
    case BL_PH_MENU_REGISTER: return handle_menu_register(api, &reply);
    case BL_PH_MENU_SHOW: return handle_menu_show(api, &reply);
    case BL_PH_OPEN: {
        int rc = handle_open_reply(api, &reply, &binding);
        if (rc || !binding) return rc;
        return queue_status(api);
    }
    case BL_PH_STATUS: return handle_status(api, &reply);
    case BL_PH_SET: return handle_set(api, &reply);
    case BL_PH_STILLS: return handle_stills(api, &reply);
    case BL_PH_PAGE: return handle_page(api, &reply);
    case BL_PH_SWITCH: return handle_switch(api, &reply);
    case BL_PH_POLL: return handle_poll(api, &reply);
    default:
        schedule(api, BL_RETRY_MS);
        return 0;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!session_ready || owner != api->owner || generation != api->generation)
        reset_session(api);
    if (api->event == FX_EVENT_STOP) stopping = 1u;
    if (stopping) return stop_next(api);
    if (stopped) return 0;
    if (client.pending) return step_reply(api);
    if (api->time_ms < retry_at) return 0;
    if (!menu_binding) return queue_menu_open(api);
    if (!menu_handle) return queue_menu_register(api);
    if (!menu_visible) return queue_menu_show(api);
    if (!binding) return queue_open(api);
    if (!ui_ready || api->time_ms >= next_status_at) return queue_status(api);
    return queue_poll(api);
}
