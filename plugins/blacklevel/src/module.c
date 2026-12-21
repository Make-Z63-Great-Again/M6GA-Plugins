#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "blacklevel_policy.h"

/*
 * Runtime adapter for the extracted black-level policy. No firmware address,
 * route assembly, direct card I/O, or stock call crosses this file.
 */

#define BL_FEATURE_ID 28u
#define BL_SENSOR_BINDING "camera.sensor.black_level"
#define BL_SENSOR_VERSION 1u
#define BL_DEFAULT_MODE BLACKLEVEL_MODE_FIRST

_Static_assert(FX_Z63_GATE_VERSION == 1u, "blacklevel gate ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "blacklevel menu ABI");
_Static_assert(BL_DEFAULT_MODE >= BLACKLEVEL_MODE_FIRST &&
               BL_DEFAULT_MODE <= BLACKLEVEL_MODE_LAST,
               "blacklevel default mode");

enum {
    BL_OP_OPEN_GATE = 1,
    BL_OP_OPEN_MENU,
    BL_OP_GATE_GET,
    BL_OP_OPEN_SENSOR,
    BL_OP_MENU_REGISTER,
    BL_OP_MENU_SHOW,
    BL_OP_MENU_DISPATCH,
    BL_OP_ACTIVE,
    BL_OP_FAIL_SET_GATE,
    BL_OP_FAIL_SET_REPLY,
    BL_OP_RESTORE_STOCK,
    BL_OP_RESTORE_STOCK_REPLY,
    BL_OP_RESTORE_CLOSE_SENSOR,
    BL_OP_RESTORE_CLOSE_REPLY,
    BL_OP_RESTORE_HIDE,
    BL_OP_RESTORE_HIDE_REPLY,
    BL_OP_RESTORE_UNREGISTER,
    BL_OP_RESTORE_UNREGISTER_REPLY,
    BL_OP_STOP_GATE,
    BL_OP_STOP_SET_REPLY,
    BL_OP_STOP_PERSIST,
    BL_OP_STOP_PERSIST_REPLY,
    BL_OP_STOP_STOCK,
    BL_OP_STOP_STOCK_REPLY,
    BL_OP_STOP_CLOSE_SENSOR,
    BL_OP_STOP_CLOSE_REPLY,
    BL_OP_STOP_HIDE,
    BL_OP_STOP_HIDE_REPLY,
    BL_OP_STOP_UNREGISTER,
    BL_OP_STOP_UNREGISTER_REPLY,
    BL_OP_STOPPED,
};

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t session_ready;
    uint32_t op;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t ready;
    uint32_t gate_open;
    uint32_t menu_open;
    uint32_t sensor_open;
    uint32_t gate_on;
    uint32_t menu_registered;
    uint32_t menu_visible;
    uint32_t menu_value_valid;
    uint32_t menu_value;
    uint32_t desired_value;
    uint32_t mode;
    uint32_t stills_opt_in;
    uint32_t restore_pending;
    uint32_t stop_persist_needed;
    uint64_t gate_binding;
    uint64_t menu_binding;
    uint64_t sensor_binding;
    uint32_t menu_handle;
} BlRuntime;

static BlRuntime bl;

static int is_stop_op(uint32_t op)
{
    return op >= BL_OP_STOP_GATE && op <= BL_OP_STOPPED;
}

static int is_restore_op(uint32_t op)
{
    return op >= BL_OP_RESTORE_STOCK &&
           op <= BL_OP_RESTORE_UNREGISTER_REPLY;
}

static void reset_session(uint32_t owner, uint32_t generation)
{
    bl = (BlRuntime){0};
    bl.owner = owner;
    bl.generation = generation;
    bl.session_ready = 1u;
    bl.op = BL_OP_OPEN_GATE;
    bl.mode = BL_DEFAULT_MODE;
    bl.desired_value = UINT32_MAX;
}

