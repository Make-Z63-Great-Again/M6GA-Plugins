/* N-RAW tier WLM module wired to camera.video.codec_nraw v2 and z63.menu v2.
 * Declares "N-RAW 档位" under 扩展功能 > 视频功能 with five option rows
 * (默认 / High / Fine / Normal / Basic) showing real applied status. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "nraw_tier_policy.h"

#define NRAW_RETRY_MS 250u
#define NRAW_STATUS_MS 1000u
#define NRAW_MENU_ROWS 6u /* [0..4]=默认/High/Fine/Normal/Basic on OWN_PAGE, [5]=cat_video toggle */
#define NRAW_M3_ITEMS 3u  /* [0]=INSERT_ROW on 0x117(N-RAW), [1]=BADGE 0x3184, [2]=BADGE 0x3185 */
#define NRAW_ROWS 5u
#define NRAW_OPT_IDLE 0u
#define NRAW_OPT_ACTIVE 1u
#define NRAW_OPT_FAIL 2u

enum {
    PH_IDLE = 0,
    PH_OPEN_SVC,
    PH_REBIND,
    PH_STATUS,
    PH_OPEN_MENU,
    PH_REG_MENU,
    PH_REG_M3,
    PH_UPD_M3_BADGE,
    PH_POLL_EVT,
    PH_APPLY,
    PH_UPDATE_MENU,
    PH_EXT_UPDATE,
    PH_STOP_CLEAR,
    PH_STOP_UNREG_M3,
    PH_STOP_UNREG,
    PH_STOP_CLOSE_MENU,
    PH_STOP_CLOSE_SVC,
    PH_STOPPED,
};

static FxSdkClient client;
static uint64_t svc_binding;
static uint64_t menu_binding;
static uint32_t m2_handle[NRAW_MENU_ROWS];
static uint32_t m3_handle[NRAW_M3_ITEMS];
static uint32_t m2_reg_idx;
static uint32_t m3_reg_idx;
static uint32_t m3_badge_dirty;
static uint32_t m3_badge_idx;
static uint32_t m3_unsupported;
static uint32_t m2_poll_idx;
static uint32_t m2_upd_idx;
static uint32_t m2_upd_dirty;
static uint32_t phase;
static uint32_t stopping;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t observed_revision;
static uint32_t writable;
static uint32_t observed_tier = NRAW_TIER_NONE;
static uint32_t fail_row;
static uint32_t pending_row;
static uint32_t shown_val[NRAW_ROWS];
static uint32_t shown_valid;
static uint32_t stop_unreg_idx;
static uint32_t stop_m3_idx;
static uint32_t ext_enabled = 1u;
static uint32_t ext_poll_turn;

/* Row index -> NRAW tier value. Row 0 restores stock (CLEAR). */
static const uint32_t k_row_tier[NRAW_ROWS] = {
    NRAW_TIER_NONE, NRAW_TIER_HIGH, NRAW_TIER_FINE, NRAW_TIER_NORMAL, NRAW_TIER_BASIC
};

static const uint16_t k_opt_idle[] = {0x672au, 0x9009u, 0u};           /* 未选 */
static const uint16_t k_opt_active[] = {0x5df2u, 0x751fu, 0x6548u, 0u}; /* 已生效 */
static const uint16_t k_opt_fail[] = {0x5931u, 0x8d25u, 0u};           /* 失败 */
static const uint16_t k_parent_zh[] = {'N','-','R','A','W',' ',0x6863u,0x4f4du,0u}; /* N-RAW 档位 */
static const uint16_t k_parent_en[] = {'N','-','R','A','W',' ','T','i','e','r',0u};
static const uint16_t k_off_zh[] = {0x9ed8u, 0x8ba4u, 0u};             /* 默认 */
static const uint16_t k_off_en[] = {'D','e','f','a','u','l','t',0u};
static const uint16_t k_high_zh[] = {'H','i','g','h',0u};
static const uint16_t k_high_en[] = {'H','i','g','h',0u};
static const uint16_t k_fine[] = {'F','i','n','e',0u};
static const uint16_t k_norm[] = {'N','o','r','m','a','l',0u};
static const uint16_t k_basic[] = {'B','a','s','i','c',0u};
static const uint16_t *const k_titles_zh[NRAW_ROWS] = {k_off_zh, k_high_zh, k_fine, k_norm, k_basic};
static const uint16_t *const k_titles_en[NRAW_ROWS] = {k_off_en, k_high_en, k_fine, k_norm, k_basic};
static const char *const k_row_ids[NRAW_MENU_ROWS] = {
    "nraw.off", "nraw.high", "nraw.fine", "nraw.norm", "nraw.bas", "nrawtier.gate"
};

