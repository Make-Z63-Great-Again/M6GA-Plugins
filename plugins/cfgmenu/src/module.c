/*
 * cfgmenu runtime adapter.
 *
 * Switch policy remains the compiled switch_policy.c implementation and the
 * persistent layout is the 24-byte FXMC record in fxmc_config.c. This file
 * binds z63.gate / z63.menu through FxModuleServices and routes confirmed
 * arm, rollback, persist and dispatch results into the policy. No firmware
 * addresses, route assembly, or card I/O live in this plugin.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "cfgmenu_fxmc.h"
#include "cfgmenu_switch_policy.h"

/* Z6III C2.01 catalog identity for Z63_FEATURE_CFGMENU. */
#define CFGMENU_FEATURE_ID 2u
#define CFGMENU_FEATURE_NAME "cfgmenu"
#define CFGMENU_GATE_POLL_TICKS 15u
#define CFGMENU_RETRY_TICKS 4u

typedef enum {
    CALL_NONE = 0,
    CALL_OPEN_MENU,
    CALL_OPEN_GATE,
    CALL_GATE_GET,
    CALL_GATE_SET,
    CALL_GATE_PERSIST,
    CALL_MENU_REGISTER,
    CALL_MENU_SHOW,
    CALL_MENU_DISPATCH,
    CALL_MENU_UNREGISTER
} cfgmenu_call;

static FxSdkClient client;
static cfgmenu_call call;
static cfgmenu_gate_t policy;
static uint8_t fxmc_record[CFGMENU_FXMC_BYTES];
static int policy_ready;

static uint32_t session_owner;
static uint32_t session_generation;
static int session_ready;
static uint32_t wait_ticks;

static uint64_t gate_binding;
static uint64_t menu_binding;
static uint32_t menu_handle;
static int gate_open;
static int menu_open;
static int gate_enabled;
static int app_ready;
static int menu_registered;
static int menu_visible;
static int menu_failed;
static int fail_closed_pending;
static int stock_row_dispatched;

static int apply_pending;
static uint32_t desired_on;
static uint32_t pending_set_on;
static uint32_t pending_show_visible;
static int persist_pending;
static int menu_dispatch_pending;
static uint32_t menu_dispatch_event;
static uint32_t menu_dispatch_value;

static int stopping;
static int stopped;
static int stop_restore_done;
static int stop_persist_done;
static int stop_need_persist;

static uint32_t retry_delay(FxResult result)
{
    if (result == FX_BUSY) {
        return 2u;
    }
    if (result == FX_INTERRUPTED || result == FX_STATE) {
        return CFGMENU_RETRY_TICKS;
    }
    return CFGMENU_GATE_POLL_TICKS;
}

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static int encode_config(const cfgmenu_fxmc_config_t *config)
{
    cfgmenu_fxmc_config_t decoded;
    if (!config || config->master_on > 1u) {
        return 0;
    }
    if (cfgmenu_fxmc_encode(config, fxmc_record) != 0) {
        return 0;
    }
    if (cfgmenu_fxmc_decode(fxmc_record, &decoded) != 0) {
        return 0;
    }
    return decoded.master_on == config->master_on &&
           decoded.enabled_mask == config->enabled_mask;
}

static int snapshot_policy(void)
{
    cfgmenu_fxmc_config_t config;
    if (!policy_ready || policy.master_on > 1u) {
        return 0;
    }
    if (cfgmenu_gate_eligible_mask(&policy) !=
        cfgmenu_gate_persist_mask(&policy)) {
        return 0;
    }
    config.master_on = policy.master_on ? 1u : 0u;
    config.enabled_mask = cfgmenu_gate_persist_mask(&policy);
    return encode_config(&config);
}

static int reset_policy(void)
{
    cfgmenu_feature_t feature;
    policy_ready = 0;
    feature.id_code = CFGMENU_FEATURE_ID;
    feature.id = CFGMENU_FEATURE_NAME;
    feature.flags = CFGMENU_FEATURE_MENU_ROW | CFGMENU_FEATURE_DEFAULT_OFF;
    if (cfgmenu_feature_default_on(&feature) != 0) {
        return 0;
    }
    if (cfgmenu_gate_init(&policy, 0) != CFGMENU_GATE_OK) {
        return 0;
    }
    if (cfgmenu_gate_register(&policy, &feature) != 0) {
        return 0;
    }
    if (cfgmenu_gate_find_code(&policy, CFGMENU_FEATURE_ID) != 0u ||
        cfgmenu_gate_find_id(&policy, CFGMENU_FEATURE_NAME) != 0) {
        return 0;
    }
    policy_ready = 1;
    return snapshot_policy();
}