static int packet_is(blacklevel_send_t action, uint32_t last)
{
    uint8_t out[BLACKLEVEL_FRAME_BYTES] = {0};
    if (blacklevel_packet_bytes(action, out) != 1)
        return 0;
    return out[0] == 0x81u && out[1] == 0x28u && out[2] == 0x30u &&
           out[3] == last;
}

/* Run the extracted policy on every active/restore step and reject drift. */
static int evaluate_policy(uint32_t enabled, uint32_t mode,
                           uint32_t stills_opt_in, uint32_t *value_out)
{
    const blacklevel_context_t ctx = {mode, 0u, 0u};
    const int on = enabled != 0u ? 1 : 0;
    const int mode_ok = blacklevel_mode_ok(&ctx);
    const blacklevel_send_t gain = blacklevel_gain_action(on, 0u);
    const blacklevel_send_t publish = blacklevel_publish_action(
        on, 0u, 1u, 0u, &ctx, 1u, 0u);
    const blacklevel_send_t pass =
        blacklevel_pass_action(on, 0u, 2u, 0u, &ctx);
    const blacklevel_send_t start = blacklevel_start_action(on, 0u, &ctx);
    const blacklevel_send_t capture = blacklevel_capture_action(
        on, 0u, &ctx, stills_opt_in != 0u ? 1 : 0);
    uint8_t none[BLACKLEVEL_FRAME_BYTES] = {0};

    if (blacklevel_packet_bytes(BLACKLEVEL_SEND_NONE, none) != 0)
        return 0;
    if (on) {
        if (!mode_ok || gain != BLACKLEVEL_SEND_FAST ||
            !packet_is(gain, 0x08u) || publish != BLACKLEVEL_SEND_SLOW ||
            pass != BLACKLEVEL_SEND_SLOW ||
            start != BLACKLEVEL_SEND_SLOW ||
            !packet_is(BLACKLEVEL_SEND_SLOW, 0x01u))
            return 0;
        if (capture != (stills_opt_in ? BLACKLEVEL_SEND_SLOW
                                      : BLACKLEVEL_SEND_NONE))
            return 0;
    } else if (gain != BLACKLEVEL_SEND_NONE ||
               publish != BLACKLEVEL_SEND_NONE ||
               pass != BLACKLEVEL_SEND_NONE ||
               start != BLACKLEVEL_SEND_NONE ||
               capture != BLACKLEVEL_SEND_NONE) {
        return 0;
    }
    if (value_out)
        *value_out = capture == BLACKLEVEL_SEND_SLOW ? 1u : 0u;
    return 1;
}

static int open_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u;
}

static int submit_open_gate(const FxServiceModule *api)
{
    return fx_sdk_open(&bl.client, api, FX_Z63_GATE_BINDING,
                       FX_Z63_GATE_VERSION) == FX_OK;
}

static int submit_open_menu(const FxServiceModule *api)
{
    return fx_sdk_open(&bl.client, api, FX_Z63_MENU_BINDING,
                       FX_Z63_MENU_VERSION) == FX_OK;
}

static int submit_open_sensor(const FxServiceModule *api)
{
    return fx_sdk_open(&bl.client, api, BL_SENSOR_BINDING,
                       BL_SENSOR_VERSION) == FX_OK;
}

static int submit_gate_get(const FxServiceModule *api)
{
    return fx_sdk_z63_gate_get(&bl.client, api, bl.gate_binding,
                               BL_FEATURE_ID) == FX_OK;
}

static int submit_gate_set(const FxServiceModule *api, uint32_t on)
{
    return fx_sdk_z63_gate_set(&bl.client, api, bl.gate_binding,
                               BL_FEATURE_ID, on) == FX_OK;
}

static int submit_gate_persist(const FxServiceModule *api)
{
    return fx_sdk_z63_gate_persist(&bl.client, api,
                                   bl.gate_binding) == FX_OK;
}

