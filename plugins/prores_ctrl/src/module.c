/*
 * prores_ctrl runtime adapter.
 *
 * The policy remains the compiled prc_policy.c implementation. This file only
 * translates policy decisions into bounded z63.gate / z63.menu / z63.prores
 * service calls; it carries no firmware address, route assembly, or card I/O.
 */

#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "prc_policy.h"

#define PRC_FEATURE_ID 10u
#define PRC_GATE_POLL_TICKS 15u
#define PRC_RETRY_TICKS 4u

typedef enum {
    PRC_CALL_NONE = 0,
    PRC_CALL_OPEN_GATE,
    PRC_CALL_OPEN_MENU,
    PRC_CALL_OPEN_PRO_RES,
    PRC_CALL_GATE_GET,
    PRC_CALL_MENU_REGISTER,
    PRC_CALL_MENU_SHOW,
    PRC_CALL_MENU_DISPATCH,
    PRC_CALL_MENU_UNREGISTER,
    PRC_CALL_GATE_PERSIST,
    PRC_CALL_PRO_RES_APPLY,
    PRC_CALL_PRO_RES_RESTORE
} prc_call;

static FxSdkClient client;
static prc_call call;
static prc_state policy;
static prc_apply_plan in_flight_plan;
static uint32_t in_flight_grade;

static uint32_t session_owner;
static uint32_t session_generation;
static int session_ready;
static uint32_t wait_ticks;

static uint64_t gate_binding;
static uint64_t menu_binding;
static uint64_t prores_binding;
static uint32_t menu_handle;

static int gate_open;
static int menu_open;
static int prores_open;
static int gate_enabled;
static int menu_registered;
static int menu_visible;
static int menu_show_failed;
static int menu_already_registered;

static uint32_t desired_grade;
static int apply_force;
static int apply_pending;
static int restore_pending;
static int unregister_pending;
static int persist_pending;
static int menu_dispatch_pending;
static uint32_t menu_dispatch_event;
static uint32_t menu_dispatch_value;

static int stopping;
static int stopped;
static int stop_restore_done;

static int submitted(FxResult result, prc_call op)
{
    if (result != FX_OK) return 0;
    call = op;
    return 1;
}

static uint32_t retry_delay(uint32_t result)
{
    if (result == (uint32_t)FX_BUSY) return 2u;
    if (result == (uint32_t)FX_INTERRUPTED || result == (uint32_t)FX_STATE)
        return PRC_RETRY_TICKS;
    return PRC_GATE_POLL_TICKS;
}

static prc_result policy_error(uint32_t result)
{
    switch (result) {
        case FX_CAPABILITY: return PRC_ERR_CAPABILITY;
        case FX_STATE: return PRC_ERR_STATE;
        case FX_BUSY: return PRC_ERR_BUSY;
        case FX_INTERRUPTED: return PRC_ERR_INTERRUPTED;
        case FX_INTEGRITY: return PRC_ERR_INTEGRITY;
        default: return PRC_ERR_IO;
    }
}

static void reset_policy(void)
{
    policy = (prc_state){0};
    policy.master = gate_enabled ? 1 : 0;
    policy.admitted = prores_open ? 1 : 0;
    policy.movie = 0u;
    policy.grade = PRC_GRADE_HQ;
    policy.file_type = 0u;
    policy.tone = PRC_TONE_SDR;
    prc_writer_probe(&policy, PRC_SLOT_STOCK);
    if (!prores_open) policy.writer_ready = 0;
}