static int boot_policy_enabled(void)
{
    cfgmenu_fxmc_config_t observed;
    cfgmenu_fxmc_config_t loaded;
    uint64_t bit;
    if (!policy_ready) {
        return 0;
    }
    bit = cfgmenu_feature_bit(0u);
    observed.master_on = 1u;
    observed.enabled_mask = bit;
    if (cfgmenu_fxmc_encode(&observed, fxmc_record) != 0) {
        return 0;
    }
    if (cfgmenu_fxmc_decode(fxmc_record, &loaded) != 0) {
        return 0;
    }
    if (loaded.master_on != 1u || loaded.enabled_mask != bit) {
        return 0;
    }
    if (cfgmenu_gate_boot(&policy, CFGMENU_LOAD_OK,
                          (int)loaded.master_on,
                          loaded.enabled_mask) != CFGMENU_GATE_OK) {
        return 0;
    }
    if (cfgmenu_gate_set_master(&policy, 1) != CFGMENU_GATE_OK ||
        cfgmenu_gate_feature_enabled(&policy, CFGMENU_FEATURE_ID) != 1) {
        return 0;
    }
    return snapshot_policy();
}

static int boot_policy_disabled(void)
{
    cfgmenu_fxmc_config_t observed;
    cfgmenu_fxmc_config_t loaded;
    if (!policy_ready) {
        return 0;
    }
    observed.master_on = 0u;
    observed.enabled_mask = 0u;
    if (cfgmenu_fxmc_encode(&observed, fxmc_record) != 0) {
        return 0;
    }
    if (cfgmenu_fxmc_decode(fxmc_record, &loaded) != 0) {
        return 0;
    }
    if (loaded.master_on != 0u || loaded.enabled_mask != 0u) {
        return 0;
    }
    if (cfgmenu_gate_boot(&policy, CFGMENU_LOAD_MISSING, 0,
                          loaded.enabled_mask) != CFGMENU_GATE_OK) {
        return 0;
    }
    if (policy.master_on != 0u ||
        policy.enabled_mask != cfgmenu_gate_default_mask(&policy)) {
        return 0;
    }
    return snapshot_policy();
}

static void restore_stock_policy(void)
{
    cfgmenu_fxmc_config_t stock;
    stock.master_on = 0u;
    stock.enabled_mask = 0u;
    if (policy_ready) {
        (void)cfgmenu_gate_record_rollback(&policy, CFGMENU_FEATURE_ID, 1);
        if (cfgmenu_gate_restore_factory(&policy) == CFGMENU_GATE_OK &&
            policy.master_on == 0u &&
            policy.enabled_mask == cfgmenu_gate_default_mask(&policy) &&
            cfgmenu_gate_feature_allowed(&policy, CFGMENU_FEATURE_NAME) == 0) {
            (void)snapshot_policy();
            return;
        }
        policy_ready = 0;
    }
    (void)encode_config(&stock);
}

static int dispatch_allowed(void)
{
    uint32_t slot;
    if (!policy_ready || !menu_registered || !menu_visible || !menu_handle) {
        return 0;
    }
    slot = cfgmenu_gate_find_code(&policy, CFGMENU_FEATURE_ID);
    if (slot == CFGMENU_GATE_NO_SLOT ||
        cfgmenu_gate_feature_allowed(&policy, CFGMENU_FEATURE_NAME) != 1) {
        return 0;
    }
    return cfgmenu_gate_dispatch_allowed(&policy, slot,
                                         menu_registered, menu_visible);
}

static void clear_menu_row(void)
{
    menu_registered = 0;
    menu_visible = 0;
    menu_handle = 0u;
    stock_row_dispatched = 0;
}