static int submit_menu_register(const FxServiceModule *api)
{
    return fx_sdk_z63_menu_register(&bl.client, api, bl.menu_binding,
                                    BL_FEATURE_ID) == FX_OK;
}

static int submit_menu_show(const FxServiceModule *api, uint32_t visible)
{
    return fx_sdk_z63_menu_show(&bl.client, api, bl.menu_binding,
                                bl.menu_handle, visible) == FX_OK;
}

static int submit_menu_dispatch(const FxServiceModule *api, uint32_t value)
{
    return fx_sdk_z63_menu_dispatch(&bl.client, api, bl.menu_binding,
                                    bl.menu_handle, FX_INPUT_CHANGE,
                                    value) == FX_OK;
}

static int submit_menu_unregister(const FxServiceModule *api)
{
    return fx_sdk_z63_menu_unregister(&bl.client, api, bl.menu_binding,
                                      bl.menu_handle) == FX_OK;
}

static int submit_sensor_close(const FxServiceModule *api)
{
    return fx_sdk_platform(&bl.client, api, FX_BIND_CALL,
                           bl.sensor_binding, FX_BIND_CLOSE, 0u,
                           0, 0u) == FX_OK;
}

static void clear_menu_state(void)
{
    bl.menu_registered = 0u;
    bl.menu_visible = 0u;
    bl.menu_value_valid = 0u;
    bl.menu_handle = 0u;
}

static void begin_restore(void)
{
    bl.restore_pending = 1u;
    bl.op = BL_OP_RESTORE_STOCK;
}

static void fail_closed(void)
{
    bl.restore_pending = 1u;
    bl.op = bl.gate_open && bl.gate_on ? BL_OP_FAIL_SET_GATE
                                       : BL_OP_RESTORE_STOCK;
}

static void handle_action(uint32_t value)
{
    if (value <= 1u) {
        bl.stills_opt_in = value;
    } else if (value >= BLACKLEVEL_MODE_FIRST &&
               value <= BLACKLEVEL_MODE_LAST) {
        bl.mode = value;
        bl.stills_opt_in = 1u;
    } else {
        bl.stills_opt_in = 0u;
    }
}

static void handle_normal_reply(const FxServiceReply *reply)
{
    const uint32_t done = bl.op;

    switch (done) {
    case BL_OP_OPEN_GATE:
        if (open_ok(reply)) {
            bl.gate_binding = reply->value[0];
            bl.gate_open = 1u;
            bl.op = BL_OP_OPEN_MENU;
        }
        break;
    case BL_OP_OPEN_MENU:
        if (open_ok(reply)) {
            bl.menu_binding = reply->value[0];
            bl.menu_open = 1u;
            bl.op = BL_OP_GATE_GET;
        }
        break;
    case BL_OP_GATE_GET:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 1u) {
            bl.ready = 1u;
            bl.gate_on = (uint32_t)reply->value[0];
            if (bl.gate_on) {
                if (!bl.sensor_open)
                    bl.op = BL_OP_OPEN_SENSOR;
                else if (!bl.menu_registered)
                    bl.op = BL_OP_MENU_REGISTER;
                else if (!bl.menu_visible)
                    bl.op = BL_OP_MENU_SHOW;
                else
                    bl.op = BL_OP_ACTIVE;
            } else if (bl.sensor_open || bl.menu_registered ||
                       bl.menu_visible) {
                begin_restore();
            } else {
                bl.op = BL_OP_GATE_GET;
            }
        } else if (bl.sensor_open || bl.menu_registered ||
                   bl.menu_visible) {
            bl.gate_on = 0u;
            begin_restore();
        }
        break;
    case BL_OP_OPEN_SENSOR:
        if (open_ok(reply)) {
            bl.sensor_binding = reply->value[0];
            bl.sensor_open = 1u;
            bl.op = BL_OP_MENU_REGISTER;
        } else {
            fail_closed();
        }
        break;
    case BL_OP_MENU_REGISTER:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
            bl.menu_handle = (uint32_t)reply->value[0];
            bl.menu_registered = 1u;
            bl.menu_visible = 0u;
            bl.menu_value_valid = 0u;
            bl.op = BL_OP_MENU_SHOW;
        } else {
            fail_closed();
        }
        break;
    case BL_OP_MENU_SHOW:
        if (reply->result == (uint32_t)FX_OK) {
            bl.menu_visible = 1u;
            bl.op = BL_OP_ACTIVE;
        } else {
            fail_closed();
        }
        break;
    case BL_OP_MENU_DISPATCH:
        if (reply->result == (uint32_t)FX_OK) {
            bl.menu_value = bl.desired_value;
            bl.menu_value_valid = 1u;
            bl.op = BL_OP_ACTIVE;
        } else {
            if (reply->result == (uint32_t)FX_STALE)
                clear_menu_state();
            fail_closed();
        }
        break;
    case BL_OP_FAIL_SET_REPLY:
        if (reply->result == (uint32_t)FX_OK)
            bl.gate_on = 0u;
        begin_restore();
        break;
    default:
        bl.op = BL_OP_OPEN_GATE;
        break;
    }
}

