#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "dehaze_policy.h"

/*
 * Runtime adapter for the extracted Port policy. The WLM owns arm, select,
 * rollback, strength cycling and diagnostics. Port exposes only preimage
 * checks and the single stock setting through z63.dehaze.
 */

#define DEHAZE_NUMERIC_FEATURE_ID 33u

_Static_assert((unsigned)DEHAZE_OK == (unsigned)FX_OK &&
               (unsigned)DEHAZE_ARGUMENT == (unsigned)FX_ARGUMENT &&
               (unsigned)DEHAZE_STATE == (unsigned)FX_STATE &&
               (unsigned)DEHAZE_CAPABILITY == (unsigned)FX_CAPABILITY &&
               (unsigned)DEHAZE_IO == (unsigned)FX_IO &&
               (unsigned)DEHAZE_INTEGRITY == (unsigned)FX_INTEGRITY,
               "dehaze result values match FxResult");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "dehaze gate ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "dehaze menu ABI");
_Static_assert(FX_Z63_DEHAZE_VERSION == 1u, "dehaze primitive ABI");
_Static_assert(DEHAZE_STRENGTH_COUNT == FX_Z63_DEHAZE_STRENGTH_COUNT,
               "dehaze strength domain");

enum {
    OP_OPEN_DEHAZE = 1,
    OP_OPEN_GATE,
    OP_OPEN_MENU,
    OP_MENU_REGISTER,
    OP_MENU_SHOW,
    OP_POLL_TOGGLE,
    OP_GATE_GET,
    OP_ARM_PREIMAGE,
    OP_ARM_SETTING_PREIMAGE,
    OP_ARM_GET,
    OP_ARM_WRITE,
    OP_ARM_RESTORE,
    OP_SELECT_SETTING_PREIMAGE,
    OP_SELECT_WRITE,
    OP_SELECT_RESTORE,
    OP_ROLLBACK_SETTING_PREIMAGE,
    OP_ROLLBACK_WRITE,
    OP_REPORT,
    OP_GATE_SET,
};

enum {
    ACTION_NONE = 0,
    ACTION_ARM,
    ACTION_SELECT,
    ACTION_ROLLBACK,
};

typedef struct {
    FxSdkClient client;
    dehaze_state_t state;
    uint32_t owner;
    uint32_t generation;
    uint32_t session_ready;
    uint32_t op;
    uint32_t action;
    uint32_t action_arg;
    uint32_t previous_value;
    uint32_t write_result;
    uint32_t dehaze_binding;
    uint32_t gate_binding;
    uint32_t menu_binding;
    uint32_t menu_handle;
    uint32_t dehaze_open;
    uint32_t gate_open;
    uint32_t menu_open;
    uint32_t menu_registered;
    uint32_t menu_visible;
    uint32_t gate_on;
    uint32_t take_toggle;
    uint32_t live_setting_preimage_ok;
    uint32_t enable_gate_after;
    uint32_t disable_gate_after;
    uint32_t gate_desired;
    uint32_t stopping;
    uint32_t stopped;
} DehazeRuntime;

static DehazeRuntime rt;

static void reset_session(uint32_t owner, uint32_t generation)
{
    rt = (DehazeRuntime){0};
    rt.owner = owner;
    rt.generation = generation;
    rt.session_ready = 1u;
    dehaze_reset(&rt.state);
    rt.op = OP_OPEN_DEHAZE;
}

static int open_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u;
}

static int submit_report(const FxServiceModule *api)
{
    if (!rt.dehaze_binding)
        return 0;
    return fx_sdk_z63_dehaze_report(
               &rt.client, api, rt.dehaze_binding,
               rt.state.active ? 1u : 0u,
               dehaze_strength_of(&rt.state),
               rt.state.preimage_checked ? 1u : 0u,
               rt.state.preimage_ok ? 1u : 0u,
               (int32_t)rt.state.last_error) == FX_OK;
}

