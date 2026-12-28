#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "desqueeze_policy.h"

#define DESQ_GATE_ROW "desq.gate"

enum {
    DS_OP_OPEN_MENU = 1, DS_OP_OPEN_GATE, DS_OP_GATE_LOOKUP, DS_OP_GATE_GET,
    DS_OP_ACTIVE, DS_OP_M2_REG, DS_OP_M2_EXT_REG, DS_OP_M2_UPDATE,
    DS_OP_M2_EXT_UPDATE, DS_OP_M2_POLL, DS_OP_M2_EXT_POLL, DS_OP_GATE_SET,
    DS_OP_GATE_PERSIST, DS_OP_OPEN_VIEW, DS_OP_SET_VIEW, DS_OP_CLOSE_VIEW,
    DS_OP_STOP_UNREGISTER
};

typedef struct {
    FxSdkClient client;
    uint32_t owner, generation, op, stopping;
    uint32_t gate_code, session_gate, gate_on, requested_ratio, published_ratio;
    uint32_t gate_set_pending, gate_set_target, gate_persist_pending;
    uint32_t dispatch_ratio, dispatch_rows;
    uint32_t m2_handle, m2_shown_valid, m2_shown_idx, shown_enabled;
    uint32_t ext_handle, ext_failed, ext_shown_valid, ext_shown_on, ext_poll_turn;
    uint32_t want_ui_value, want_ui_enabled, want_ext_on;
    uint64_t menu_binding, gate_binding, view_binding;
} DesqRuntime;