static void handle_restore_reply(const FxServiceReply *reply)
{
    switch (bl.op) {
    case BL_OP_RESTORE_STOCK_REPLY:
        if (reply->result == (uint32_t)FX_OK) {
            bl.menu_value = bl.desired_value;
            bl.menu_value_valid = 1u;
        } else if (reply->result == (uint32_t)FX_STALE) {
            clear_menu_state();
        } else {
            bl.menu_value_valid = 0u;
        }
        bl.op = BL_OP_RESTORE_CLOSE_SENSOR;
        break;
    case BL_OP_RESTORE_CLOSE_REPLY:
        bl.sensor_open = 0u;
        bl.sensor_binding = 0u;
        bl.op = BL_OP_RESTORE_HIDE;
        break;
    case BL_OP_RESTORE_HIDE_REPLY:
        bl.menu_visible = 0u;
        if (reply->result == (uint32_t)FX_STALE)
            clear_menu_state();
        bl.op = BL_OP_RESTORE_UNREGISTER;
        break;
    case BL_OP_RESTORE_UNREGISTER_REPLY:
        clear_menu_state();
        bl.restore_pending = 0u;
        bl.op = BL_OP_GATE_GET;
        break;
    default:
        break;
    }
}

static void handle_stop_reply(const FxServiceReply *reply)
{
    switch (bl.op) {
    case BL_OP_STOP_SET_REPLY:
        if (reply->result == (uint32_t)FX_OK) {
            bl.gate_on = 0u;
            bl.stop_persist_needed =
                bl.ready && bl.gate_open && bl.gate_binding ? 1u : 0u;
        } else {
            bl.stop_persist_needed = 0u;
        }
        bl.op = BL_OP_STOP_PERSIST;
        break;
    case BL_OP_STOP_PERSIST_REPLY:
        bl.stop_persist_needed = 0u;
        bl.op = BL_OP_STOP_STOCK;
        break;
    case BL_OP_STOP_STOCK_REPLY:
        if (reply->result == (uint32_t)FX_OK) {
            bl.menu_value = 0u;
            bl.menu_value_valid = 1u;
        } else if (reply->result == (uint32_t)FX_STALE) {
            clear_menu_state();
        } else {
            bl.menu_value_valid = 0u;
        }
        bl.op = BL_OP_STOP_CLOSE_SENSOR;
        break;
    case BL_OP_STOP_CLOSE_REPLY:
        bl.sensor_open = 0u;
        bl.sensor_binding = 0u;
        bl.op = BL_OP_STOP_HIDE;
        break;
    case BL_OP_STOP_HIDE_REPLY:
        bl.menu_visible = 0u;
        if (reply->result == (uint32_t)FX_STALE)
            clear_menu_state();
        bl.op = BL_OP_STOP_UNREGISTER;
        break;
    case BL_OP_STOP_UNREGISTER_REPLY:
        clear_menu_state();
        bl.restore_pending = 0u;
        bl.op = BL_OP_STOPPED;
        break;
    default:
        break;
    }
}

