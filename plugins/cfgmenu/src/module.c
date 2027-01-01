/*
 * cfgmenu runtime adapter for the self-declared menu v2 row.
 *
 * The row is owned by this plugin and keeps the existing numeric gate code
 * (2) so old GATE.CFG/FXMC state remains readable through z63.gate. No
 * firmware addresses, remaining stock-menu calls, route assembly, or card I/O
 * live in this module.
 *
 * Service bindings: z63.gate, z63.menu.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "cfgmenu_menu.h"

#define CFGMENU_FEATURE_CODE 2u
#define CFGMENU_RETRY_MS 1000u

enum cfgmenu_task {
    TASK_OPEN_GATE = 1,
    TASK_OPEN_MENU,
    TASK_LOOKUP,
    TASK_GET,
    TASK_RESYNC_GET,
    TASK_REGISTER,
    TASK_EVENT,
    TASK_SET,
    TASK_UPDATE,
    TASK_PERSIST,
    TASK_EXT_REGISTER,
    TASK_EXT_EVENT,
    TASK_EXT_UPDATE
};

static FxSdkClient client;
static enum cfgmenu_task task;
static uint32_t session_owner;
static uint32_t session_generation;
static int session_ready;
static int stopping;
static uint64_t gate_binding;
static uint64_t menu_binding;
static uint32_t menu_handle;
static uint32_t ext_handle;
static uint32_t feature_code;
static uint32_t gate_value;
static int value_ready;
static int gate_open;
static int menu_open;
static int row_registered;
static int ext_registered;
static int ext_update_pending;
static uint32_t ext_poll_turn;
static uint32_t pending_value;
static int persist_after_update;
static int update_pending;
static int persist_pending;
static uint64_t retry_at, persist_at;

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static void reset_session(uint32_t owner, uint32_t generation)
{
    for (uint32_t i = 0u; i < (uint32_t)sizeof(client); ++i)
        ((uint8_t *)&client)[i] = 0u;
    task = TASK_OPEN_GATE;
    session_owner = owner;
    session_generation = generation;
    session_ready = 1;
    stopping = 0;
    gate_binding = 0u;
    menu_binding = 0u;
    menu_handle = 0u;
    ext_handle = 0u;
    feature_code = 0u;
    gate_value = 0u;
    value_ready = 0;
    gate_open = 0;
    menu_open = 0;
    row_registered = 0;
    ext_registered = 0;
    ext_update_pending = 0;
    ext_poll_turn = 0u;
    pending_value = 0u;
    persist_after_update = 0;
    update_pending = 0;
    persist_pending = 0;
    retry_at = persist_at = 0u;
}

static void retry_later(const FxServiceModule *api, uint32_t ms)
{
    retry_at = api->time_ms + ms;
}

static int submit_gate_get(const FxServiceModule *api, enum cfgmenu_task next)
{
    if (fx_sdk_z63_gate_get(&client, api, gate_binding, feature_code) != FX_OK)
        return 0;
    task = next;
    return 1;
}

static int submit_update(const FxServiceModule *api)
{
    FxZ63Menu2Update change;
    cfgmenu_menu_update(&change, menu_handle, gate_value);
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &change) != FX_OK)
        return 0;
    task = TASK_UPDATE;
    update_pending = 0;
    return 1;
}

static int submit_gate_set(const FxServiceModule *api, uint32_t value)
{
    if (fx_sdk_z63_gate_set(&client, api, gate_binding, feature_code,
                            value ? 1u : 0u) != FX_OK)
        return 0;
    pending_value = value ? 1u : 0u;
    task = TASK_SET;
    return 1;
}

static int submit_register(const FxServiceModule *api)
{
    FxZ63Menu2Row row;
    cfgmenu_menu_row(&row, gate_value);
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    task = TASK_REGISTER;
    return 1;
}

static int submit_ext_register(const FxServiceModule *api)
{
    FxZ63Menu2Row row;
    cfgmenu_ext_row(&row, gate_value);
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    task = TASK_EXT_REGISTER;
    return 1;
}

static int submit_ext_update(const FxServiceModule *api)
{
    FxZ63Menu2Update change;
    cfgmenu_menu_update(&change, ext_handle, gate_value);
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &change) != FX_OK)
        return 0;
    task = TASK_EXT_UPDATE;
    ext_update_pending = 0;
    return 1;
}

static void handle_reply(const FxServiceModule *api, FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    enum cfgmenu_task done = task;
    task = 0u;
    switch (done) {
    case TASK_OPEN_GATE:
        if (open_reply_ok(reply)) {
            gate_binding = reply->value[0];
            gate_open = 1;
        } else {
            retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    case TASK_OPEN_MENU:
        if (open_reply_ok(reply)) {
            menu_binding = reply->value[0];
            menu_open = 1;
        } else {
            retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    case TASK_LOOKUP: {
        uint32_t code = 0u;
        if (fx_sdk_z63_gate_take_lookup(reply, &code) == FX_OK &&
            code == CFGMENU_FEATURE_CODE) {
            feature_code = code;
        } else {
            feature_code = 0u;
            retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    }
    case TASK_GET:
    case TASK_RESYNC_GET:
        if (result == FX_OK && reply->value[0] <= 1u) {
            gate_value = (uint32_t)reply->value[0];
            value_ready = 1;
            if (done == TASK_RESYNC_GET) {
                update_pending = 1;
                persist_after_update = 0;
            }
        } else {
            retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    case TASK_REGISTER: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            menu_handle = handle;
            row_registered = 1;
        } else {
            retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    }
    case TASK_EXT_REGISTER: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            ext_handle = handle;
            ext_registered = 1;
        } else if (result == FX_STATE) {
            ext_registered = 1;
        } else {
            ext_registered = -1;
        }
        break;
    }
    case TASK_EVENT:
    case TASK_EXT_EVENT: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        uint32_t expect_h = (done == TASK_EXT_EVENT) ? ext_handle : menu_handle;
        if (taken == FX_EMPTY)
            break;
        if (taken == FX_OK && event.handle == expect_h &&
            event.event == FX_Z63_MENU2_CONTROL_TOGGLE && event.value <= 1u) {
            pending_value = event.value;
            if (!submit_gate_set(api, pending_value))
                retry_later(api, CFGMENU_RETRY_MS);
        } else if (taken == FX_STALE || taken == FX_CAPABILITY) {
            if (done == TASK_EXT_EVENT) { ext_registered = 0; ext_handle = 0u; }
            else { row_registered = 0; menu_handle = 0u; }
        }
        break;
    }
    case TASK_SET:
        if (result == FX_OK) {
            gate_value = pending_value;
            persist_at = 0u;
            persist_after_update = 1;
            update_pending = 1;
            if (ext_handle) ext_update_pending = 1;
        } else {
            if (!submit_gate_get(api, TASK_RESYNC_GET))
                retry_later(api, CFGMENU_RETRY_MS);
        }
        break;
    case TASK_UPDATE:
        if (result == FX_OK) {
            update_pending = 0;
            if (persist_after_update) {
                persist_after_update = 0;
                persist_pending = 1;
            }
        } else if (result == FX_STALE || result == FX_CAPABILITY) {
            row_registered = 0;
            menu_handle = 0u;
            update_pending = 0;
            persist_pending = persist_after_update;
            persist_after_update = 0;
        } else {
            retry_later(api, 500u);
            update_pending = 1;
        }
        break;
    case TASK_EXT_UPDATE:
        if (result == FX_STALE || result == FX_CAPABILITY) {
            ext_registered = 0;
            ext_handle = 0u;
        }
        break;
    case TASK_PERSIST:
        if (result == FX_OK) persist_pending = 0;
        else persist_at = api->time_ms + 3000u;
        break;
    default:
        break;
    }
}

static void advance(const FxServiceModule *api)
{
    if (client.pending || api->time_ms < retry_at)
        return;
    if (!gate_open) {
        if (fx_sdk_open(&client, api, FX_Z63_GATE_BINDING,
                        FX_Z63_GATE_VERSION) == FX_OK)
            task = TASK_OPEN_GATE;
        else
            retry_later(api, 100u);
        return;
    }
    if (!menu_open) {
        if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                        FX_Z63_MENU_VERSION) == FX_OK)
            task = TASK_OPEN_MENU;
        else
            retry_later(api, 100u);
        return;
    }
    if (!feature_code) {
        if (fx_sdk_z63_gate_lookup(&client, api, gate_binding,
                                   "cfgmenu") == FX_OK)
            task = TASK_LOOKUP;
        else
            retry_later(api, 100u);
        return;
    }
    if (!value_ready) {
        if (!submit_gate_get(api, TASK_GET))
            retry_later(api, 100u);
        return;
    }
    if (!row_registered) {
        if (update_pending) {
            if (!submit_update(api))
                retry_later(api, 100u);
        } else if (!submit_register(api)) {
            retry_later(api, 100u);
        }
        return;
    }
    if (update_pending) {
        if (!submit_update(api))
            retry_later(api, 100u);
        return;
    }
    if (!ext_registered) {
        if (!submit_ext_register(api))
            ext_registered = -1;
        return;
    }
    if (ext_update_pending && ext_handle) {
        if (!submit_ext_update(api))
            retry_later(api, 100u);
        return;
    }
    if (persist_pending && api->time_ms >= persist_at) {
        if (fx_sdk_z63_gate_persist(&client, api, gate_binding) == FX_OK)
            task = TASK_PERSIST;
        else
            persist_at = api->time_ms + 3000u;
        return;
    }
    if (ext_handle && (++ext_poll_turn & 1u)) {
        if (fx_sdk_z63_menu2_event(&client, api, menu_binding,
                                   ext_handle) == FX_OK)
            task = TASK_EXT_EVENT;
        else
            retry_later(api, 100u);
        return;
    }
    if (fx_sdk_z63_menu2_event(&client, api, menu_binding,
                               menu_handle) == FX_OK)
        task = TASK_EVENT;
    else
        retry_later(api, 100u);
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
    if (api->event == FX_EVENT_STOP)
        stopping = 1;
    if (stopping)
        return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            client.pending = 0u;
            task = 0u;
            retry_later(api, 500u);
            return 0;
        }
        handle_reply(api, &reply);
    }
    advance(api);
    return 0;
}
