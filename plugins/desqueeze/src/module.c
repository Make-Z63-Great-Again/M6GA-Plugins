#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "desqueeze_policy.h"

/*
 * Z6III C2.01 catalog identity for Z63_FEATURE_DESQUEEZE. The public SDK
 * deliberately exposes only the numeric service contract, not Port headers.
 */
#define FX_Z63_DESQUEEZE_ID 23u
#define FX_Z63_DESQUEEZE_DEFAULT_RATIO FX_Z63_DESQ_125

_Static_assert(FX_Z63_MENU_VERSION == 1u, "desqueeze menu ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "desqueeze gate ABI");
_Static_assert(FX_Z63_DESQUEEZE_DEFAULT_RATIO < FX_Z63_DESQ_COUNT,
               "desqueeze default ratio");

enum {
    DS_OP_OPEN_MENU = 1,
    DS_OP_OPEN_GATE,
    DS_OP_GATE_GET,
    DS_OP_MENU_REGISTER,
    DS_OP_MENU_SHOW,
    DS_OP_ACTIVE,
    DS_OP_MENU_DISPATCH,
    DS_OP_GATE_DISABLE,
    DS_OP_STOP_GATE,
    DS_OP_STOP_PERSIST,
    DS_OP_STOP_STOCK,
    DS_OP_STOP_HIDE,
    DS_OP_STOP_UNREGISTER,
    DS_OP_STOPPED,
};

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t op;
    uint32_t setup_done;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t ready;
    uint32_t gate_on;
    uint32_t requested_ratio;
    uint32_t seen_ratio;
    uint32_t seen_before;
    uint32_t menu_handle;
    uint32_t menu_visible;
    uint64_t menu_binding;
    uint64_t gate_binding;
} DesqRuntime;

static DesqRuntime desq;

static int is_stop_op(uint32_t op) {
    return op == DS_OP_STOP_GATE || op == DS_OP_STOP_PERSIST ||
           op == DS_OP_STOP_STOCK || op == DS_OP_STOP_HIDE ||
           op == DS_OP_STOP_UNREGISTER || op == DS_OP_STOPPED;
}

static int evaluate_policy(uint32_t ratio, uint32_t *packed_rows,
                           uint64_t *rows) {
    FxZ63DesqRect rect = {
        (uint16_t)0u, (uint16_t)FX_Z63_DESQ_MOVIE_Y0,
        (uint16_t)FX_Z63_DESQ_MOVIE_WIDTH, (uint16_t)FX_Z63_DESQ_MOVIE_Y1,
    };
    uint32_t normalized = ratio < FX_Z63_DESQ_COUNT ? ratio : FX_Z63_DESQ_OFF;
    uint64_t computed = 0u;
    uint32_t numerator = fx_z63_desq_ratio_numerator(normalized);
    if (normalized != FX_Z63_DESQ_OFF &&
        (numerator <= 100u || numerator > 200u))
        return 0;
    if (!fx_z63_desq_window_in_scope(
            FX_Z63_DESQ_OUTPUT_LCD, FX_Z63_DESQ_MOVIE_CLASS, &rect))
        return 0;
    uint16_t fit_y0 = rect.y0;
    uint16_t fit_y1 = rect.y1;
    if (normalized != FX_Z63_DESQ_OFF &&
        !fx_z63_desq_fit_height(&fit_y0, &fit_y1, normalized))
        return 0;
    FxZ63DesqWindowAction action = fx_z63_desq_window_policy(
        FX_Z63_DESQ_OUTPUT_LCD, FX_Z63_DESQ_MOVIE_CLASS, &rect,
        normalized, &computed);
    if (action != FX_Z63_DESQ_WINDOW_APPLY || !computed)
        return 0;
    if (normalized != FX_Z63_DESQ_OFF) {
        if (rect.y0 != fit_y0 || rect.y1 != fit_y1)
            return 0;
        uint16_t native_y0;
        uint16_t native_y1;
        uint16_t shown_y0;
        uint16_t shown_y1;
        if (!fx_z63_desq_active_mapping(normalized, computed, &native_y0,
                                        &native_y1, &shown_y0, &shown_y1))
            return 0;
        uint16_t midpoint = (uint16_t)(((uint32_t)shown_y0 +
                                        (uint32_t)shown_y1) / 2u);
        uint16_t mapped = fx_z63_desq_map_y(midpoint, shown_y0, shown_y1,
                                            native_y0, native_y1);
        if (mapped < native_y0 || mapped >= native_y1)
            return 0;
        uint16_t shown_height = (uint16_t)(shown_y1 - shown_y0);
        uint16_t native_height = (uint16_t)(native_y1 - native_y0);
        if (!fx_z63_desq_scale_height(shown_height, shown_height,
                                      native_height))
            return 0;
        FxZ63DesqLitRect focus = {0, 0, 0, FX_Z63_DESQ_BASE_HEIGHT};
        if (!fx_z63_desq_adjust_lit_points(&focus, 1u, 0,
                                           shown_y0, shown_y1) ||
            focus.y1 < focus.y0)
            return 0;
    }
    *packed_rows = (uint32_t)computed;
    *rows = computed;
    return 1;
}

