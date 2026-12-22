#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "af_overlay_menu.h"
#include "af_overlay_policy.h"
#include "af_text.h"

#include <stdint.h>

#define AF_FEATURE_ID 22u
#define AF_POLL_MS 250u
#define AF_RETRY_MS 1000u

enum {
    OP_NONE = 0u,
    OP_OPEN_MENU, OP_MENU_REGISTER, OP_MENU_SHOW,
    OP_OPEN_SERVICE, OP_CONFIGURE, OP_TEXT_HANS, OP_TEXT_HANT,
    OP_QUERY, OP_NEXT_EVENT, OP_SELECT
};

static FxSdkClient client;
static AfOverlayPolicy policy;
static AfOverlayMenuPlan plan;
static uint32_t owner, generation, op, setup_step;
static uint64_t service_binding, menu_binding;
static uint64_t retry_menu_at, next_poll_at;
static uint32_t menu_handle, menu_visible, requested_on, selected_mirror;
static uint32_t observation_generation, observed_once;

static void reset_runtime(void)
{
    client = (FxSdkClient){0u, 0u};
    af_overlay_policy_init(&policy);
    af_overlay_menu_plan(&plan);
    op = setup_step = menu_handle = menu_visible = requested_on = 0u;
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
    for (i = 0u; i < (uint32_t)sizeof(*out); ++i)
        ((uint8_t *)out)[i] = 0u;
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
    menu_binding = menu_handle = menu_visible = 0u;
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
    if (!s.allowed || !s.selected) {
        if (selected_mirror || policy.gate.custom_active)
            af_overlay_policy_selected(&policy, 0, 0);
        selected_mirror = 0u;
    } else if (selected_mirror != 1u) {
        selected_mirror = 1u;
        af_overlay_policy_selected(&policy, 1, 1u);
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
            if (fx_sdk_z63_menu_register(&client, api, menu_binding,
                                          AF_FEATURE_ID) == FX_OK)
                op = OP_MENU_REGISTER;
            else {
                schedule_menu(api);
                op = OP_NONE;
            }
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_MENU_REGISTER:
        if (r->result == FX_OK && r->value[0]) {
            menu_handle = (uint32_t)r->value[0];
            if (fx_sdk_z63_menu_show(&client, api, menu_binding,
                                     menu_handle, 1u) == FX_OK)
                op = OP_MENU_SHOW;
            else {
                schedule_menu(api);
                op = OP_NONE;
            }
        } else if (r->result == FX_STATE) {
            retry_menu_at = UINT64_MAX;
            op = OP_NONE;
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_MENU_SHOW:
        if (r->result == FX_OK) {
            menu_visible = 1u;
            retry_menu_at = UINT64_MAX;
        } else {
            schedule_menu(api);
        }
        op = OP_NONE;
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
            }
        }
        op = OP_NONE;
        schedule_poll(api);
        break;
    case OP_SELECT:
        if (r->result == FX_OK && r->value[0]) {
            selected_mirror = requested_on;
            af_overlay_policy_selected(&policy, 1, requested_on);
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