static const uint16_t *tier_badge_label(void) {
    if (!ext_enabled) return u"";
    if (observed_tier == NRAW_TIER_HIGH) return k_high_zh;
    if (observed_tier == NRAW_TIER_FINE) return k_fine;
    if (observed_tier == NRAW_TIER_NORMAL) return k_norm;
    if (observed_tier == NRAW_TIER_BASIC) return k_basic;
    return k_off_zh;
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

static uint32_t desired_row_val(uint32_t row_idx) {
    if (fail_row == row_idx + 1u) return NRAW_OPT_FAIL;
    return observed_tier == k_row_tier[row_idx] ? NRAW_OPT_ACTIVE : NRAW_OPT_IDLE;
}

static void fill_options(uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16]) {
    copy_u16(options[0], FX_Z63_MENU2_OPTION_UTF16, k_opt_idle);
    copy_u16(options[1], FX_Z63_MENU2_OPTION_UTF16, k_opt_active);
    copy_u16(options[2], FX_Z63_MENU2_OPTION_UTF16, k_opt_fail);
}

static int queue_open_svc(const FxServiceModule *api) {
    FxResult r = fx_sdk_open(&client, api, FX_Z63_NRAW_BINDING, FX_Z63_NRAW_VERSION);
    if (r != FX_OK) return (int)r;
    phase = PH_OPEN_SVC;
    return 0;
}

static int queue_status(const FxServiceModule *api) {
    FxResult r = fx_sdk_z63_nraw_status(&client, api, svc_binding);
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
    row.order = (int32_t)((idx + 1u) * 10u);
    row.visible = 1u;
    row.enabled = 1u;
    if (idx == 5u) {
        row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = 20;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_parent_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_parent_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关 N-RAW 压缩档位功能。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle N-RAW tier feature.");
        row.value = ext_enabled ? 1u : 0u;
    } else {
        row.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        row.control = FX_Z63_MENU2_CONTROL_RADIO;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_titles_zh[idx]);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_titles_en[idx]);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"为该 N-RAW 规格单独选择压缩画质档位。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Set tier for this N-RAW mode.");
        fill_options(row.options);
        row.option_count = 3u;
        row.value = desired_row_val(idx);
    }
    FxResult r = fx_sdk_z63_menu2_register(&client, api, menu_binding, &row);
    if (r != FX_OK) return (int)r;
    phase = PH_REG_MENU;
    return 0;
}

static int queue_reg_m3(const FxServiceModule *api, uint32_t idx) {
    FxResult r;
    if (idx == 0u) {
        FxZ63Menu3Insert ins;
        zero_bytes(&ins, (uint32_t)sizeof(ins));
        ins.size = (uint32_t)sizeof(ins);
        ins.version = FX_Z63_MENU3_VERSION;
        ins.group = 2u;
        ins.page_id = FX_Z63_M3_PAGE_VIDEO_TONE;
        ins.anchor_row_id = FX_Z63_M3_ROW_NRAW_A_NLOG;
        ins.position = FX_Z63_M3_POS_AFTER;
        ins.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
        ins.order = 20;
        copy_ascii_id(ins.id, FX_Z63_MENU3_ID_BYTES, "nraw.tier.v3");
        copy_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, k_parent_zh);
        copy_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, k_parent_en);
        copy_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"在 N-RAW 下选择压缩档位。");
        copy_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Pick N-RAW quality tier.");
        ins.cond[0].kind = FX_Z63_M3_COND_PARENT_ROW_EQ;
        ins.cond[0].value = FX_Z63_M3_ROW_NRAW_A;
        ins.cond[1].kind = FX_Z63_M3_COND_PARENT_ROW_EQ;
        ins.cond[1].flags = FX_Z63_M3_COND_OR;
        ins.cond[1].value = FX_Z63_M3_ROW_NRAW_B;
        r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                            &ins, (uint32_t)sizeof(ins));
    } else {
        FxZ63Menu3Badge bg;
        zero_bytes(&bg, (uint32_t)sizeof(bg));
        bg.size = (uint32_t)sizeof(bg);
        bg.version = FX_Z63_MENU3_VERSION;
        bg.group = 2u;
        bg.page_id = FX_Z63_M3_PAGE_VIDEO_FILE;
        bg.row_id = (idx == 1u) ? FX_Z63_M3_ROW_NRAW_A : FX_Z63_M3_ROW_NRAW_B;
        copy_u16(bg.label, FX_Z63_MENU3_LIST_LABEL_UTF16, tier_badge_label());
        r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND), 0u,
                            &bg, (uint32_t)sizeof(bg));
    }
    if (r != FX_OK) return (int)r;
    phase = PH_REG_M3;
    return 0;
}

