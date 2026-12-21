/* H.265 quality WLM module wired to camera.video.quality v2 and z63.menu v2.
 * Opens camera.video.quality first so menu registration can never block hook
 * service binding. Declares "H.265 码率" under 扩展功能 > 视频功能 with five
 * option rows (100% / 60% / 45% / 30% / 20%) showing real applied status. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "h265_quality_policy.h"
#include "h265_quality_service.h"

#define H265_RETRY_MS 250u
#define H265_STATUS_MS 1000u
#define H265_MENU_ROWS 6u /* [0]=subpage, [1..5]=tiers 100/60/45/30/20 */
#define H265_TIERS 5u
#define H265_OPT_IDLE 0u
#define H265_OPT_ACTIVE 1u
#define H265_OPT_FAIL 2u

enum {
    PH_IDLE = 0,
    PH_OPEN_SVC,
    PH_STATUS,
    PH_OPEN_MENU,
    PH_REG_MENU,
    PH_POLL_EVT,
    PH_APPLY,
    PH_UPDATE_MENU,
    PH_STOP_CLEAR,
    PH_STOP_UNREG,
    PH_STOP_CLOSE_MENU,
    PH_STOP_CLOSE_SVC,
    PH_STOPPED,
};

static FxSdkClient client;
static uint64_t svc_binding;
static uint64_t menu_binding;
static uint32_t m2_handle[H265_MENU_ROWS];
static uint32_t m2_reg_idx;
static uint32_t m2_poll_idx;
static uint32_t m2_upd_idx;
static uint32_t m2_upd_dirty;
static uint32_t phase;
static uint32_t stopping;
static uint32_t policy_checked;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t revision;
static uint32_t observed_tier;
static uint32_t observed_active;
static uint32_t fail_row; /* 0 = none, 1..5 = row showing 失败 */
static uint32_t pending_row; /* 0 = none, 1..5 = row being applied */
static uint32_t shown_val[H265_TIERS];
static uint32_t shown_valid;
static uint32_t stop_unreg_idx;

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void zero_bytes(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0u; i < n; ++i) b[i] = 0u;
}

static void copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void copy_ascii_id(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0;
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms) {
    retry_at = api->time_ms > UINT64_MAX - delay_ms ? UINT64_MAX : api->time_ms + delay_ms;
    phase = PH_IDLE;
}

static int policy_self_check(void) {
    uint32_t row[9] = {0};
    char label[8];
    row[0] = 1u;
    row[1] = (5376u << 16) | 8u;
    row[2] = 3024u;
    row[7] = 100u;
    if (!fx_z63_h265_label(Z63_H265_TIER_60, label, (uint32_t)sizeof(label)) ||
        label[0] != '6' || label[1] != '0' || label[2] != '%' || label[3] != '\0')
        return 0;
    if (fx_z63_h265_target_bps(100u, Z63_H265_TIER_60) != 60u) return 0;
    if (!fx_z63_h265_quality_row(Z63_H265_FIRST_ROW, Z63_H265_TIER_60,
                                 row, Z63_H265_ROW_BYTES) || row[7] != 60u)
        return 0;
    FxZ63H265PolicyConfig config;
    if (!fx_z63_h265_policy_config(Z63_H265_TIER_60, &config) ||
        config.scale_numerator != 60u || config.scale_denominator != 100u)
        return 0;
    return 1;
}

static const uint16_t k_opt_idle[] = {0x672au, 0x9009u, 0u};             /* 未选 */
static const uint16_t k_opt_active[] = {0x5df2u, 0x751fu, 0x6548u, 0u};   /* 已生效 */
static const uint16_t k_opt_fail[] = {0x5931u, 0x8d25u, 0u};             /* 失败 */

static const uint16_t k_parent_zh[] = {'H','.','2','6','5',' ',0x7801u,0x7387u,0u}; /* H.265 码率 */
static const uint16_t k_parent_en[] = {'H','.','2','6','5',' ','R','a','t','e',0u};
static const uint16_t k_t100[] = {'1','0','0','%',0u};
static const uint16_t k_t60[] = {'6','0','%',0u};
static const uint16_t k_t45[] = {'4','5','%',0u};
static const uint16_t k_t30[] = {'3','0','%',0u};
static const uint16_t k_t20[] = {'2','0','%',0u};
static const uint16_t *const k_tier_titles[H265_TIERS] = {k_t100, k_t60, k_t45, k_t30, k_t20};
static const char *const k_row_ids[H265_MENU_ROWS] = {
    "h265.tier", "h265.t100", "h265.t60", "h265.t45", "h265.t30", "h265.t20"
};

static uint32_t desired_row_val(uint32_t tier_idx) {
    if (fail_row == tier_idx + 1u) return H265_OPT_FAIL;
    if (!observed_active) return tier_idx == 0u ? H265_OPT_ACTIVE : H265_OPT_IDLE;
    return observed_tier == tier_idx ? H265_OPT_ACTIVE : H265_OPT_IDLE;
}