static void reset_session(uint32_t owner, uint32_t generation)
{
    session_owner = owner;
    session_generation = generation;
    session_ready = 1;
    client = (FxSdkClient){0};
    call = PRC_CALL_NONE;
    wait_ticks = 0u;
    gate_binding = 0u;
    menu_binding = 0u;
    prores_binding = 0u;
    menu_handle = 0u;
    gate_open = 0;
    menu_open = 0;
    prores_open = 0;
    gate_enabled = 0;
    menu_registered = 0;
    menu_visible = 0;
    menu_show_failed = 0;
    menu_already_registered = 0;
    desired_grade = PRC_GRADE_HQ;
    apply_force = 0;
    apply_pending = 0;
    restore_pending = 0;
    unregister_pending = 0;
    persist_pending = 0;
    menu_dispatch_pending = 0;
    menu_dispatch_event = 0u;
    menu_dispatch_value = 0u;
    stopping = 0;
    stopped = 0;
    stop_restore_done = 0;
    in_flight_plan = (prc_apply_plan){0};
    in_flight_grade = PRC_GRADE_HQ;
    reset_policy();
}

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK &&
           reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static void queue_menu_dispatch(uint32_t event, uint32_t value)
{
    if (!menu_registered || !menu_visible) return;
    menu_dispatch_pending = 1;
    menu_dispatch_event = event;
    menu_dispatch_value = value;
}

static int submit_open_gate(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&client, api, FX_Z63_GATE_BINDING,
                                 FX_Z63_GATE_VERSION), PRC_CALL_OPEN_GATE);
}

static int submit_open_menu(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                                 FX_Z63_MENU_VERSION), PRC_CALL_OPEN_MENU);
}

static int submit_open_prores(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&client, api, FX_Z63_PRO_RES_BINDING,
                                 FX_Z63_PRO_RES_VERSION),
                     PRC_CALL_OPEN_PRO_RES);
}

static int submit_gate_get(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_gate_get(&client, api, gate_binding,
                                         PRC_FEATURE_ID),
                     PRC_CALL_GATE_GET);
}

static int submit_gate_persist(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_gate_persist(&client, api, gate_binding),
                     PRC_CALL_GATE_PERSIST);
}

static int submit_menu_register(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_register(&client, api, menu_binding,
                                              PRC_FEATURE_ID),
                     PRC_CALL_MENU_REGISTER);
}

static int submit_menu_show(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_show(&client, api, menu_binding,
                                          menu_handle, 1u),
                     PRC_CALL_MENU_SHOW);
}

static int submit_menu_dispatch(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_dispatch(&client, api, menu_binding,
                                              menu_handle,
                                              menu_dispatch_event,
                                              menu_dispatch_value),
                     PRC_CALL_MENU_DISPATCH);
}

static int submit_menu_unregister(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_unregister(&client, api, menu_binding,
                                                menu_handle),
                     PRC_CALL_MENU_UNREGISTER);
}

static int submit_prores_apply(const FxServiceModule *api, uint32_t grade)
{
    return submitted(fx_sdk_z63_prores_apply(&client, api, prores_binding,
                                             grade),
                     PRC_CALL_PRO_RES_APPLY);
}

static int submit_prores_restore(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_prores_restore(&client, api, prores_binding),
                     PRC_CALL_PRO_RES_RESTORE);
}