static void start_stop(void) {
    desq.stopping = 1u;
    desq.requested_ratio = FX_Z63_DESQ_OFF;
}

static FxResult submit_gate_set(const FxServiceModule *api, uint32_t on) {
    return fx_sdk_z63_gate_set(
        &desq.client, api, desq.gate_binding, FX_Z63_DESQUEEZE_ID, on);
}

static int submit_stop(const FxServiceModule *api) {
    if (desq.op == DS_OP_STOPPED || desq.op == 0u) {
        desq.stopped = 1u;
        desq.op = DS_OP_STOPPED;
        return 0;
    }
    if (!is_stop_op(desq.op))
        desq.op = DS_OP_STOP_GATE;
    if (desq.op == DS_OP_STOP_GATE) {
        if (desq.gate_binding && desq.gate_on) {
            (void)submit_gate_set(api, 0u);
            return 0;
        }
        desq.gate_on = 0u;
        desq.op = DS_OP_STOP_STOCK;
    }
    if (desq.op == DS_OP_STOP_PERSIST) {
        if (desq.gate_binding && desq.ready) {
            (void)fx_sdk_z63_gate_persist(
                &desq.client, api, desq.gate_binding);
            return 0;
        }
        desq.op = DS_OP_STOP_STOCK;
    }
    if (desq.op == DS_OP_STOP_STOCK) {
        uint32_t packed_rows = 0u;
        uint64_t rows = 0u;
        (void)evaluate_policy(FX_Z63_DESQ_OFF, &packed_rows, &rows);
        desq.seen_before = desq.seen_ratio;
        (void)fx_z63_desq_mask_delta(FX_Z63_DESQ_OFF, &desq.seen_ratio);
        if (desq.menu_handle) {
            (void)fx_sdk_z63_menu_dispatch(
                &desq.client, api, desq.menu_binding, desq.menu_handle,
                FX_INPUT_CHANGE, packed_rows);
            return 0;
        }
        desq.op = DS_OP_STOP_HIDE;
    }
    if (desq.op == DS_OP_STOP_HIDE) {
        if (desq.menu_handle && desq.menu_visible) {
            (void)fx_sdk_z63_menu_show(
                &desq.client, api, desq.menu_binding, desq.menu_handle, 0u);
            return 0;
        }
        desq.op = DS_OP_STOP_UNREGISTER;
    }
    if (desq.op == DS_OP_STOP_UNREGISTER) {
        if (desq.menu_handle) {
            (void)fx_sdk_z63_menu_unregister(
                &desq.client, api, desq.menu_binding, desq.menu_handle);
            return 0;
        }
        desq.op = DS_OP_STOPPED;
    }
    if (desq.op == DS_OP_STOPPED) {
        desq.menu_handle = 0u;
        desq.menu_visible = 0u;
        desq.stopped = 1u;
    }
    return 0;
}