static void step_active(const FxServiceModule *api)
{
    uint32_t value = 0u;
    if (!evaluate_policy(1u, bl.mode, bl.stills_opt_in, &value)) {
        fail_closed();
        return;
    }
    if (bl.menu_registered && bl.menu_visible &&
        (!bl.menu_value_valid || bl.menu_value != value)) {
        bl.desired_value = value;
        if (submit_menu_dispatch(api, value)) {
            bl.op = BL_OP_MENU_DISPATCH;
            return;
        }
        return;
    }
    if (submit_gate_get(api))
        bl.op = BL_OP_GATE_GET;
}

static void step_restore(const FxServiceModule *api)
{
    for (uint32_t i = 0u; i < 6u; ++i) {
        switch (bl.op) {
        case BL_OP_RESTORE_STOCK:
            (void)evaluate_policy(0u, bl.mode, bl.stills_opt_in, 0);
            bl.desired_value = 0u;
            if (bl.menu_registered && bl.menu_visible &&
                (!bl.menu_value_valid || bl.menu_value != 0u)) {
                if (submit_menu_dispatch(api, 0u)) {
                    bl.op = BL_OP_RESTORE_STOCK_REPLY;
                    return;
                }
            }
            bl.op = BL_OP_RESTORE_CLOSE_SENSOR;
            break;
        case BL_OP_RESTORE_CLOSE_SENSOR:
            if (bl.sensor_open && bl.sensor_binding) {
                if (submit_sensor_close(api)) {
                    bl.op = BL_OP_RESTORE_CLOSE_REPLY;
                    return;
                }
            }
            bl.sensor_open = 0u;
            bl.sensor_binding = 0u;
            bl.op = BL_OP_RESTORE_HIDE;
            break;
        case BL_OP_RESTORE_HIDE:
            if (bl.menu_registered && bl.menu_visible) {
                if (submit_menu_show(api, 0u)) {
                    bl.op = BL_OP_RESTORE_HIDE_REPLY;
                    return;
                }
            }
            bl.menu_visible = 0u;
            bl.op = BL_OP_RESTORE_UNREGISTER;
            break;
        case BL_OP_RESTORE_UNREGISTER:
            if (bl.menu_registered) {
                if (submit_menu_unregister(api)) {
                    bl.op = BL_OP_RESTORE_UNREGISTER_REPLY;
                    return;
                }
            }
            clear_menu_state();
            bl.restore_pending = 0u;
            bl.op = BL_OP_GATE_GET;
            (void)submit_gate_get(api);
            return;
        default:
            begin_restore();
            break;
        }
    }
}