static void handle_reply(const FxServiceReply *reply)
{
    prc_call done = call;
    call = PRC_CALL_NONE;
    switch (done) {
        case PRC_CALL_OPEN_GATE:
            if (open_reply_ok(reply)) {
                gate_binding = reply->value[0];
                gate_open = 1;
                wait_ticks = 0u;
            } else {
                wait_ticks = retry_delay(reply->result);
            }
            break;
        case PRC_CALL_OPEN_MENU:
            if (open_reply_ok(reply)) {
                menu_binding = reply->value[0];
                menu_open = 1;
                wait_ticks = 0u;
            } else {
                wait_ticks = retry_delay(reply->result);
            }
            break;
        case PRC_CALL_OPEN_PRO_RES:
            if (open_reply_ok(reply)) {
                prores_binding = reply->value[0];
                prores_open = 1;
                policy.admitted = 1;
                prc_writer_probe(&policy, PRC_SLOT_STOCK);
                apply_force = 1;
                apply_pending = 1;
                wait_ticks = 0u;
            } else {
                if (reply->result == (uint32_t)FX_CAPABILITY) {
                    gate_enabled = 0;
                    policy.master = 0;
                }
                wait_ticks = retry_delay(reply->result);
            }
            break;
        case PRC_CALL_GATE_GET: {
            if (reply->result != (uint32_t)FX_OK || reply->value[0] > 1u) {
                wait_ticks = retry_delay(reply->result);
                break;
            }
            const int was_on = gate_enabled;
            gate_enabled = reply->value[0] != 0u ? 1 : 0;
            policy.master = gate_enabled;
            if (gate_enabled) {
                if (!was_on) {
                    desired_grade = prc_grade_valid(policy.grade)
                                        ? policy.grade
                                        : PRC_GRADE_HQ;
                    prc_writer_probe(&policy, PRC_SLOT_STOCK);
                    apply_force = 1;
                    apply_pending = 1;
                    persist_pending = 1;
                    unregister_pending = 0;
                }
                wait_ticks = was_on ? PRC_GATE_POLL_TICKS : 0u;
            } else {
                apply_pending = 0;
                persist_pending = 0;
                menu_dispatch_pending = 0;
                desired_grade = PRC_GRADE_HQ;
                apply_force = 0;
                menu_already_registered = 0;
                menu_show_failed = 0;
                if ((was_on && prores_open) || policy.captured ||
                    policy.pending)
                    restore_pending = 1;
                if (menu_registered) unregister_pending = 1;
                wait_ticks = was_on ? 0u : PRC_GATE_POLL_TICKS;
            }
            break;
        }
        case PRC_CALL_MENU_REGISTER:
            if (reply->result == (uint32_t)FX_OK &&
                reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
                menu_handle = (uint32_t)reply->value[0];
                menu_registered = 1;
                menu_visible = 0;
                menu_show_failed = 0;
                wait_ticks = 0u;
            } else if (reply->result == (uint32_t)FX_STATE) {
                menu_already_registered = 1;
                wait_ticks = 0u;
            } else {
                wait_ticks = retry_delay(reply->result);
            }
            break;
        case PRC_CALL_MENU_SHOW:
            if (reply->result == (uint32_t)FX_OK) {
                menu_visible = 1;
                const prc_row_status row = prc_read_row(&policy);
                queue_menu_dispatch(FX_INPUT_CHANGE, row.value);
            } else {
                menu_show_failed = 1;
            }
            wait_ticks = 0u;
            break;
        case PRC_CALL_MENU_DISPATCH:
            wait_ticks = 0u;
            break;
        case PRC_CALL_MENU_UNREGISTER:
            menu_registered = 0;
            menu_visible = 0;
            menu_show_failed = 0;
            menu_handle = 0u;
            unregister_pending = 0;
            wait_ticks = 0u;
            break;
        case PRC_CALL_GATE_PERSIST:
            /* PERSIST is reached only after admitted opens and an enabled GET. */
            persist_pending = 0;
            wait_ticks = (reply->result == (uint32_t)FX_BUSY ||
                          reply->result == (uint32_t)FX_INTERRUPTED)
                             ? retry_delay(reply->result)
                             : 0u;
            break;
        case PRC_CALL_PRO_RES_APPLY:
            if (reply->result == (uint32_t)FX_OK) {
                prc_commit_apply(&policy, in_flight_grade);
                if (in_flight_plan.writer_install) {
                    (void)prc_writer_install_verify(&policy, PRC_SLOT_OWN);
                } else if (in_flight_plan.writer_restore) {
                    int need_restore = 0;
                    prc_writer_restore(&policy, &need_restore);
                }
                if (prc_verify_after_apply(policy.file_type, policy.tone) !=
                    PRC_OK) {
                    prc_fail_apply(&policy);
                    apply_pending = 0;
                    restore_pending = 1;
                    queue_menu_dispatch(FX_INPUT_CHANGE, PRC_GRADE_HQ);
                } else {
                    apply_pending = 0;
                    apply_force = 0;
                    queue_menu_dispatch(FX_INPUT_ACCEPT,
                                        prc_effective_grade(&policy));
                }
                wait_ticks = 0u;
            } else if (reply->result == (uint32_t)FX_BUSY) {
                prc_fail_apply(&policy);
                apply_pending = 1;
                wait_ticks = retry_delay(reply->result);
            } else {
                prc_fail_apply(&policy);
                if (reply->result == (uint32_t)FX_CAPABILITY &&
                    in_flight_grade != PRC_GRADE_HQ) {
                    policy.writer_ready = 0;
                    desired_grade = PRC_GRADE_HQ;
                    apply_force = 1;
                    apply_pending = 1;
                    wait_ticks = 0u;
                } else {
                    desired_grade = PRC_GRADE_HQ;
                    apply_pending = 0;
                    apply_force = 0;
                    restore_pending = 1;
                    wait_ticks = 0u;
                }
            }
            break;
        case PRC_CALL_PRO_RES_RESTORE:
            if (reply->result == (uint32_t)FX_OK) {
                prc_commit_restore(&policy, PRC_OK);
                int need_restore = 0;
                prc_writer_restore(&policy, &need_restore);
                restore_pending = 0;
                apply_pending = 0;
                apply_force = 0;
                desired_grade = PRC_GRADE_HQ;
                wait_ticks = 0u;
            } else {
                prc_commit_restore(&policy, policy_error(reply->result));
                restore_pending = stopping ? 0 : 1;
                wait_ticks = retry_delay(reply->result);
            }
            if (stopping) stop_restore_done = 1;
            break;
        default:
            break;
    }
}