static void reset_session(uint32_t owner, uint32_t generation)
{
    session_owner = owner;
    session_generation = generation;
    session_ready = 1;
    client = (FxSdkClient){0};
    call = CALL_NONE;
    wait_ticks = 0u;
    gate_binding = 0u;
    menu_binding = 0u;
    menu_handle = 0u;
    gate_open = 0;
    menu_open = 0;
    gate_enabled = 0;
    app_ready = 0;
    menu_registered = 0;
    menu_visible = 0;
    menu_failed = 0;
    fail_closed_pending = 0;
    stock_row_dispatched = 0;
    apply_pending = 0;
    desired_on = 0u;
    pending_set_on = 0u;
    pending_show_visible = 0u;
    persist_pending = 0;
    menu_dispatch_pending = 0;
    menu_dispatch_event = 0u;
    menu_dispatch_value = 0u;
    stopping = 0;
    stopped = 0;
    stop_restore_done = 0;
    stop_persist_done = 0;
    stop_need_persist = 0;
    (void)reset_policy();
}

static int submitted(FxResult result, cfgmenu_call op)
{
    if (result != FX_OK) {
        return 0;
    }
    call = op;
    return 1;
}

static int submit_gate_set(const FxServiceModule *api, uint32_t on)
{
    FxResult result = fx_sdk_z63_gate_set(&client, api, gate_binding,
                                          CFGMENU_FEATURE_ID, on);
    if (result != FX_OK) {
        return 0;
    }
    pending_set_on = on;
    call = CALL_GATE_SET;
    return 1;
}

static int submit_menu_show(const FxServiceModule *api, uint32_t visible)
{
    FxResult result = fx_sdk_z63_menu_show(&client, api, menu_binding,
                                           menu_handle, visible);
    if (result != FX_OK) {
        return 0;
    }
    pending_show_visible = visible;
    call = CALL_MENU_SHOW;
    return 1;
}

static int submit_menu_dispatch(const FxServiceModule *api, uint32_t event,
                                uint32_t value)
{
    return submitted(fx_sdk_z63_menu_dispatch(&client, api, menu_binding,
                                              menu_handle, event, value),
                     CALL_MENU_DISPATCH);
}

static void queue_dispatch(uint32_t event, uint32_t value)
{
    if (!dispatch_allowed()) {
        return;
    }
    menu_dispatch_pending = 1;
    menu_dispatch_event = event;
    menu_dispatch_value = value;
}

static void handle_gate_get(const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (stopping) {
        wait_ticks = 0u;
        return;
    }
    if (result == FX_OK) {
        app_ready = 1;
        if (reply->value[0] == 1u) {
            if (!gate_enabled) {
                gate_enabled = 1;
                menu_failed = 0;
                stock_row_dispatched = 0;
                if (!boot_policy_enabled()) {
                    gate_enabled = 0;
                    menu_failed = 1;
                    fail_closed_pending = 1;
                    restore_stock_policy();
                }
            }
            wait_ticks = (menu_registered && menu_visible) ?
                             CFGMENU_GATE_POLL_TICKS : 0u;
        } else if (reply->value[0] == 0u) {
            int was_active = gate_enabled || menu_registered ||
                             (policy_ready && policy.master_on != 0u);
            gate_enabled = 0;
            menu_failed = 0;
            fail_closed_pending = 0;
            if (!boot_policy_disabled()) {
                restore_stock_policy();
            }
            if (was_active && menu_registered) {
                stock_row_dispatched = 0;
                wait_ticks = 0u;
            } else {
                wait_ticks = CFGMENU_GATE_POLL_TICKS;
            }
        } else {
            gate_enabled = 0;
            menu_failed = 1;
            fail_closed_pending = 1;
            restore_stock_policy();
            wait_ticks = 0u;
        }
        return;
    }
    if (result == FX_CAPABILITY || result == FX_STATE ||
        result == FX_ARGUMENT || result == FX_STALE) {
        if (gate_enabled || menu_registered ||
            (policy_ready && policy.master_on != 0u)) {
            restore_stock_policy();
        }
        gate_enabled = 0;
        menu_failed = 0;
        fail_closed_pending = 0;
        apply_pending = 0;
        if (menu_registered) {
            stock_row_dispatched = 0;
            wait_ticks = 0u;
        } else {
            wait_ticks = CFGMENU_GATE_POLL_TICKS;
        }
        return;
    }
    wait_ticks = retry_delay(result);
}

