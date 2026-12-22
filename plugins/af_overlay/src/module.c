#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "af_overlay_menu.h"
#include "af_overlay_policy.h"
#include "af_text.h"

#include <stdint.h>

#define AF_POLL_MS 250u
#define AF_RETRY_MS 1000u

enum {
    OP_NONE = 0u,
    OP_OPEN_MENU, OP_M2_REG, OP_M2_UPD, OP_M2_POLL,
    OP_OPEN_SERVICE, OP_CONFIGURE, OP_TEXT_HANS, OP_TEXT_HANT,
    OP_QUERY, OP_NEXT_EVENT, OP_SELECT
};

static FxSdkClient client;
static AfOverlayPolicy policy;
static AfOverlayMenuPlan plan;
static uint32_t owner, generation, op, setup_step;
static uint64_t service_binding, menu_binding;
static uint64_t retry_menu_at, next_poll_at;
static uint32_t m2_handle, m2_shown_valid, m2_shown_val, m2_allowed;
static uint32_t requested_on, selected_mirror;
static uint32_t observation_generation, observed_once;

static const uint16_t k_af_title_zh[] = u"单点 AF 主体叠加";
static const uint16_t k_af_title_en[] = u"AF overlay";
static const uint16_t k_af_help_zh[] = u"单点AF时在屏幕叠加主体识别框";
static const uint16_t k_af_help_en[] = u"Subject box in single-point AF";

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void zero_bytes(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) p[i] = 0u;
}

static void copy_id(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = '\0';
}

static void copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void reset_runtime(void)
{
    client = (FxSdkClient){0u, 0u};
    af_overlay_policy_init(&policy);
    af_overlay_menu_plan(&plan);
    op = setup_step = requested_on = 0u;
    m2_handle = m2_shown_valid = m2_shown_val = m2_allowed = 0u;
    selected_mirror = observation_generation = observed_once = 0u;
    service_binding = menu_binding = retry_menu_at = next_poll_at = 0u;
}

static void copy_config(FxZ63AfConfig *out)
{
    out->setting_af_area_key = plan.setting_af_area_key;
    out->setting_subject_key = plan.setting_subject_key;
    out->stock_page_id = plan.stock_page_id;
    out->option_page_id = plan.option_page_id;
    out->row_text_base = plan.row_text_base;
    out->menu_row_id = plan.menu_row_id;
}

static int pack_text(uint32_t language, FxZ63FeatureTextBatch *out)
{
    uint32_t count = 0u, pos = 0u, i;
    const AfTextEntry *entries = af_text_entries(language, &count);
    if (!entries || count != FX_Z63_AF_TEXT_COUNT)
        return 0;
    zero_bytes(out, (uint32_t)sizeof(*out));
    out->first_slot = 0u;
    out->slot_count = count;
    out->language = language;
    for (i = 0u; i < count; ++i) {
        uint32_t j = 0u;
        if (entries[i].slot != i)
            return 0;
        while (entries[i].text[j]) {
            if (pos >= FX_Z63_TEXT_WORDS)
                return 0;
            out->text[pos++] = entries[i].text[j++];
        }
        if (pos >= FX_Z63_TEXT_WORDS || j >= 63u)
            return 0;
        out->text[pos++] = 0u;
    }
    out->units = pos;
    return 1;
}

static void schedule_menu(const FxServiceModule *api)
{
    menu_binding = 0u;
    m2_handle = m2_shown_valid = 0u;
    retry_menu_at = api->time_ms > UINT64_MAX - AF_RETRY_MS ?
                    UINT64_MAX : api->time_ms + AF_RETRY_MS;
}

static void schedule_poll(const FxServiceModule *api)
{
    next_poll_at = api->time_ms > UINT64_MAX - AF_POLL_MS ?
                   UINT64_MAX : api->time_ms + AF_POLL_MS;
}

static void schedule_retry(const FxServiceModule *api)
{
    next_poll_at = api->time_ms > UINT64_MAX - AF_RETRY_MS ?
                   UINT64_MAX : api->time_ms + AF_RETRY_MS;
}