static int queue_m3_badge(const FxServiceModule *api, uint32_t idx) {
    FxZ63Menu3Badge bg;
    zero_bytes(&bg, (uint32_t)sizeof(bg));
    bg.size = (uint32_t)sizeof(bg);
    bg.version = FX_Z63_MENU3_VERSION;
    bg.group = 2u;
    bg.page_id = FX_Z63_M3_PAGE_VIDEO_FILE;
    bg.row_id = (idx == 0u) ? FX_Z63_M3_ROW_NRAW_A : FX_Z63_M3_ROW_NRAW_B;
    copy_u16(bg.label, FX_Z63_MENU3_LIST_LABEL_UTF16, tier_badge_label());
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                 FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND), 0u,
                                 &bg, (uint32_t)sizeof(bg));
    if (r != FX_OK) return (int)r;
    phase = PH_UPD_M3_BADGE;
    return 0;
}

static int queue_update_menu(const FxServiceModule *api, uint32_t row_idx) {
    FxZ63Menu2Update upd;
    zero_bytes(&upd, (uint32_t)sizeof(upd));
    upd.handle = m2_handle[row_idx];
    upd.value = desired_row_val(row_idx);
    upd.visible = ext_enabled ? 1u : 0u;
    upd.enabled = 1u;
    fill_options(upd.options);
    FxResult r = fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd);
    if (r != FX_OK) return (int)r;
    phase = PH_UPDATE_MENU;
    return 0;
}

static int queue_poll_evt(const FxServiceModule *api, uint32_t row_idx) {
    FxResult r = fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_handle[row_idx]);
    if (r != FX_OK) return (int)r;
    phase = PH_POLL_EVT;
    return 0;
}

static int queue_apply(const FxServiceModule *api, uint32_t row_idx) {
    pending_row = row_idx + 1u;
    fail_row = 0u;
    uint32_t tier = k_row_tier[row_idx];
    if (tier == NRAW_TIER_NONE) {
        FxResult r = fx_sdk_z63_nraw_restore(&client, api, svc_binding);
        if (r != FX_OK) { fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u; return (int)r; }
        phase = PH_APPLY;
        return 0;
    }
    nraw_tier_policy_config_t config;
    if (!nraw_tier_policy_config(&config)) {
        fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u;
        return (int)FX_INTEGRITY;
    }
    FxZ63NrawPolicySet set;
    zero_bytes(&set, (uint32_t)sizeof(set));
    set.expected_revision = observed_revision;
    set.tier = tier;
    set.type = config.type;
    set.index_count = config.index_count;
    set.factor_den = config.factor_den;
    set.bytes_align = config.bytes_align;
    set.open_rows = config.open_rows;
    set.open_width_min = config.open_width_min;
    set.open_width_max = config.open_width_max;
    set.open_usable_bytes = config.open_usable_bytes;
    set.cap_index = config.cap_index;
    set.row_count = config.row_count;
    set.row_pair = config.row_pair;
    set.row_high_index = config.row_high_index;
    set.row_norm_index = config.row_norm_index;
    set.row_bias = config.row_bias;
    set.row_den = config.row_den;
    for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i)
        set.factor10[i] = config.factor10[i];
    for (uint32_t t = 0u; t < NRAW_TIER_TIER_COUNT; ++t) {
        for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i) {
            set.lease_map[t][i] = config.lease_map[t][i];
            set.open_lease_map[t][i] = config.open_lease_map[t][i];
        }
    }
    FxResult r = fx_sdk_z63_nraw_set(&client, api, svc_binding, &set);
    if (r != FX_OK) { fail_row = pending_row; pending_row = 0u; m2_upd_dirty = 1u; return (int)r; }
    phase = PH_APPLY;
    return 0;
}