static void step_stop(const FxServiceModule *api)
{
    for (uint32_t i = 0u; i < 10u; ++i) {
        switch (bl.op) {
        case BL_OP_STOPPED:
            bl.stopped = 1u;
            return;
        case BL_OP_STOP_GATE:
            if (bl.gate_open && bl.gate_binding && bl.gate_on) {
                if (submit_gate_set(api, 0u)) {
                    bl.op = BL_OP_STOP_SET_REPLY;
                    return;
                }
                bl.stop_persist_needed = 0u;
            }
            bl.op = BL_OP_STOP_PERSIST;
            break;
        case BL_OP_STOP_PERSIST:
            if (bl.stop_persist_needed && bl.ready && bl.gate_open &&
                bl.gate_binding) {
                if (submit_gate_persist(api)) {
                    bl.op = BL_OP_STOP_PERSIST_REPLY;
                    return;
                }
            }
            bl.stop_persist_needed = 0u;
            bl.op = BL_OP_STOP_STOCK;
            break;
        case BL_OP_STOP_STOCK:
            (void)evaluate_policy(0u, bl.mode, bl.stills_opt_in, 0);
            bl.desired_value = 0u;
            if (bl.menu_registered && bl.menu_visible &&
                (!bl.menu_value_valid || bl.menu_value != 0u)) {
                if (submit_menu_dispatch(api, 0u)) {
                    bl.op = BL_OP_STOP_STOCK_REPLY;
                    return;
                }
            }
            bl.op = BL_OP_STOP_CLOSE_SENSOR;
            break;
        case BL_OP_STOP_CLOSE_SENSOR:
            if (bl.sensor_open && bl.sensor_binding) {
                if (submit_sensor_close(api)) {
                    bl.op = BL_OP_STOP_CLOSE_REPLY;
                    return;
                }
            }
            bl.sensor_open = 0u;
            bl.sensor_binding = 0u;
            bl.op = BL_OP_STOP_HIDE;
            break;
        case BL_OP_STOP_HIDE:
            if (bl.menu_registered && bl.menu_visible) {
                if (submit_menu_show(api, 0u)) {
                    bl.op = BL_OP_STOP_HIDE_REPLY;
                    return;
                }
            }
            bl.menu_visible = 0u;
            bl.op = BL_OP_STOP_UNREGISTER;
            break;
        case BL_OP_STOP_UNREGISTER:
            if (bl.menu_registered) {
                if (submit_menu_unregister(api)) {
                    bl.op = BL_OP_STOP_UNREGISTER_REPLY;
                    return;
                }
            }
            clear_menu_state();
            bl.restore_pending = 0u;
            bl.op = BL_OP_STOPPED;
            break;
        default:
            bl.op = BL_OP_STOP_GATE;
            break;
        }
    }
}

static void step_normal(const FxServiceModule *api)
{
    switch (bl.op) {
    case BL_OP_OPEN_GATE:
        (void)submit_open_gate(api);
        break;
    case BL_OP_OPEN_MENU:
        (void)submit_open_menu(api);
        break;
    case BL_OP_GATE_GET:
        (void)submit_gate_get(api);
        break;
    case BL_OP_OPEN_SENSOR:
        (void)submit_open_sensor(api);
        break;
    case BL_OP_MENU_REGISTER:
        (void)submit_menu_register(api);
        break;
    case BL_OP_MENU_SHOW:
        (void)submit_menu_show(api, 1u);
        break;
    case BL_OP_ACTIVE:
        step_active(api);
        break;
    case BL_OP_FAIL_SET_GATE:
        if (bl.gate_open && bl.gate_binding && bl.gate_on &&
            submit_gate_set(api, 0u)) {
            bl.op = BL_OP_FAIL_SET_REPLY;
            break;
        }
        bl.gate_on = 0u;
        begin_restore();
        break;
    default:
        if (is_restore_op(bl.op))
            step_restore(api);
        else
            bl.op = BL_OP_OPEN_GATE;
        break;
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

    if (!bl.session_ready || bl.owner != api->owner ||
        bl.generation != api->generation)
        reset_session(api->owner, api->generation);

    if (api->event == FX_EVENT_STOP && !bl.stopped)
        bl.stopping = 1u;
    else if (api->event == FX_EVENT_ACTION)
        handle_action(api->event_value);

    if (bl.stopped)
        return 0;

    if (bl.client.pending) {
        const uint32_t before = bl.op;
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&bl.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            bl.client.pending = 0u;
            bl.op = bl.stopping ? BL_OP_STOP_GATE : BL_OP_OPEN_GATE;
            return 0;
        }
        if (is_stop_op(before))
            handle_stop_reply(&reply);
        else if (is_restore_op(before))
            handle_restore_reply(&reply);
        else
            handle_normal_reply(&reply);
        if (bl.stopping && !is_stop_op(bl.op))
            bl.op = BL_OP_STOP_GATE;
        return 0;
    }

    if (bl.stopping) {
        step_stop(api);
        return 0;
    }
    step_normal(api);
    return 0;
}