static void finish_after_report(const FxServiceModule *api)
{
    if (rt.stopping) {
        rt.enable_gate_after = 0u;
        rt.disable_gate_after = 0u;
        if (rt.state.active) {
            rt.action = ACTION_ROLLBACK;
            rt.action_arg = 0u;
            rt.write_result = (uint32_t)DEHAZE_OK;
            if (fx_sdk_z63_dehaze_setting_preimage(
                    &rt.client, api, rt.dehaze_binding) == FX_OK) {
                rt.op = OP_ROLLBACK_SETTING_PREIMAGE;
                return;
            }
        }
        rt.stopped = 1u;
        return;
    }
    if (rt.enable_gate_after) {
        rt.enable_gate_after = 0u;
        if (rt.state.active) {
            rt.gate_desired = 1u;
            if (fx_sdk_z63_gate_set(&rt.client, api, rt.gate_binding,
                                    DEHAZE_NUMERIC_FEATURE_ID, 1u) == FX_OK) {
                rt.op = OP_GATE_SET;
                return;
            }
        }
        rt.action = ACTION_NONE;
        rt.op = OP_POLL_TOGGLE;
        return;
    }
    if (rt.disable_gate_after) {
        rt.disable_gate_after = 0u;
        if (!rt.state.active &&
            rt.write_result == (uint32_t)DEHAZE_OK) {
            rt.gate_desired = 0u;
            if (fx_sdk_z63_gate_set(&rt.client, api, rt.gate_binding,
                                    DEHAZE_NUMERIC_FEATURE_ID, 0u) == FX_OK) {
                rt.op = OP_GATE_SET;
                return;
            }
        }
        rt.action = ACTION_NONE;
        rt.op = OP_POLL_TOGGLE;
        return;
    }
    rt.action = ACTION_NONE;
    rt.op = OP_POLL_TOGGLE;
}

static void report_state(const FxServiceModule *api)
{
    if (submit_report(api))
        rt.op = OP_REPORT;
    else
        finish_after_report(api);
}

static void start_arm(const FxServiceModule *api, uint32_t enable_gate)
{
    rt.action = ACTION_ARM;
    rt.action_arg = 0u;
    rt.enable_gate_after = enable_gate;
    rt.disable_gate_after = 0u;
    rt.write_result = (uint32_t)DEHAZE_OK;
    if (fx_sdk_z63_dehaze_preimage(&rt.client, api,
                                   rt.dehaze_binding) == FX_OK)
        rt.op = OP_ARM_PREIMAGE;
    else
        rt.op = OP_POLL_TOGGLE;
}

static void start_select(const FxServiceModule *api, uint32_t strength)
{
    rt.action = ACTION_SELECT;
    rt.action_arg = strength;
    rt.enable_gate_after = 0u;
    rt.disable_gate_after = 0u;
    rt.write_result = (uint32_t)DEHAZE_OK;
    if (fx_sdk_z63_dehaze_setting_preimage(
            &rt.client, api, rt.dehaze_binding) == FX_OK)
        rt.op = OP_SELECT_SETTING_PREIMAGE;
    else
        rt.op = OP_POLL_TOGGLE;
}

static void start_rollback(const FxServiceModule *api, uint32_t disable_gate)
{
    rt.action = ACTION_ROLLBACK;
    rt.action_arg = 0u;
    rt.enable_gate_after = 0u;
    rt.disable_gate_after = disable_gate;
    rt.write_result = (uint32_t)DEHAZE_OK;
    if (fx_sdk_z63_dehaze_setting_preimage(
            &rt.client, api, rt.dehaze_binding) == FX_OK)
        rt.op = OP_ROLLBACK_SETTING_PREIMAGE;
    else
        rt.op = OP_POLL_TOGGLE;
}