static DesqRuntime desq;

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void copy_text(char *destination, uint32_t capacity, const char *source) {
    uint32_t i = 0u;
    if (!destination || !capacity) return;
    while (source && source[i] && i + 1u < capacity) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static const uint32_t k_desq_choice_ratios[FX_Z63_MENU2_OPTIONS] = {
    FX_Z63_DESQ_OFF, FX_Z63_DESQ_133, FX_Z63_DESQ_150, FX_Z63_DESQ_200,
};
static const uint16_t k_desq_title_zh[] = {0x53d8u, 0x5f62u, 0x53cdu, 0x6324u, 0x538bu, 0u}; /* 变形反挤压 */
static const uint16_t k_desq_title_en[] = {'D','e','s','q','u','e','e','z','e',0u};
static const uint16_t k_desq_opt0[] = {0x5173u, 0u}; /* 关 */
static const uint16_t k_desq_opt1[] = {'1','.','3','3','x',0u};
static const uint16_t k_desq_opt2[] = {'1','.','5','x',0u};
static const uint16_t k_desq_opt3[] = {'2','.','0','x',0u};

static void copy_u16_d(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static uint32_t desq_ratio_to_idx(uint32_t ratio) {
    for (uint32_t i = 0u; i < FX_Z63_MENU2_OPTIONS; ++i)
        if (k_desq_choice_ratios[i] == ratio) return i;
    return 0u;
}

static void desq_fill_opts(uint16_t opts[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16]) {
    copy_u16_d(opts[0], FX_Z63_MENU2_OPTION_UTF16, k_desq_opt0);
    copy_u16_d(opts[1], FX_Z63_MENU2_OPTION_UTF16, k_desq_opt1);
    copy_u16_d(opts[2], FX_Z63_MENU2_OPTION_UTF16, k_desq_opt2);
    copy_u16_d(opts[3], FX_Z63_MENU2_OPTION_UTF16, k_desq_opt3);
}

static int queue_ui_page(const FxServiceModule *api) {
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_text(row.id, (uint32_t)sizeof(row.id), "desq.mode");
    row.place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST;
    row.control = FX_Z63_MENU2_CONTROL_CHOICE;
    row.order = 30;
    copy_u16_d(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_desq_title_zh);
    copy_u16_d(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_desq_title_en);
    copy_u16_d(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"后屏实时取景与机内回放按倍率还原比例。");
    copy_u16_d(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Live view & playback desqueeze");
    desq_fill_opts(row.options);
    row.option_count = FX_Z63_MENU2_OPTIONS;
    row.value = desq_ratio_to_idx(desq.gate_on ? desq.requested_ratio : FX_Z63_DESQ_OFF);
    row.visible = desq.gate_on ? 1u : 0u;
    row.enabled = desq.gate_on;
    FxResult result = fx_sdk_z63_menu2_register(&desq.client, api, desq.menu_binding, &row);
    if (result != FX_OK) return (int)result;
    desq.op = DS_OP_M2_REG;
    return 0;
}

static int queue_ui_ext(const FxServiceModule *api) {
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_text(row.id, (uint32_t)sizeof(row.id), DESQ_GATE_ROW);
    row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = 10;
    copy_u16_d(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_desq_title_zh);
    copy_u16_d(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_desq_title_en);
    copy_u16_d(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关后屏与回放变形反挤压功能。");
    copy_u16_d(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle LCD/playback desqueeze");
    row.value = desq.gate_on ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    FxResult result = fx_sdk_z63_menu2_register(&desq.client, api, desq.menu_binding, &row);
    if (result != FX_OK) return (int)result;
    desq.op = DS_OP_M2_EXT_REG;
    return 0;
}

static int queue_ui_ext_update(const FxServiceModule *api, uint32_t on) {
    if (!desq.ext_handle) return 0;
    FxZ63Menu2Update upd = {0};
    upd.handle = desq.ext_handle;
    upd.value = on ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = 1u;
    desq.want_ext_on = on ? 1u : 0u;
    FxResult result = fx_sdk_z63_menu2_update(&desq.client, api, desq.menu_binding, &upd);
    if (result != FX_OK) return (int)result;
    desq.op = DS_OP_M2_EXT_UPDATE;
    return 0;
}

static int queue_ui_choice(const FxServiceModule *api, uint32_t value, uint32_t enabled) {
    if (!desq.m2_handle) return queue_ui_page(api);
    uint32_t idx = desq_ratio_to_idx(value);
    FxZ63Menu2Update upd = {0};
    upd.handle = desq.m2_handle;
    upd.value = idx;
    upd.visible = enabled ? 1u : 0u;
    upd.enabled = enabled ? 1u : 0u;
    desq_fill_opts(upd.options);
    desq.want_ui_value = idx;
    desq.want_ui_enabled = enabled ? 1u : 0u;
    FxResult result = fx_sdk_z63_menu2_update(&desq.client, api, desq.menu_binding, &upd);
    if (result != FX_OK) return (int)result;
    desq.op = DS_OP_M2_UPDATE;
    return 0;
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
    uint16_t open_y0 = 0u;
    uint16_t open_y1 = FX_Z63_DESQ_OPEN_Y1;
    if (normalized != FX_Z63_DESQ_OFF &&
        !fx_z63_desq_fit_open_rows(normalized, &open_y0, &open_y1))
        return 0;
    uint32_t packed = 0u;
    if (!fx_z63_desq_pack_selection(rect.y0, rect.y1, open_y0, open_y1,
                                    &packed))
        return 0;
    *packed_rows = packed;
    *rows = computed;
    return 1;
}

static int submit_active(const FxServiceModule *api) {
    if (desq.stopping || !desq.gate_on) desq.requested_ratio = FX_Z63_DESQ_OFF;
    if (desq.view_binding && !desq.requested_ratio) {
        /* Closing the exclusive binding restores stock rows even if master is off. */
        if (fx_sdk_platform(&desq.client, api, FX_BIND_CLOSE, desq.view_binding,
                            0u, 0u, 0, 0u) == FX_OK)
            desq.op = DS_OP_CLOSE_VIEW;
        return 0;
    }
    if (desq.stopping) {
        if (desq.m2_handle && fx_sdk_z63_menu2_unregister(&desq.client, api,
                desq.menu_binding, desq.m2_handle) == FX_OK)
            desq.op = DS_OP_STOP_UNREGISTER;
        return 0;
    }
    if (!desq.m2_handle) return queue_ui_page(api);
    if (!desq.ext_handle && !desq.ext_failed) return queue_ui_ext(api);
    if (!desq.gate_code) return 0;
    if (desq.gate_set_pending) {
        if (fx_sdk_z63_gate_set(&desq.client, api, desq.gate_binding,
                                desq.gate_code, desq.gate_set_target) == FX_OK)
            desq.op = DS_OP_GATE_SET;
        return 0;
    }
    if (desq.gate_persist_pending) {
        if (fx_sdk_z63_gate_persist(&desq.client, api, desq.gate_binding) == FX_OK)
            desq.op = DS_OP_GATE_PERSIST;
        return 0;
    }
    if (desq.requested_ratio && !desq.view_binding) {
        if (fx_sdk_open(&desq.client, api, FX_DESQUEEZE_BINDING, FX_DESQUEEZE_VERSION) == FX_OK)
            desq.op = DS_OP_OPEN_VIEW;
        return 0;
    }
    if (desq.requested_ratio != desq.published_ratio) {
        FxDesqueezeSet req = {0};
        uint64_t rows;
        if (!evaluate_policy(desq.requested_ratio, &req.packed_rows, &rows)) {
            desq.requested_ratio = FX_Z63_DESQ_OFF;
        } else if (fx_sdk_platform(&desq.client, api, FX_BIND_CALL, desq.view_binding,
                                   FX_DESQUEEZE_SET, 0u, &req, sizeof req) == FX_OK) {
            desq.dispatch_ratio = desq.requested_ratio;
            desq.dispatch_rows = req.packed_rows;
            desq.op = DS_OP_SET_VIEW;
        }
        return 0;
    }
    if (!desq.m2_shown_valid || desq.m2_shown_idx != desq_ratio_to_idx(desq.published_ratio) ||
        desq.shown_enabled != desq.gate_on)
        return queue_ui_choice(api, desq.published_ratio, desq.gate_on);
    if (desq.ext_handle && (!desq.ext_shown_valid || desq.ext_shown_on != desq.gate_on))
        return queue_ui_ext_update(api, desq.gate_on);
    if (desq.ext_handle && ((++desq.ext_poll_turn & 3u) == 0u)) {
        if (fx_sdk_z63_menu2_event(&desq.client, api, desq.menu_binding, desq.ext_handle) == FX_OK)
            desq.op = DS_OP_M2_EXT_POLL;
        return 0;
    }
    if (fx_sdk_z63_menu2_event(&desq.client, api, desq.menu_binding, desq.m2_handle) == FX_OK)
        desq.op = DS_OP_M2_POLL;
    return 0;
}

static void finish_reply(const FxServiceReply *reply) {
    const FxResult result = (FxResult)reply->result;
    const uint64_t value = reply->value[0];
    if (result == FX_STALE && desq.session_gate &&
        (desq.op == DS_OP_M2_EXT_UPDATE || desq.op == DS_OP_M2_EXT_POLL)) {
        desq.ext_handle = desq.gate_code = desq.gate_on = 0u;
        desq.op = DS_OP_ACTIVE;
        return;
    }
    switch (desq.op) {
    case DS_OP_OPEN_MENU:
        if (result == FX_OK && value) {
            desq.menu_binding = value;
            desq.op = DS_OP_OPEN_GATE;
        }
        return;
    case DS_OP_OPEN_GATE:
        if (result == FX_OK && value) {
            desq.gate_binding = value;
            desq.op = DS_OP_GATE_LOOKUP;
        }
        return;
    case DS_OP_GATE_LOOKUP:
        /* Without a catalog entry the Port assigns a session gate at row registration. */
        if (result == FX_EMPTY && !desq.ext_handle) break;
        if (result != FX_OK || !value || value > UINT32_MAX) return;
        desq.gate_code = (uint32_t)value;
        desq.session_gate = desq.ext_handle != 0u;
        desq.op = DS_OP_GATE_GET;
        return;
    case DS_OP_GATE_GET:
        desq.gate_on = result == FX_OK && reply->value[0] == 1u;
        break;
    case DS_OP_M2_REG:
        if (result == FX_OK && value && value <= UINT32_MAX) desq.m2_handle = (uint32_t)value;
        desq.m2_shown_valid = 0u;
        break;
    case DS_OP_M2_EXT_REG:
        if (result == FX_OK && value && value <= UINT32_MAX) desq.ext_handle = (uint32_t)value;
        else if (result != FX_BUSY) desq.ext_failed = 1u;
        desq.ext_shown_valid = 0u;
        if (desq.ext_handle && !desq.gate_code) {
            desq.op = DS_OP_GATE_LOOKUP;
            return;
        }
        break;
    case DS_OP_M2_UPDATE:
        desq.m2_shown_valid = result == FX_OK;
        desq.m2_shown_idx = desq.want_ui_value;
        desq.shown_enabled = desq.want_ui_enabled;
        if (result == FX_STALE) desq.m2_handle = 0u;
        desq.op = DS_OP_GATE_GET;
        return;
    case DS_OP_M2_EXT_UPDATE:
        desq.ext_shown_valid = result == FX_OK;
        desq.ext_shown_on = desq.want_ext_on;
        if (result == FX_STALE) desq.ext_handle = 0u;
        desq.op = DS_OP_GATE_GET;
        return;
    case DS_OP_M2_EXT_POLL:
        if (result == FX_OK && reply->bytes == sizeof(FxZ63Menu2Event) &&
            read_u32(reply->data) == desq.ext_handle && !read_u32(reply->data + 12u)) {
            uint32_t ev = read_u32(reply->data + 4u);
            uint32_t val = read_u32(reply->data + 8u);
            desq.ext_shown_valid = 0u;
            if ((ev == 1u || ev == FX_Z63_MENU2_CONTROL_TOGGLE) && val <= 1u) {
                desq.gate_set_target = val;
                desq.gate_set_pending = 1u;
            }
        } else if (result == FX_STALE) {
            desq.ext_handle = 0u;
        }
        desq.op = DS_OP_GATE_GET;
        return;
    case DS_OP_GATE_SET:
        desq.gate_set_pending = 0u;
        desq.ext_shown_valid = 0u;
        desq.m2_shown_valid = 0u;
        if (result == FX_OK) {
            desq.gate_on = desq.gate_set_target;
            if (!desq.gate_on) desq.requested_ratio = FX_Z63_DESQ_OFF;
            desq.gate_persist_pending = !desq.session_gate;
        }
        break;
    case DS_OP_GATE_PERSIST:
        if (result != FX_BUSY) desq.gate_persist_pending = 0u;
        break;
    case DS_OP_M2_POLL:
        if (result == FX_OK && reply->bytes == sizeof(FxZ63Menu2Event) &&
            read_u32(reply->data) == desq.m2_handle && !read_u32(reply->data + 12u)) {
            uint32_t ev = read_u32(reply->data + 4u);
            uint32_t val = read_u32(reply->data + 8u);
            desq.m2_shown_valid = 0u;
            if (desq.gate_on && (ev == 1u || ev == FX_Z63_MENU2_CONTROL_CHOICE) &&
                val < FX_Z63_MENU2_OPTIONS)
                desq.requested_ratio = k_desq_choice_ratios[val];
        } else if (result == FX_STALE) {
            desq.m2_handle = 0u;
            desq.requested_ratio = FX_Z63_DESQ_OFF;
        }
        desq.op = DS_OP_GATE_GET;
        return;
    case DS_OP_OPEN_VIEW:
        if (result == FX_OK && value) desq.view_binding = value;
        else desq.requested_ratio = FX_Z63_DESQ_OFF;
        break;
    case DS_OP_SET_VIEW:
        if (result == FX_OK && reply->bytes == sizeof(FxDesqueezeStatus) &&
            read_u32(reply->data) == 1u && read_u32(reply->data + 4u) == desq.dispatch_rows &&
            !read_u32(reply->data + 28u))
            desq.published_ratio = desq.dispatch_ratio;
        else desq.requested_ratio = FX_Z63_DESQ_OFF;
        break;
    case DS_OP_CLOSE_VIEW:
        if (result == FX_OK || result == FX_STALE) {
            desq.view_binding = 0u;
            desq.published_ratio = FX_Z63_DESQ_OFF;
        }
        break;
    case DS_OP_STOP_UNREGISTER:
        if (result != FX_BUSY) desq.m2_handle = 0u;
        break;
    }
    desq.op = DS_OP_ACTIVE;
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
    }
    if (api->event == FX_EVENT_STOP) desq.stopping = 1u;
    else if (api->event == FX_EVENT_ACTION && desq.gate_on && !desq.stopping)
        desq.requested_ratio = api->event_value < FX_Z63_DESQ_COUNT ? api->event_value : FX_Z63_DESQ_OFF;

    if (desq.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&desq.client, api, &reply);
        if (taken == FX_BUSY && !desq.stopping) return 0;
        if (taken != FX_OK) {
            desq.client.pending = 0u;
            reply = (FxServiceReply){.result = FX_INTEGRITY};
        }
        finish_reply(&reply);
        return 0;
    }
    if (desq.stopping) return submit_active(api);
    switch (desq.op) {
    case DS_OP_OPEN_MENU:
        (void)fx_sdk_open(&desq.client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION);
        break;
    case DS_OP_OPEN_GATE:
        (void)fx_sdk_open(&desq.client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION);
        break;
    case DS_OP_GATE_LOOKUP:
        (void)fx_sdk_z63_gate_lookup(&desq.client, api, desq.gate_binding,
                                     desq.ext_handle ? DESQ_GATE_ROW : "desqueeze");
        break;
    case DS_OP_GATE_GET:
        (void)fx_sdk_z63_gate_get(&desq.client, api, desq.gate_binding, desq.gate_code);
        break;
    case DS_OP_ACTIVE:
        return submit_active(api);
    }
    return 0;
}