static int queue_m2_reg(const FxServiceModule *api)
{
    FxZ63Menu2Row row;
    zero_bytes(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "afoverly.mode");
    row.place = FX_Z63_MENU_PLACE_CAT_FOCUS;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = 20;
    copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_af_title_zh);
    copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_af_title_en);
    copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, k_af_help_zh);
    copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, k_af_help_en);
    row.value = selected_mirror ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    op = OP_M2_REG;
    return 1;
}

static int queue_m2_upd(const FxServiceModule *api, uint32_t val)
{
    FxZ63Menu2Update upd;
    zero_bytes(&upd, (uint32_t)sizeof(upd));
    upd.handle = m2_handle;
    upd.value = val ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = m2_allowed ? 1u : 0u;
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) != FX_OK)
        return 0;
    op = OP_M2_UPD;
    return 1;
}

static void handle_status(const FxServiceModule *api,
                          const FxServiceReply *reply)
{
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63AfStatus)) {
        op = OP_NONE;
        schedule_retry(api);
        return;
    }
    FxZ63AfStatus s;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(s); ++i)
        ((uint8_t *)&s)[i] = reply->data[i];
    if (m2_allowed != (s.allowed ? 1u : 0u)) {
        m2_allowed = s.allowed ? 1u : 0u;
        m2_shown_valid = 0u;
    }
    if (!s.allowed || !s.selected) {
        if (selected_mirror || policy.gate.custom_active) {
            af_overlay_policy_selected(&policy, 0, 0);
            m2_shown_valid = 0u;
        }
        selected_mirror = 0u;
    } else if (selected_mirror != 1u) {
        selected_mirror = 1u;
        af_overlay_policy_selected(&policy, 1, 1u);
        m2_shown_valid = 0u;
    }
    if (!observed_once) {
        observed_once = 1u;
        observation_generation = s.observation_generation;
    } else if (observation_generation != s.observation_generation) {
        observation_generation = s.observation_generation;
        af_overlay_policy_refresh(&policy, 0);
    }
    if (fx_sdk_z63_af_next_event(&client, api, service_binding) == FX_OK)
        op = OP_NEXT_EVENT;
    else {
        op = OP_NONE;
        schedule_poll(api);
    }
}

static void handle_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    switch (op) {
    case OP_OPEN_MENU:
        if (r->result == FX_OK && r->value[0]) {
            menu_binding = r->value[0];
            op = OP_NONE;
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_M2_REG:
        if (r->result == FX_OK && r->value[0]) {
            m2_handle = (uint32_t)r->value[0];
            m2_shown_valid = 0u;
            retry_menu_at = UINT64_MAX;
        } else if (r->result == FX_STATE) {
            retry_menu_at = UINT64_MAX;
        } else {
            schedule_menu(api);
        }
        op = OP_NONE;
        break;
    case OP_M2_UPD:
        if (r->result == FX_OK) {
            m2_shown_valid = 1u;
            m2_shown_val = selected_mirror;
        }
        op = OP_NONE;
        break;
    case OP_M2_POLL:
        op = OP_NONE;
        if (r->result == FX_OK && r->bytes >= 12u) {
            uint32_t ev = read_u32(r->data + 4u);
            uint32_t val = read_u32(r->data + 8u);
            if (ev == FX_Z63_MENU2_CONTROL_TOGGLE && m2_allowed) {
                requested_on = val & 1u;
                if (fx_sdk_z63_af_select(&client, api, service_binding,
                                         requested_on) == FX_OK) {
                    op = OP_SELECT;
                    return;
                }
            }
        }
        break;
    case OP_OPEN_SERVICE:
        if (r->result == FX_OK && r->value[0]) {
            service_binding = r->value[0];
            setup_step = 1u;
            op = OP_NONE;
        } else {
            op = OP_NONE;
            schedule_retry(api);
        }
        break;
    case OP_CONFIGURE:
        setup_step = r->result == FX_OK ? 2u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_TEXT_HANS:
        setup_step = r->result == FX_OK ? 3u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_TEXT_HANT:
        setup_step = r->result == FX_OK ? 4u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_QUERY:
        handle_status(api, r);
        break;
    case OP_NEXT_EVENT:
        if (r->result == FX_OK &&
            r->bytes == (uint32_t)sizeof(FxZ63FeatureEvent)) {
            FxZ63FeatureEvent event;
            for (uint32_t i = 0u; i < (uint32_t)sizeof(event); ++i)
                ((uint8_t *)&event)[i] = r->data[i];
            if (event.kind == FX_Z63_AF_EVENT_SELECT) {
                requested_on = event.value & 1u;
                if (fx_sdk_z63_af_select(&client, api, service_binding,
                                         requested_on) == FX_OK) {
                    op = OP_SELECT;
                    break;
                }
            } else if (event.kind == FX_Z63_AF_EVENT_RESET) {
                af_overlay_policy_rollback(&policy);
                selected_mirror = 0u;
                m2_shown_valid = 0u;
            }
        }
        op = OP_NONE;
        schedule_poll(api);
        break;
    case OP_SELECT:
        if (r->result == FX_OK && r->value[0]) {
            selected_mirror = requested_on;
            af_overlay_policy_selected(&policy, 1, requested_on);
            m2_shown_valid = 0u;
        }
        op = OP_NONE;
        schedule_poll(api);
        break;
    default:
        op = OP_NONE;
        break;
    }
}