static void handle_gate_set(const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    uint32_t want = pending_set_on;
    int side_effect_ok = result == FX_OK ? 1 : 0;

    if (stopping) {
        if (result == FX_BUSY || result == FX_INTERRUPTED) {
            wait_ticks = retry_delay(result);
            return;
        }
        gate_enabled = 0;
        if (policy_ready) {
            (void)cfgmenu_gate_set_feature(&policy, CFGMENU_FEATURE_ID, 0,
                                           side_effect_ok);
        }
        wait_ticks = 0u;
        return;
    }

    if (policy_ready) {
        (void)cfgmenu_gate_set_feature(&policy, CFGMENU_FEATURE_ID,
                                       (int)(want ? 1u : 0u),
                                       side_effect_ok);
    }
    if (want == 0u) {
        gate_enabled = 0;
        restore_stock_policy();
        if (menu_registered) {
            stock_row_dispatched = 0;
        }
        wait_ticks = (result == FX_BUSY || result == FX_INTERRUPTED) ?
                         retry_delay(result) : 0u;
        return;
    }
    if (side_effect_ok && dispatch_allowed()) {
        gate_enabled = 1;
        menu_failed = 0;
        fail_closed_pending = 0;
        if (app_ready && snapshot_policy()) {
            persist_pending = 1;
        }
        queue_dispatch(FX_INPUT_ACCEPT, 1u);
        wait_ticks = 0u;
    } else {
        gate_enabled = 0;
        fail_closed_pending = 1;
        restore_stock_policy();
        if (menu_registered) {
            stock_row_dispatched = 0;
        }
        wait_ticks = (result == FX_BUSY || result == FX_INTERRUPTED) ?
                         retry_delay(result) : 0u;
    }
}

static void handle_menu_show(const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (stopping || pending_show_visible == 0u) {
        menu_visible = (result == FX_OK && pending_show_visible == 1u) ? 1 : 0;
        wait_ticks = 0u;
        return;
    }
    if (result == FX_OK) {
        menu_visible = 1;
        menu_failed = 0;
        if (policy_ready &&
            cfgmenu_gate_record_arm(&policy, CFGMENU_FEATURE_ID, 1) ==
                CFGMENU_GATE_OK &&
            snapshot_policy()) {
            queue_dispatch(FX_INPUT_CHANGE, 1u);
        } else {
            menu_failed = 1;
            fail_closed_pending = 1;
        }
        wait_ticks = 0u;
    } else if (result == FX_STALE) {
        clear_menu_row();
        wait_ticks = 0u;
    } else if (result == FX_CAPABILITY) {
        gate_enabled = 0;
        menu_failed = 0;
        restore_stock_policy();
        stock_row_dispatched = 0;
        wait_ticks = 0u;
    } else if (result == FX_BUSY || result == FX_INTERRUPTED) {
        wait_ticks = retry_delay(result);
    } else {
        menu_failed = 1;
        fail_closed_pending = 1;
        wait_ticks = 0u;
    }
}

static void handle_menu_dispatch(const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_STALE || result == FX_CAPABILITY ||
        result == FX_ARGUMENT) {
        clear_menu_row();
        wait_ticks = 0u;
        return;
    }
    if (result == FX_OK && menu_dispatch_event == FX_INPUT_CHANGE &&
        menu_dispatch_value == 0u) {
        stock_row_dispatched = 1;
    }
    menu_dispatch_pending = 0;
    wait_ticks = (result == FX_BUSY || result == FX_INTERRUPTED) ?
                     retry_delay(result) : 0u;
}