static void fill_options(uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16]) {
    copy_u16(options[0], FX_Z63_MENU2_OPTION_UTF16, k_opt_idle);
    copy_u16(options[1], FX_Z63_MENU2_OPTION_UTF16, k_opt_active);
    copy_u16(options[2], FX_Z63_MENU2_OPTION_UTF16, k_opt_fail);
}

static int queue_open_svc(const FxServiceModule *api) {
    FxResult r = fx_sdk_open(&client, api, FX_H265_QUALITY_BINDING, FX_H265_QUALITY_VERSION);
    if (r != FX_OK) return (int)r;
    phase = PH_OPEN_SVC;
    return 0;
}

static int queue_status(const FxServiceModule *api) {
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, svc_binding,
                                 FX_H265_QUALITY_STATUS, 0u, 0, 0u);
    if (r != FX_OK) return (int)r;
    phase = PH_STATUS;
    return 0;
}

static int queue_open_menu(const FxServiceModule *api) {
    FxResult r = fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION);
    if (r != FX_OK) return (int)r;
    phase = PH_OPEN_MENU;
    return 0;
}

static int queue_reg_menu(const FxServiceModule *api, uint32_t idx) {
    FxZ63Menu2Row row;
    zero_bytes(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_ascii_id(row.id, FX_Z63_MENU2_ID_BYTES, k_row_ids[idx]);
    row.order = (int32_t)((idx == 0u ? 10u : idx * 10u));
    row.visible = 1u;
    row.enabled = 1u;
    if (idx == 0u) {
        row.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
        row.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_parent_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_parent_en);
    } else {
        row.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        row.control = FX_Z63_MENU2_CONTROL_RADIO;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_tier_titles[idx - 1u]);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_tier_titles[idx - 1u]);
        fill_options(row.options);
        row.option_count = 3u;
        row.value = desired_row_val(idx - 1u);
    }
    FxResult r = fx_sdk_z63_menu2_register(&client, api, menu_binding, &row);
    if (r != FX_OK) return (int)r;
    phase = PH_REG_MENU;
    return 0;
}

static int queue_update_menu(const FxServiceModule *api, uint32_t tier_idx) {
    FxZ63Menu2Update upd;
    zero_bytes(&upd, (uint32_t)sizeof(upd));
    upd.handle = m2_handle[tier_idx + 1u];
    upd.value = desired_row_val(tier_idx);
    upd.visible = 1u;
    upd.enabled = 1u;
    fill_options(upd.options);
    FxResult r = fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd);
    if (r != FX_OK) return (int)r;
    phase = PH_UPDATE_MENU;
    return 0;
}

static int queue_poll_evt(const FxServiceModule *api, uint32_t idx) {
    FxResult r = fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_handle[idx + 1u]);
    if (r != FX_OK) return (int)r;
    phase = PH_POLL_EVT;
    return 0;
}

static int queue_apply(const FxServiceModule *api, uint32_t tier) {
    pending_row = tier + 1u;
    fail_row = 0u;
    if (tier == Z63_H265_TIER_100) {
        FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, svc_binding,
                                     FX_H265_QUALITY_CLEAR, 0u, 0, 0u);
        if (r != FX_OK) { fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u; return (int)r; }
        phase = PH_APPLY;
        return 0;
    }
    FxZ63H265PolicyConfig policy;
    if (!fx_z63_h265_policy_config(tier, &policy)) {
        fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u;
        return (int)FX_INTEGRITY;
    }
    FxH265QualitySet set = {
        .expected_revision = revision,
        .tier = policy.tier,
        .reserved = 0u,
        .scale_numerator = policy.scale_numerator,
        .scale_denominator = policy.scale_denominator,
        .rate_min_inclusive = policy.rate_min_inclusive,
        .rate_max_exclusive = policy.rate_max_exclusive,
        .selector_key_expected = policy.selector_key_expected,
        .eligible_rows = policy.eligible_rows,
    };
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, svc_binding,
                                 FX_H265_QUALITY_SET, 0u, &set, (uint32_t)sizeof(set));
    if (r != FX_OK) { fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u; return (int)r; }
    phase = PH_APPLY;
    return 0;
}

static int next_dirty_row(uint32_t start) {
    for (uint32_t i = start; i < H265_TIERS; ++i) {
        if (!m2_handle[i + 1u]) continue;
        if (!shown_valid || shown_val[i] != desired_row_val(i))
            return (int)i;
    }
    return -1;
}