static void decide_after_gate(const FxServiceModule *api)
{
    if (rt.stopping) {
        if (rt.state.active)
            start_rollback(api, 0u);
        else
            rt.stopped = 1u;
        return;
    }
    if (rt.take_toggle) {
        dehaze_menu_plan_t plan;
        rt.take_toggle = 0u;
        plan = dehaze_menu_plan(rt.gate_on ? 1 : 0,
                                dehaze_strength_of(&rt.state));
        if (plan.action == DEHAZE_MENU_ENABLE_FEATURE) {
            start_arm(api, 1u);
        } else if (plan.action == DEHAZE_MENU_SELECT_STRENGTH) {
            start_select(api, plan.strength);
        } else {
            start_rollback(api, 1u);
        }
        return;
    }
    if (rt.gate_on && !rt.state.active) {
        start_arm(api, 0u);
        return;
    }
    if (!rt.gate_on && rt.state.active) {
        start_rollback(api, 0u);
        return;
    }
    rt.op = OP_POLL_TOGGLE;
}

static void fail_arm_after_preimage(const FxServiceModule *api,
                                    dehaze_result_t result)
{
    dehaze_arm_inputs_t inputs = {
        .preimage_available = 1,
        .preimage_result = result,
        .setting_preimage_ok = 0,
        .current_value = 0u,
    };
    (void)dehaze_arm_prepare(&rt.state, &inputs);
    report_state(api);
}