static void handle_reply(const FxServiceReply *reply)
{
    cfgmenu_call done = call;
    FxResult result = (FxResult)reply->result;
    call = CALL_NONE;
    switch (done) {
    case CALL_OPEN_MENU:
        if (open_reply_ok(reply)) {
            menu_binding = reply->value[0];
            menu_open = 1;
            wait_ticks = 0u;
        } else {
            wait_ticks = retry_delay(result);
        }
        break;
    case CALL_OPEN_GATE:
        if (open_reply_ok(reply)) {
            gate_binding = reply->value[0];
            gate_open = 1;
            wait_ticks = 0u;
        } else {
            wait_ticks = retry_delay(result);
        }
        break;
    case CALL_GATE_GET:
        handle_gate_get(reply);
        break;
    case CALL_GATE_SET:
        handle_gate_set(reply);
        break;
    case CALL_GATE_PERSIST:
        if (stopping) {
            if (result == FX_BUSY || result == FX_INTERRUPTED) {
                wait_ticks = retry_delay(result);
            } else {
                stop_persist_done = 1;
                wait_ticks = 0u;
            }
        } else if (result == FX_BUSY || result == FX_INTERRUPTED) {
            persist_pending = 1;
            wait_ticks = retry_delay(result);
        } else {
            persist_pending = 0;
            wait_ticks = 0u;
        }
        break;
    case CALL_MENU_REGISTER:
        if (result == FX_OK && reply->value[0] != 0u &&
            reply->value[0] <= UINT32_MAX) {
            menu_handle = (uint32_t)reply->value[0];
            menu_registered = 1;
            menu_visible = 0;
            menu_failed = 0;
            wait_ticks = 0u;
        } else if (result == FX_BUSY || result == FX_INTERRUPTED) {
            wait_ticks = retry_delay(result);
        } else if (stopping) {
            wait_ticks = 0u;
        } else {
            menu_failed = 1;
            fail_closed_pending = 1;
            wait_ticks = 0u;
        }
        break;
    case CALL_MENU_SHOW:
        handle_menu_show(reply);
        break;
    case CALL_MENU_DISPATCH:
        handle_menu_dispatch(reply);
        break;
    case CALL_MENU_UNREGISTER:
        if (result == FX_BUSY || result == FX_INTERRUPTED) {
            wait_ticks = retry_delay(result);
        } else {
            clear_menu_row();
            wait_ticks = 0u;
        }
        break;
    default:
        break;
    }
}