static int submit_active(const FxServiceModule *api) {
    uint32_t effective = desq.gate_on ? desq.requested_ratio :
                                       FX_Z63_DESQ_OFF;
    if (desq.gate_on &&
        (!desq.menu_handle || effective == FX_Z63_DESQ_OFF)) {
        (void)submit_gate_set(api, 0u);
        desq.op = DS_OP_GATE_DISABLE;
        return 0;
    }
    uint32_t packed_rows = 0u;
    uint64_t rows = 0u;
    if (!evaluate_policy(effective, &packed_rows, &rows)) {
        (void)submit_gate_set(api, 0u);
        desq.op = DS_OP_GATE_DISABLE;
        return 0;
    }
    uint32_t old_seen = desq.seen_ratio;
    uint32_t changed = fx_z63_desq_mask_delta(effective, &desq.seen_ratio);
    if (changed && desq.menu_handle) {
        desq.seen_before = old_seen;
        (void)fx_sdk_z63_menu_dispatch(
            &desq.client, api, desq.menu_binding, desq.menu_handle,
            FX_INPUT_CHANGE, packed_rows);
        desq.op = DS_OP_MENU_DISPATCH;
        return 0;
    }
    if (!desq.menu_handle)
        desq.seen_ratio = effective;
    (void)fx_sdk_z63_gate_get(
        &desq.client, api, desq.gate_binding, FX_Z63_DESQUEEZE_ID);
    desq.op = DS_OP_GATE_GET;
    return 0;
}