static int handle_reply(const FxServiceModule *api, const FxServiceReply *reply) {
    if (phase == PH_OPEN_SVC) {
        if (reply->result == FX_OK && reply->value[0]) {
            svc_binding = reply->value[0];
            return queue_status(api);
        }
        schedule(api, H265_RETRY_MS);
        return 0;
    }
    if (phase == PH_STATUS) {
        if (reply->result == FX_OK && reply->bytes == (uint32_t)sizeof(FxH265QualityStatus)) {
            const uint8_t *p = reply->data;
            revision = read_u32(p + 0u);
            observed_tier = read_u32(p + 12u);
            observed_active = read_u32(p + 16u);
            if (pending_row) {
                uint32_t wanted = pending_row - 1u;
                int ok = wanted == 0u ? !observed_active : (observed_active && observed_tier == wanted);
                fail_row = ok ? 0u : pending_row;
                pending_row = 0u;
            }
            m2_upd_dirty = 1u;
        } else if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
            observed_active = 0u;
            observed_tier = 0u;
            if (pending_row) { fail_row = pending_row; pending_row = 0u; }
            m2_upd_dirty = 1u;
        }
        next_status_at = api->time_ms > UINT64_MAX - H265_STATUS_MS
            ? UINT64_MAX : api->time_ms + H265_STATUS_MS;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_OPEN_MENU) {
        if (reply->result == FX_OK && reply->value[0]) {
            menu_binding = reply->value[0];
            m2_reg_idx = 0u;
            return queue_reg_menu(api, 0u);
        }
        schedule(api, H265_RETRY_MS);
        return 0;
    }
    if (phase == PH_REG_MENU) {
        uint32_t h = 0u;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_register(&copy, &h) == FX_OK && h) {
            m2_handle[m2_reg_idx++] = h;
            if (m2_reg_idx < H265_MENU_ROWS)
                return queue_reg_menu(api, m2_reg_idx);
            shown_valid = 0u;
            m2_upd_dirty = 1u;
            phase = PH_IDLE;
            return 0;
        }
        schedule(api, H265_RETRY_MS);
        return 0;
    }
    if (phase == PH_APPLY) {
        if (reply->result != FX_OK) {
            fail_row = pending_row;
            pending_row = 0u;
            m2_upd_dirty = 1u;
        }
        return queue_status(api);
    }
    if (phase == PH_UPDATE_MENU) {
        if (reply->result == FX_OK)
            shown_val[m2_upd_idx] = desired_row_val(m2_upd_idx);
        int next = next_dirty_row(m2_upd_idx + 1u);
        if (next >= 0) {
            m2_upd_idx = (uint32_t)next;
            return queue_update_menu(api, m2_upd_idx);
        }
        shown_valid = 1u;
        m2_upd_dirty = 0u;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_POLL_EVT) {
        FxZ63Menu2Event ev;
        FxServiceReply copy = *reply;
        uint32_t clicked_idx = m2_poll_idx;
        m2_poll_idx = (m2_poll_idx + 1u) % H265_TIERS;
        if (fx_sdk_z63_menu2_take_event(&copy, &ev) == FX_OK) {
            /* Clear shown_valid so every click refreshes all 5 rows and overwrites
             * z63_menu2_select's optimistic slot->value change. */
            shown_valid = 0u;
            m2_upd_dirty = 1u;
            return queue_apply(api, clicked_idx);
        }
        phase = PH_IDLE;
        return 0;
    }
    phase = PH_IDLE;
    return 0;
}

static int stop_next(const FxServiceModule *api) {
    if (svc_binding && observed_active) {
        observed_active = 0u;
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, svc_binding,
                            FX_H265_QUALITY_CLEAR, 0u, 0, 0u) == FX_OK) {
            phase = PH_STOP_CLEAR;
            return 0;
        }
    }
    while (stop_unreg_idx < H265_MENU_ROWS) {
        uint32_t h = m2_handle[stop_unreg_idx++];
        if (menu_binding && h &&
            fx_sdk_z63_menu2_unregister(&client, api, menu_binding, h) == FX_OK) {
            m2_handle[stop_unreg_idx - 1u] = 0u;
            phase = PH_STOP_UNREG;
            return 0;
        }
    }
    if (menu_binding) {
        uint64_t b = menu_binding;
        menu_binding = 0u;
        if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, b, 0u, 0u, 0, 0u) == FX_OK) {
            phase = PH_STOP_CLOSE_MENU;
            return 0;
        }
    }
    if (svc_binding) {
        uint64_t b = svc_binding;
        svc_binding = 0u;
        if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, b, 0u, 0u, 0, 0u) == FX_OK) {
            phase = PH_STOP_CLOSE_SVC;
            return 0;
        }
    }
    phase = PH_STOPPED;
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI || base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_STATE;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!policy_checked) {
        if (!policy_self_check()) return (int)FX_INTEGRITY;
        policy_checked = 1u;
    }
    if (api->event == FX_EVENT_STOP) stopping = 1u;
    if (phase == PH_STOPPED) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            client.pending = 0u;
            phase = PH_IDLE;
            return 0;
        }
        if (stopping) { phase = PH_IDLE; return stop_next(api); }
        return handle_reply(api, &reply);
    }
    if (stopping) return stop_next(api);
    if (api->time_ms < retry_at) return 0;
    if (!svc_binding) return queue_open_svc(api);
    if (!menu_binding) return queue_open_menu(api);
    if (m2_reg_idx < H265_MENU_ROWS) return queue_reg_menu(api, m2_reg_idx);
    if (m2_upd_dirty || !shown_valid) {
        int next = next_dirty_row(0u);
        if (next >= 0) {
            m2_upd_idx = (uint32_t)next;
            return queue_update_menu(api, m2_upd_idx);
        }
        shown_valid = 1u;
        m2_upd_dirty = 0u;
    }
    if (api->time_ms >= next_status_at) return queue_status(api);
    return queue_poll_evt(api, m2_poll_idx);
}