static void submit_restore_row(const FxServiceModule *api)
{
    if (!stock_row_dispatched) {
        menu_dispatch_pending = 1;
        menu_dispatch_event = FX_INPUT_CHANGE;
        menu_dispatch_value = 0u;
        if (submit_menu_dispatch(api, FX_INPUT_CHANGE, 0u)) {
            return;
        }
        menu_dispatch_pending = 0;
        wait_ticks = 1u;
        return;
    }
    if (menu_visible) {
        if (!submit_menu_show(api, 0u)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!submitted(fx_sdk_z63_menu_unregister(&client, api, menu_binding,
                                              menu_handle),
                   CALL_MENU_UNREGISTER)) {
        wait_ticks = 1u;
    }
}

static void step_normal(const FxServiceModule *api)
{
    if (wait_ticks) {
        --wait_ticks;
        return;
    }
    if (!menu_open) {
        if (!submitted(fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                                   FX_Z63_MENU_VERSION),
                       CALL_OPEN_MENU)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!gate_open) {
        if (!submitted(fx_sdk_open(&client, api, FX_Z63_GATE_BINDING,
                                   FX_Z63_GATE_VERSION),
                       CALL_OPEN_GATE)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (gate_enabled && menu_failed) {
        fail_closed_pending = 1;
    }
    if (fail_closed_pending) {
        fail_closed_pending = 0;
        if (!submit_gate_set(api, 0u)) {
            fail_closed_pending = 1;
            wait_ticks = 1u;
        }
        return;
    }
    if (!gate_enabled) {
        if (menu_registered) {
            submit_restore_row(api);
            return;
        }
        if (persist_pending && app_ready && snapshot_policy()) {
            if (submitted(fx_sdk_z63_gate_persist(&client, api, gate_binding),
                          CALL_GATE_PERSIST)) {
                return;
            }
            wait_ticks = 1u;
            return;
        }
        persist_pending = 0;
        apply_pending = 0;
        if (!submitted(fx_sdk_z63_gate_get(&client, api, gate_binding,
                                           CFGMENU_FEATURE_ID),
                       CALL_GATE_GET)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!menu_registered) {
        if (!submitted(fx_sdk_z63_menu_register(&client, api, menu_binding,
                                                CFGMENU_FEATURE_ID),
                       CALL_MENU_REGISTER)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!menu_visible) {
        if (!submit_menu_show(api, 1u)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (apply_pending) {
        uint32_t want = desired_on ? 1u : 0u;
        apply_pending = 0;
        if (want == 0u) {
            cfgmenu_feature_action_t action = policy_ready ?
                cfgmenu_gate_feature_action(&policy, CFGMENU_FEATURE_ID, 0) :
                CFGMENU_FEATURE_ACTION_INVALID;
            if (action == CFGMENU_FEATURE_ACTION_DISABLE) {
                if (!submit_gate_set(api, 0u)) {
                    apply_pending = 1;
                    wait_ticks = 1u;
                }
                return;
            }
            if (action == CFGMENU_FEATURE_ACTION_NONE) {
                gate_enabled = 0;
                restore_stock_policy();
                stock_row_dispatched = 0;
                wait_ticks = 0u;
                return;
            }
            gate_enabled = 0;
            restore_stock_policy();
            stock_row_dispatched = 0;
            fail_closed_pending = 1;
            wait_ticks = 0u;
            return;
        }
        {
            cfgmenu_feature_action_t action = policy_ready ?
                cfgmenu_gate_feature_action(&policy, CFGMENU_FEATURE_ID, 1) :
                CFGMENU_FEATURE_ACTION_INVALID;
            if (action == CFGMENU_FEATURE_ACTION_ARM) {
                if (!submit_gate_set(api, 1u)) {
                    apply_pending = 1;
                    wait_ticks = 1u;
                }
                return;
            }
            if (action == CFGMENU_FEATURE_ACTION_NONE) {
                queue_dispatch(FX_INPUT_ACCEPT, 1u);
                wait_ticks = 0u;
                return;
            }
            menu_failed = 1;
            fail_closed_pending = 1;
            wait_ticks = 0u;
            return;
        }
    }
    if (persist_pending) {
        if (!app_ready || !snapshot_policy()) {
            persist_pending = 0;
        } else if (submitted(fx_sdk_z63_gate_persist(&client, api,
                                                     gate_binding),
                             CALL_GATE_PERSIST)) {
            return;
        } else {
            wait_ticks = 1u;
            return;
        }
    }
    if (menu_dispatch_pending) {
        uint32_t event = menu_dispatch_event;
        uint32_t value = menu_dispatch_value;
        menu_dispatch_pending = 0;
        if (!dispatch_allowed()) {
            wait_ticks = 0u;
            return;
        }
        if (!submit_menu_dispatch(api, event, value)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!submitted(fx_sdk_z63_gate_get(&client, api, gate_binding,
                                       CFGMENU_FEATURE_ID),
                   CALL_GATE_GET)) {
        wait_ticks = 1u;
    }
}

static void step_stop(const FxServiceModule *api)
{
    if (stopped) {
        return;
    }
    if (wait_ticks) {
        --wait_ticks;
        return;
    }
    if (gate_enabled) {
        stop_need_persist = 1;
        if (!submit_gate_set(api, 0u)) {
            wait_ticks = 1u;
        }
        return;
    }
    if (!stop_restore_done) {
        restore_stock_policy();
        stop_restore_done = 1;
    }
    if (!stop_persist_done && stop_need_persist) {
        if (app_ready && policy_ready && gate_binding && snapshot_policy()) {
            if (submitted(fx_sdk_z63_gate_persist(&client, api, gate_binding),
                          CALL_GATE_PERSIST)) {
                return;
            }
            wait_ticks = 1u;
            return;
        }
        stop_persist_done = 1;
        persist_pending = 0;
    }
    if (menu_registered) {
        submit_restore_row(api);
        return;
    }
    stopped = 1;
    wait_ticks = 0u;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule)) {
        return FX_ARGUMENT;
    }
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) {
        return FX_ARGUMENT;
    }
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required) {
        return FX_CAPABILITY;
    }
    if (!session_ready || api->owner != session_owner ||
        api->generation != session_generation) {
        reset_session(api->owner, api->generation);
    }
    if (api->event == FX_EVENT_STOP && !stopping) {
        stopping = 1;
        stop_restore_done = 0;
        stop_persist_done = 0;
        stop_need_persist = 0;
        apply_pending = 0;
        menu_dispatch_pending = 0;
        if (persist_pending) {
            stop_need_persist = 1;
            persist_pending = 0;
        }
    } else if (!stopping && api->event == FX_EVENT_ACTION && gate_enabled) {
        desired_on = api->event_value ? 1u : 0u;
        apply_pending = 1;
        wait_ticks = 0u;
    }
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) {
            return 0;
        }
        if (taken != FX_OK) {
            client.pending = 0u;
            call = CALL_NONE;
            wait_ticks = CFGMENU_RETRY_TICKS;
            return 0;
        }
        handle_reply(&reply);
    }
    if (stopped) {
        return 0;
    }
    if (stopping) {
        step_stop(api);
        return 0;
    }
    step_normal(api);
    return 0;
}