static void run_apply(const FxServiceModule *api)
{
    prc_row_status row = prc_read_row(&policy);
    prc_menu_action action = prc_menu_select(
        row.value, desired_grade, row.writable, policy.movie != 0u);
    if (apply_force && row.writable && prc_grade_valid(desired_grade))
        action = PRC_MENU_SUBMIT;
    if (action != PRC_MENU_SUBMIT) {
        apply_pending = 0;
        apply_force = 0;
        desired_grade = row.value < PRC_GRADE_COUNT ? row.value : PRC_GRADE_HQ;
        if (action == PRC_MENU_READONLY)
            queue_menu_dispatch(FX_INPUT_CANCEL, row.value);
        else if (action == PRC_MENU_REFRESH)
            queue_menu_dispatch(FX_INPUT_CHANGE, row.value);
        return;
    }

    prc_apply_plan plan = prc_plan_apply(&policy, desired_grade);
    if (plan.result != PRC_OK) {
        if (plan.result == PRC_ERR_BUSY ||
            plan.result == PRC_ERR_INTERRUPTED) {
            wait_ticks = PRC_RETRY_TICKS;
            return;
        }
        apply_pending = 0;
        apply_force = 0;
        if (policy.captured || policy.pending) restore_pending = 1;
        queue_menu_dispatch(FX_INPUT_CANCEL, row.value);
        return;
    }

    if (plan.capture) prc_capture_before_apply(&policy);
    in_flight_plan = plan;
    in_flight_grade = desired_grade;
    if (!submit_prores_apply(api, desired_grade))
        wait_ticks = PRC_RETRY_TICKS;
}

static void run_restore(const FxServiceModule *api)
{
    const prc_master_off_plan off = prc_plan_master_off(&policy);
    const prc_restore_plan plan = prc_plan_restore(&policy);
    if (plan.result == PRC_ERR_BUSY || off.defer) {
        wait_ticks = PRC_RETRY_TICKS;
        return;
    }
    if (off.settings_restore || off.writer_restore || plan.writer_restore ||
        plan.restore_type || plan.restore_tone || policy.captured ||
        policy.pending) {
        if (!submit_prores_restore(api)) wait_ticks = PRC_RETRY_TICKS;
        return;
    }
    prc_commit_restore(&policy, PRC_OK);
    restore_pending = 0;
    desired_grade = PRC_GRADE_HQ;
    queue_menu_dispatch(FX_INPUT_CHANGE, PRC_GRADE_HQ);
}