static int next_dirty_row(uint32_t start) {
    for (uint32_t i = start; i < NRAW_ROWS; ++i) {
        if (!m2_handle[i]) continue;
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
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REBIND) {
        if (reply->result == FX_OK || reply->result == FX_STALE)
            svc_binding = 0u;
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_STATUS) {
        nraw_tier_codec_status_t st;
        int valid = reply->result == FX_OK &&
                    nraw_tier_parse_codec_status(reply->data, reply->bytes, &st);
        const int owned = valid && st.bound && st.owner == api->owner &&
                          st.generation == api->generation;
        const int confirmed = owned && (!pending_row || st.revision == observed_revision + 1u);
        writable = confirmed && st.writable && st.revision != UINT32_MAX;
        if (confirmed) {
            observed_revision = st.revision;
            if (observed_tier != st.observed_tier) m3_badge_dirty = 1u;
            observed_tier = st.observed_tier;
            if (pending_row) {
                uint32_t wanted = k_row_tier[pending_row - 1u];
                fail_row = observed_tier == wanted ? 0u : pending_row;
                pending_row = 0u;
            }
            m2_upd_dirty = 1u;
        } else if (reply->result != FX_BUSY) {
            if (observed_tier != NRAW_TIER_NONE) m3_badge_dirty = 1u;
            observed_tier = NRAW_TIER_NONE;
            if (pending_row) { fail_row = pending_row; pending_row = 0u; }
            m2_upd_dirty = 1u;
            /* Release a stale lease or unconfirmed idle mutation. A malformed
             * frame report alone must never tear down an ongoing recording. */
            if (((valid && (!owned || st.writable)) || reply->result == FX_STALE ||
                 reply->result == FX_INTERRUPTED) &&
                fx_sdk_platform(&client, api, FX_BIND_CLOSE, svc_binding, 0u, 0u, 0, 0u) == FX_OK) {
                phase = PH_REBIND;
                return 0;
            }
        }
        next_status_at = api->time_ms > UINT64_MAX - NRAW_STATUS_MS
            ? UINT64_MAX : api->time_ms + NRAW_STATUS_MS;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_OPEN_MENU) {
        if (reply->result == FX_OK && reply->value[0]) {
            menu_binding = reply->value[0];
            m2_reg_idx = 0u;
            return queue_reg_menu(api, 0u);
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REG_MENU) {
        uint32_t h = 0u;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_register(&copy, &h) == FX_OK && h) {
            m2_handle[m2_reg_idx++] = h;
            if (m2_reg_idx < NRAW_MENU_ROWS)
                return queue_reg_menu(api, m2_reg_idx);
            m3_reg_idx = 0u;
            shown_valid = 0u;
            m2_upd_dirty = 1u;
            phase = PH_IDLE;
            return 0;
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REG_M3) {
        if (reply->result == FX_OK && reply->value[0]) {
            m3_handle[m3_reg_idx++] = (uint32_t)reply->value[0];
            if (m3_reg_idx < NRAW_M3_ITEMS)
                return queue_reg_m3(api, m3_reg_idx);
            m3_badge_dirty = 0u;
        } else if (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT) {
            m3_unsupported = 1u;
            m3_reg_idx = NRAW_M3_ITEMS;
        }
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_UPD_M3_BADGE) {
        if (++m3_badge_idx < 2u) return queue_m3_badge(api, m3_badge_idx);
        m3_badge_idx = 0u;
        m3_badge_dirty = 0u;
        phase = PH_IDLE;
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
    if (phase == PH_EXT_UPDATE) {
        m3_badge_dirty = 1u;
        m2_upd_dirty = 1u;
        if (!ext_enabled && observed_tier != NRAW_TIER_NONE)
            return queue_apply(api, 0u);
        phase = PH_IDLE;
        return 0;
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
        m2_poll_idx = (m2_poll_idx + 1u) % (NRAW_ROWS + 1u);
        if (fx_sdk_z63_menu2_take_event(&copy, &ev) == FX_OK) {
            if (clicked_idx == NRAW_ROWS) {
                if (ev.handle == m2_handle[5u] && !ev.reserved &&
                    ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && ev.value <= 1u) {
                    ext_enabled = ev.value;
                    m3_badge_dirty = 1u;
                    shown_valid = 0u;
                    m2_upd_dirty = 1u;
                    if (!m3_unsupported) {
                        if (!ext_enabled && m3_handle[0u]) {
                            uint32_t h = m3_handle[0u];
                            m3_handle[0u] = 0u;
                            if (fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                                FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                                                &h, (uint32_t)sizeof(h)) == FX_OK) {
                                phase = PH_EXT_UPDATE;
                                return 0;
                            }
                        } else if (ext_enabled && !m3_handle[0u]) {
                            m3_reg_idx = 0u;
                        }
                    }
                    if (!ext_enabled && observed_tier != NRAW_TIER_NONE)
                        return queue_apply(api, 0u);
                }
                phase = PH_IDLE;
                return 0;
            }
            shown_valid = 0u;
            m2_upd_dirty = 1u;
            if (ev.handle == m2_handle[clicked_idx] && !ev.reserved &&
                (ev.event == 1u || ev.event == FX_Z63_MENU2_CONTROL_RADIO) && ev.value <= NRAW_OPT_FAIL) {
                if (ext_enabled && writable) return queue_apply(api, clicked_idx);
                fail_row = clicked_idx + 1u;
            }
        }
        phase = PH_IDLE;
        return 0;
    }
    phase = PH_IDLE;
    return 0;
}

static int stop_next(const FxServiceModule *api) {
    if (svc_binding && (observed_tier != NRAW_TIER_NONE || pending_row)) {
        observed_tier = NRAW_TIER_NONE;
        pending_row = 0u;
        if (fx_sdk_z63_nraw_restore(&client, api, svc_binding) == FX_OK) {
            phase = PH_STOP_CLEAR;
            return 0;
        }
    }
    while (stop_m3_idx < NRAW_M3_ITEMS) {
        uint32_t h = m3_handle[stop_m3_idx++];
        if (menu_binding && h &&
            fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                            &h, (uint32_t)sizeof(h)) == FX_OK) {
            m3_handle[stop_m3_idx - 1u] = 0u;
            phase = PH_STOP_UNREG_M3;
            return 0;
        }
    }
    while (stop_unreg_idx < NRAW_MENU_ROWS) {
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
        if (stopping) {
            if (phase == PH_OPEN_SVC && reply.result == FX_OK) svc_binding = reply.value[0];
            if (phase == PH_OPEN_MENU && reply.result == FX_OK) menu_binding = reply.value[0];
            if (phase == PH_REBIND && reply.result == FX_OK) svc_binding = 0u;
            phase = PH_IDLE;
            return stop_next(api);
        }
        return handle_reply(api, &reply);
    }
    if (stopping) return stop_next(api);
    if (api->time_ms < retry_at) return 0;
    if (!svc_binding) return queue_open_svc(api);
    if (!menu_binding) return queue_open_menu(api);
    if (m2_reg_idx < NRAW_MENU_ROWS) return queue_reg_menu(api, m2_reg_idx);
    if (!m3_unsupported && m3_reg_idx < NRAW_M3_ITEMS) return queue_reg_m3(api, m3_reg_idx);
    if (!m3_unsupported && m3_badge_dirty && m3_reg_idx >= NRAW_M3_ITEMS) {
        m3_badge_idx = 0u;
        return queue_m3_badge(api, 0u);
    }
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
    (void)ext_poll_turn;
    return queue_poll_evt(api, m2_poll_idx);
}