static void submit_next(const FxServiceModule *api)
{
    if (!service_binding) {
        if (fx_sdk_open(&client, api, FX_Z63_AF_OVERLAY_BINDING,
                        FX_Z63_AF_OVERLAY_VERSION) == FX_OK)
            op = OP_OPEN_SERVICE;
        return;
    }
    if (setup_step == 1u) {
        FxZ63AfConfig config;
        copy_config(&config);
        if (fx_sdk_z63_af_configure(&client, api, service_binding,
                                    &config) == FX_OK)
            op = OP_CONFIGURE;
        return;
    }
    if (setup_step == 2u || setup_step == 3u) {
        FxZ63FeatureTextBatch batch;
        const uint32_t language = setup_step == 2u ? 0u : 1u;
        if (pack_text(language, &batch) &&
            fx_sdk_z63_af_text(&client, api, service_binding,
                               &batch) == FX_OK)
            op = setup_step == 2u ? OP_TEXT_HANS : OP_TEXT_HANT;
        return;
    }
    if (op != OP_NONE)
        return;
    if (api->time_ms < next_poll_at) {
        if (!menu_binding && retry_menu_at != UINT64_MAX &&
            api->time_ms >= retry_menu_at) {
            if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                            FX_Z63_MENU_VERSION) == FX_OK)
                op = OP_OPEN_MENU;
            return;
        }
        if (menu_binding && !m2_handle) {
            (void)queue_m2_reg(api);
            return;
        }
        if (menu_binding && m2_handle) {
            if (!m2_shown_valid || m2_shown_val != selected_mirror) {
                (void)queue_m2_upd(api, selected_mirror);
                return;
            }
            if (fx_sdk_z63_menu2_event(&client, api, menu_binding,
                                       m2_handle) == FX_OK) {
                op = OP_M2_POLL;
                return;
            }
        }
        return;
    }
    if (fx_sdk_z63_af_status(&client, api, service_binding) == FX_OK)
        op = OP_QUERY;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule) ||
        api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (api->owner != owner || api->generation != generation) {
        owner = api->owner;
        generation = api->generation;
        reset_runtime();
    }
    if (api->event == FX_EVENT_STOP) {
        af_overlay_policy_rollback(&policy);
        if (!client.pending && service_binding &&
            fx_sdk_z63_af_rollback(&client, api, service_binding) == FX_OK)
            op = OP_NONE;
        return 0;
    }
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            client.pending = 0u;
            schedule_retry(api);
            return 0;
        }
        handle_reply(api, &reply);
        return 0;
    }
    submit_next(api);
    return 0;
}