static void handle_reply(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    const uint32_t done = rt.op;
    rt.op = OP_POLL_TOGGLE;

    switch (done) {
    case OP_OPEN_DEHAZE:
        if (open_ok(reply)) {
            rt.dehaze_binding = (uint32_t)reply->value[0];
            rt.dehaze_open = 1u;
            rt.op = OP_OPEN_GATE;
        } else {
            rt.op = OP_OPEN_DEHAZE;
        }
        break;
    case OP_OPEN_GATE:
        if (open_ok(reply)) {
            rt.gate_binding = (uint32_t)reply->value[0];
            rt.gate_open = 1u;
            rt.op = OP_OPEN_MENU;
        } else {
            rt.op = OP_OPEN_GATE;
        }
        break;
    case OP_OPEN_MENU:
        if (open_ok(reply)) {
            rt.menu_binding = (uint32_t)reply->value[0];
            rt.menu_open = 1u;
            rt.op = OP_MENU_REGISTER;
        } else {
            rt.op = OP_OPEN_MENU;
        }
        break;
    case OP_MENU_REGISTER:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
            rt.menu_handle = (uint32_t)reply->value[0];
            rt.menu_registered = 1u;
            rt.op = OP_MENU_SHOW;
        } else {
            rt.op = OP_POLL_TOGGLE;
        }
        break;
    case OP_MENU_SHOW:
        if (reply->result == (uint32_t)FX_OK)
            rt.menu_visible = 1u;
        rt.op = OP_POLL_TOGGLE;
        break;
    case OP_POLL_TOGGLE:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 1u)
            rt.take_toggle = (uint32_t)reply->value[0];
        rt.op = OP_GATE_GET;
        break;
    case OP_GATE_GET:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 1u)
            rt.gate_on = (uint32_t)reply->value[0];
        else
            rt.gate_on = 0u;
        decide_after_gate(api);
        break;
    case OP_ARM_PREIMAGE:
        rt.state.preimage_checked = 1;
        rt.state.preimage_ok =
            reply->result == (uint32_t)FX_OK && reply->value[0] == 1u;
        if (rt.state.preimage_ok) {
            rt.op = OP_ARM_SETTING_PREIMAGE;
        } else {
            dehaze_result_t result =
                reply->result == (uint32_t)FX_OK
                    ? DEHAZE_CAPABILITY
                    : (dehaze_result_t)reply->result;
            fail_arm_after_preimage(api, result);
        }
        break;
    case OP_ARM_SETTING_PREIMAGE:
        rt.live_setting_preimage_ok =
            reply->result == (uint32_t)FX_OK && reply->value[0] != 0u;
        if (rt.live_setting_preimage_ok) {
            rt.op = OP_ARM_GET;
        } else {
            dehaze_arm_inputs_t inputs = {
                .preimage_available = 1,
                .preimage_result = DEHAZE_OK,
                .setting_preimage_ok = 0,
                .current_value = 0u,
            };
            (void)dehaze_arm_prepare(&rt.state, &inputs);
            report_state(api);
        }
        break;
    case OP_ARM_GET: {
        dehaze_arm_inputs_t inputs = {
            .preimage_available = 1,
            .preimage_result = DEHAZE_OK,
            .setting_preimage_ok = 1,
            .current_value =
                reply->result == (uint32_t)FX_OK
                    ? (uint32_t)reply->value[0]
                    : DEHAZE_STRENGTH_COUNT,
        };
        if (dehaze_arm_prepare(&rt.state, &inputs) == DEHAZE_OK)
            rt.op = OP_ARM_WRITE;
        else
            report_state(api);
        break;
    }
    case OP_ARM_WRITE:
        rt.write_result =
            reply->result == (uint32_t)FX_OK
                ? (uint32_t)dehaze_verify_write(
                      (uint32_t)reply->value[0],
                      (uint32_t)reply->value[1],
                      rt.state.applied_value)
                : (uint32_t)DEHAZE_IO;
        if (rt.write_result == (uint32_t)DEHAZE_OK) {
            dehaze_arm_finish(&rt.state, DEHAZE_OK);
            report_state(api);
        } else {
            rt.op = OP_ARM_RESTORE;
        }
        break;
    case OP_ARM_RESTORE:
        dehaze_arm_finish(&rt.state, (dehaze_result_t)rt.write_result);
        report_state(api);
        break;
    case OP_SELECT_SETTING_PREIMAGE:
        rt.live_setting_preimage_ok =
            reply->result == (uint32_t)FX_OK && reply->value[0] != 0u;
        if (dehaze_select_check(&rt.state, 1, rt.action_arg,
                                rt.live_setting_preimage_ok ? 1 : 0) ==
            DEHAZE_OK) {
            rt.previous_value = rt.state.applied_value;
            rt.op = OP_SELECT_WRITE;
        } else {
            report_state(api);
        }
        break;
    case OP_SELECT_WRITE:
        rt.write_result =
            reply->result == (uint32_t)FX_OK
                ? (uint32_t)dehaze_verify_write(
                      (uint32_t)reply->value[0],
                      (uint32_t)reply->value[1],
                      dehaze_selector_value(rt.action_arg))
                : (uint32_t)DEHAZE_IO;
        if (rt.write_result == (uint32_t)DEHAZE_OK) {
            dehaze_select_finish(&rt.state, rt.action_arg, DEHAZE_OK);
            report_state(api);
        } else {
            rt.op = OP_SELECT_RESTORE;
        }
        break;
    case OP_SELECT_RESTORE:
        dehaze_select_finish(&rt.state, rt.action_arg,
                             (dehaze_result_t)rt.write_result);
        report_state(api);
        break;
    case OP_ROLLBACK_SETTING_PREIMAGE:
        rt.live_setting_preimage_ok =
            reply->result == (uint32_t)FX_OK && reply->value[0] != 0u;
        if (dehaze_rollback_check(&rt.state, 1,
                                  rt.live_setting_preimage_ok ? 1 : 0) ==
            DEHAZE_OK) {
            rt.op = OP_ROLLBACK_WRITE;
        } else {
            report_state(api);
        }
        break;
    case OP_ROLLBACK_WRITE:
        rt.write_result =
            reply->result == (uint32_t)FX_OK
                ? (uint32_t)dehaze_verify_write(
                      (uint32_t)reply->value[0],
                      (uint32_t)reply->value[1],
                      rt.state.original_value)
                : (uint32_t)DEHAZE_IO;
        dehaze_rollback_finish(&rt.state,
                               (dehaze_result_t)rt.write_result);
        report_state(api);
        break;
    case OP_REPORT:
        finish_after_report(api);
        break;
    case OP_GATE_SET:
        if (reply->result == (uint32_t)FX_OK)
            rt.gate_on = rt.gate_desired;
        rt.action = ACTION_NONE;
        rt.op = OP_POLL_TOGGLE;
        break;
    default:
        rt.op = OP_POLL_TOGGLE;
        break;
    }
}