static void finish_reply(const FxServiceModule *api, const FxServiceReply *reply) {
    uint32_t op = desq.op;
    FxResult result = (FxResult)reply->result;
    if (result != FX_OK) {
        if (op == DS_OP_MENU_REGISTER && result == FX_STATE) {
            desq.menu_handle = 0u;
            desq.setup_done = 1u;
            desq.op = DS_OP_ACTIVE;
        } else if (op == DS_OP_MENU_SHOW && result == FX_STALE) {
            desq.menu_handle = 0u;
            desq.menu_visible = 0u;
            desq.op = DS_OP_MENU_REGISTER;
        } else if (op == DS_OP_MENU_DISPATCH) {
            desq.seen_ratio = desq.seen_before;
            if (result == FX_STALE)
                desq.menu_handle = 0u;
            desq.op = desq.gate_on ? DS_OP_GATE_DISABLE : DS_OP_ACTIVE;
            if (desq.gate_on)
                (void)submit_gate_set(api, 0u);
        } else if (op == DS_OP_STOP_GATE) {
            desq.gate_on = 0u;
            desq.op = DS_OP_STOP_STOCK;
        } else if (op == DS_OP_STOP_PERSIST) {
            desq.op = DS_OP_STOP_STOCK;
        } else if (op == DS_OP_STOP_STOCK) {
            desq.op = DS_OP_STOP_HIDE;
        } else if (op == DS_OP_STOP_HIDE) {
            desq.op = DS_OP_STOP_UNREGISTER;
        } else if (op == DS_OP_STOP_UNREGISTER) {
            desq.op = DS_OP_STOPPED;
        }
        if (desq.stopping && !is_stop_op(desq.op))
            start_stop();
        return;
    }

    switch (op) {
    case DS_OP_OPEN_MENU:
        if (reply->value[0])
            desq.menu_binding = reply->value[0];
        desq.op = desq.menu_binding ? DS_OP_OPEN_GATE : DS_OP_OPEN_MENU;
        break;
    case DS_OP_OPEN_GATE:
        if (reply->value[0])
            desq.gate_binding = reply->value[0];
        desq.op = desq.gate_binding ? DS_OP_GATE_GET : DS_OP_OPEN_GATE;
        break;
    case DS_OP_GATE_GET:
        desq.ready = 1u;
        desq.gate_on = reply->value[0] == 1u ? 1u : 0u;
        desq.op = desq.setup_done ? DS_OP_ACTIVE : DS_OP_MENU_REGISTER;
        break;
    case DS_OP_MENU_REGISTER:
        if (!reply->value[0] || reply->value[0] > UINT32_MAX) {
            desq.menu_handle = 0u;
        } else {
            desq.menu_handle = (uint32_t)reply->value[0];
            desq.menu_visible = 0u;
        }
        desq.op = desq.menu_handle ? DS_OP_MENU_SHOW : DS_OP_ACTIVE;
        if (!desq.menu_handle)
            desq.setup_done = 1u;
        break;
    case DS_OP_MENU_SHOW:
        desq.menu_visible = 1u;
        desq.setup_done = 1u;
        desq.op = DS_OP_ACTIVE;
        break;
    case DS_OP_MENU_DISPATCH:
        desq.op = DS_OP_ACTIVE;
        break;
    case DS_OP_GATE_DISABLE:
        desq.gate_on = 0u;
        desq.op = DS_OP_ACTIVE;
        break;
    case DS_OP_STOP_GATE:
        desq.gate_on = 0u;
        desq.op = (desq.ready && desq.gate_binding) ?
                      DS_OP_STOP_PERSIST : DS_OP_STOP_STOCK;
        break;
    case DS_OP_STOP_PERSIST:
        desq.op = DS_OP_STOP_STOCK;
        break;
    case DS_OP_STOP_STOCK:
        desq.op = DS_OP_STOP_HIDE;
        break;
    case DS_OP_STOP_HIDE:
        desq.menu_visible = 0u;
        desq.op = DS_OP_STOP_UNREGISTER;
        break;
    case DS_OP_STOP_UNREGISTER:
        desq.menu_handle = 0u;
        desq.op = DS_OP_STOPPED;
        break;
    case DS_OP_STOPPED:
        desq.menu_handle = 0u;
        desq.menu_visible = 0u;
        desq.stopped = 1u;
        break;
    default:
        desq.op = DS_OP_OPEN_MENU;
        break;
    }
    if (desq.stopping && !is_stop_op(desq.op))
        start_stop();
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;

    if (desq.owner != api->owner || desq.generation != api->generation) {
        desq = (DesqRuntime){0};
        desq.owner = api->owner;
        desq.generation = api->generation;
        desq.op = DS_OP_OPEN_MENU;
        desq.requested_ratio = FX_Z63_DESQUEEZE_DEFAULT_RATIO;
        desq.seen_ratio = FX_Z63_DESQ_OFF;
    }
    if (api->event == FX_EVENT_STOP)
        start_stop();
    else if (api->event == FX_EVENT_ACTION) {
        if (api->event_value >= FX_Z63_DESQ_125 &&
            api->event_value <= FX_Z63_DESQ_200)
            desq.requested_ratio = api->event_value;
        else if (api->event_value > FX_Z63_DESQ_200)
            desq.requested_ratio = FX_Z63_DESQ_OFF;
    }
    if (desq.stopped)
        return 0;

    if (desq.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&desq.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            desq.client.pending = 0u;
            return 0;
        }
        finish_reply(api, &reply);
        return 0;
    }

    if (desq.stopping)
        return submit_stop(api);

    switch (desq.op) {
    case DS_OP_OPEN_MENU:
        (void)fx_sdk_open(&desq.client, api, FX_Z63_MENU_BINDING,
                          FX_Z63_MENU_VERSION);
        break;
    case DS_OP_OPEN_GATE:
        (void)fx_sdk_open(&desq.client, api, FX_Z63_GATE_BINDING,
                          FX_Z63_GATE_VERSION);
        break;
    case DS_OP_GATE_GET:
        (void)fx_sdk_z63_gate_get(&desq.client, api, desq.gate_binding,
                                  FX_Z63_DESQUEEZE_ID);
        break;
    case DS_OP_MENU_REGISTER:
        (void)fx_sdk_z63_menu_register(
            &desq.client, api, desq.menu_binding, FX_Z63_DESQUEEZE_ID);
        break;
    case DS_OP_MENU_SHOW:
        (void)fx_sdk_z63_menu_show(
            &desq.client, api, desq.menu_binding, desq.menu_handle, 1u);
        break;
    case DS_OP_ACTIVE:
        return submit_active(api);
    case DS_OP_GATE_DISABLE:
        (void)submit_gate_set(api, 0u);
        break;
    case DS_OP_MENU_DISPATCH:
        desq.op = DS_OP_ACTIVE;
        break;
    default:
        desq.op = DS_OP_OPEN_MENU;
        break;
    }
    return 0;
}