static void step_normal(const FxServiceModule *api)
{
    if (wait_ticks) {
        --wait_ticks;
        return;
    }
    if (!gate_open) {
        if (!submit_open_gate(api)) wait_ticks = 1u;
        return;
    }
    if (!menu_open) {
        if (!submit_open_menu(api)) wait_ticks = 1u;
        return;
    }
    if (!gate_enabled) {
        if (unregister_pending && menu_registered) {
            if (!submit_menu_unregister(api)) wait_ticks = PRC_RETRY_TICKS;
            return;
        }
        if (restore_pending && prores_open) {
            run_restore(api);
            return;
        }
        if (!submit_gate_get(api)) wait_ticks = 1u;
        return;
    }

    policy.master = 1;
    policy.admitted = prores_open ? 1 : 0;
    if (!prores_open) {
        if (!submit_open_prores(api)) wait_ticks = 1u;
        return;
    }
    if (unregister_pending && menu_registered) {
        if (!submit_menu_unregister(api)) wait_ticks = PRC_RETRY_TICKS;
        return;
    }
    if (restore_pending) {
        run_restore(api);
        return;
    }
    if (menu_registered && !menu_visible && !menu_show_failed) {
        if (!submit_menu_show(api)) wait_ticks = 1u;
        return;
    }
    if (!menu_registered && !menu_already_registered && !menu_show_failed) {
        if (!submit_menu_register(api)) wait_ticks = 1u;
        return;
    }
    if (persist_pending) {
        if (!submit_gate_persist(api)) wait_ticks = 1u;
        return;
    }
    if (menu_dispatch_pending) {
        menu_dispatch_pending = 0;
        if (!submit_menu_dispatch(api)) wait_ticks = 1u;
        return;
    }
    if (apply_pending) {
        run_apply(api);
        return;
    }
    if (!submit_gate_get(api)) wait_ticks = 1u;
}

static void step_stop(const FxServiceModule *api)
{
    if (stopped) return;
    if (prores_open && !stop_restore_done) {
        const prc_master_off_plan off = prc_plan_master_off(&policy);
        const prc_restore_plan plan = prc_plan_restore(&policy);
        if (off.writer_restore || off.settings_restore || plan.writer_restore ||
            policy.captured || policy.pending) {
            run_restore(api);
            return;
        }
        prc_commit_restore(&policy, PRC_OK);
        stop_restore_done = 1;
    }
    if (menu_registered) {
        if (!submit_menu_unregister(api)) wait_ticks = 1u;
        return;
    }
    stopped = 1;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;

    if (!session_ready || api->owner != session_owner ||
        api->generation != session_generation)
        reset_session(api->owner, api->generation);

    if (api->event == FX_EVENT_STOP && !stopping) {
        stopping = 1;
        stop_restore_done = 0;
        apply_pending = 0;
        persist_pending = 0;
        menu_dispatch_pending = 0;
    }

    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            client.pending = 0u;
            call = PRC_CALL_NONE;
            wait_ticks = PRC_RETRY_TICKS;
            return 0;
        }
        handle_reply(&reply);
    }

    if (stopping) {
        step_stop(api);
        return 0;
    }
    if (api->event == FX_EVENT_ACTION && gate_enabled && prores_open &&
        api->event_value < PRC_GRADE_COUNT) {
        desired_grade = api->event_value;
        apply_force = 0;
        apply_pending = 1;
        wait_ticks = 0u;
    }
    step_normal(api);
    return 0;
}