static void step_normal(const FxServiceModule *api)
{
    if (rt.stopping && rt.action == ACTION_NONE) {
        if (rt.state.active) {
            start_rollback(api, 0u);
        } else {
            rt.stopped = 1u;
            return;
        }
    }

    switch (rt.op) {
    case OP_OPEN_DEHAZE:
        (void)fx_sdk_open(&rt.client, api, FX_Z63_DEHAZE_BINDING,
                          FX_Z63_DEHAZE_VERSION);
        break;
    case OP_OPEN_GATE:
        (void)fx_sdk_open(&rt.client, api, FX_Z63_GATE_BINDING,
                          FX_Z63_GATE_VERSION);
        break;
    case OP_OPEN_MENU:
        (void)fx_sdk_open(&rt.client, api, FX_Z63_MENU_BINDING,
                          FX_Z63_MENU_VERSION);
        break;
    case OP_MENU_REGISTER:
        (void)fx_sdk_z63_menu_register(&rt.client, api, rt.menu_binding,
                                       DEHAZE_NUMERIC_FEATURE_ID);
        break;
    case OP_MENU_SHOW:
        (void)fx_sdk_z63_menu_show(&rt.client, api, rt.menu_binding,
                                   rt.menu_handle, 1u);
        break;
    case OP_POLL_TOGGLE:
        (void)fx_sdk_z63_dehaze_take_toggle(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_GATE_GET:
        (void)fx_sdk_z63_gate_get(&rt.client, api, rt.gate_binding,
                                  DEHAZE_NUMERIC_FEATURE_ID);
        break;
    case OP_ARM_PREIMAGE:
        (void)fx_sdk_z63_dehaze_preimage(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_ARM_SETTING_PREIMAGE:
        (void)fx_sdk_z63_dehaze_setting_preimage(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_ARM_GET:
        (void)fx_sdk_z63_dehaze_get(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_ARM_WRITE:
        (void)fx_sdk_z63_dehaze_write(
            &rt.client, api, rt.dehaze_binding, rt.state.applied_value);
        break;
    case OP_ARM_RESTORE:
        (void)fx_sdk_z63_dehaze_write(
            &rt.client, api, rt.dehaze_binding, rt.state.original_value);
        break;
    case OP_SELECT_SETTING_PREIMAGE:
        (void)fx_sdk_z63_dehaze_setting_preimage(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_SELECT_WRITE:
        (void)fx_sdk_z63_dehaze_write(
            &rt.client, api, rt.dehaze_binding,
            dehaze_selector_value(rt.action_arg));
        break;
    case OP_SELECT_RESTORE:
        (void)fx_sdk_z63_dehaze_write(
            &rt.client, api, rt.dehaze_binding, rt.previous_value);
        break;
    case OP_ROLLBACK_SETTING_PREIMAGE:
        (void)fx_sdk_z63_dehaze_setting_preimage(
            &rt.client, api, rt.dehaze_binding);
        break;
    case OP_ROLLBACK_WRITE:
        (void)fx_sdk_z63_dehaze_write(
            &rt.client, api, rt.dehaze_binding, rt.state.original_value);
        break;
    case OP_REPORT:
        if (!submit_report(api))
            finish_after_report(api);
        break;
    case OP_GATE_SET:
        (void)fx_sdk_z63_gate_set(&rt.client, api, rt.gate_binding,
                                  DEHAZE_NUMERIC_FEATURE_ID, rt.gate_desired);
        break;
    default:
        rt.op = OP_POLL_TOGGLE;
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

    if (!rt.session_ready || rt.owner != api->owner ||
        rt.generation != api->generation)
        reset_session(api->owner, api->generation);

    if (api->event == FX_EVENT_STOP)
        rt.stopping = 1u;

    if (rt.stopped)
        return 0;

    if (rt.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&rt.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            rt.client.pending = 0u;
            rt.op = OP_OPEN_DEHAZE;
            return 0;
        }
        handle_reply(api, &reply);
        return 0;
    }

    step_normal(api);
    return 0;
}
