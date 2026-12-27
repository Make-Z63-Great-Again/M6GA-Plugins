/* N-RAW tier WLM module wired to camera.video.codec_nraw v2 and z63.menu v3.
 * Registers Fine / Basic as MUTEX_OPTION rows directly inside Nikon's stock
 * "视频品质（N-RAW）" page (2:0x0119) alongside stock High (0x31b6) and Normal
 * (0x31b7), keeps an ON/OFF gate switch in 扩展功能 > 视频功能, and binds
 * status badges onto 0x116's N-RAW rows (0x3184 / 0x3185). */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "nraw_tier_policy.h"

#define NRAW_RETRY_MS 250u
#define NRAW_STATUS_MS 1000u
#define NRAW_M3_ITEMS 4u /* [0]=Fine mutex, [1]=Basic mutex, [2]=badge 0x3184, [3]=badge 0x3185 */
#define NRAW_M3_GROUP_KEY 1u

enum {
    PH_IDLE = 0,
    PH_OPEN_SVC,
    PH_REBIND,
    PH_STATUS,
    PH_OPEN_MENU,
    PH_REG_GATE,
    PH_REG_M3,
    PH_SYNC_M3,
    PH_UPD_M3_BADGE,
    PH_POLL_GATE,
    PH_POLL_M3,
    PH_APPLY,
    PH_EXT_UNREG_M3,
    PH_STOP_CLEAR,
    PH_STOP_UNREG_M3,
    PH_STOP_UNREG_GATE,
    PH_STOP_CLOSE_MENU,
    PH_STOP_CLOSE_SVC,
    PH_STOPPED,
};

static FxSdkClient client;
static uint64_t svc_binding;
static uint64_t menu_binding;
static uint32_t gate_handle;
static uint32_t m3_handle[NRAW_M3_ITEMS];
static uint32_t m3_reg_idx;
static uint32_t m3_sync_dirty;
static uint32_t m3_sync_idx;
static uint32_t m3_badge_dirty;
static uint32_t m3_badge_idx;
static uint32_t m3_unsupported;
static uint32_t phase;
static uint32_t stopping;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t observed_revision;
static uint32_t writable;
static uint32_t observed_tier = NRAW_TIER_NONE;
static uint32_t pending_apply;
static uint32_t ext_enabled = 1u;
static uint32_t ext_unreg_idx;
static uint32_t stop_m3_idx;
static uint32_t poll_turn;

static const uint16_t k_parent_zh[] = {'N','-','R','A','W',' ',0x6863u,0x4f4du,0u}; /* N-RAW 档位 */
static const uint16_t k_parent_en[] = {'N','-','R','A','W',' ','T','i','e','r',0u};
static const uint16_t k_off_zh[] = {0x9ed8u, 0x8ba4u, 0u}; /* 默认 */
static const uint16_t k_high[] = {'H','i','g','h',0u};
static const uint16_t k_fine[] = {'F','i','n','e',0u};
static const uint16_t k_norm[] = {'N','o','r','m','a','l',0u};
static const uint16_t k_basic[] = {'B','a','s','i','c',0u};

static const uint16_t *tier_badge_label(void) {
    if (!ext_enabled) return u"";
    if (observed_tier == NRAW_TIER_HIGH) return k_high;
    if (observed_tier == NRAW_TIER_FINE) return k_fine;
    if (observed_tier == NRAW_TIER_NORMAL) return k_norm;
    if (observed_tier == NRAW_TIER_BASIC) return k_basic;
    return k_off_zh;
}

static void zero_bytes(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0u; i < n; ++i) b[i] = 0u;
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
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

static int queue_reg_gate(const FxServiceModule *api) {
    FxZ63Menu2Row row;
    zero_bytes(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_ascii_id(row.id, FX_Z63_MENU2_ID_BYTES, "nrawtier.gate");
    row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = 20;
    copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_parent_zh);
    copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_parent_en);
    copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关 N-RAW 压缩档位功能。");
    copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle N-RAW tier feature.");
    row.value = ext_enabled ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    FxResult r = fx_sdk_z63_menu2_register(&client, api, menu_binding, &row);
    if (r != FX_OK) return (int)r;
    phase = PH_REG_GATE;
    return 0;
}

static int queue_reg_m3(const FxServiceModule *api, uint32_t idx) {
    FxResult r;
    if (idx < 2u) {
        FxZ63Menu3Mutex mx;
        zero_bytes(&mx, (uint32_t)sizeof(mx));
        mx.size = (uint32_t)sizeof(mx);
        mx.version = FX_Z63_MENU3_VERSION;
        mx.group = 2u;
        mx.page_id = FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY;
        mx.group_key = NRAW_M3_GROUP_KEY;
        mx.option_id = idx == 0u ? FX_Z63_M3_ROW_NRAW_FINE : FX_Z63_M3_ROW_NRAW_BASIC;
        mx.flags = FX_Z63_M3_FLAG_KEEP_GATE;
        mx.order = idx == 0u ? 15 : 25;
        copy_ascii_id(mx.id, FX_Z63_MENU3_ID_BYTES, idx == 0u ? "nraw.fine" : "nraw.bas");
        copy_ascii_id(mx.badge, FX_Z63_MENU3_BADGE_BYTES, idx == 0u ? "Fine" : "Basic");
        copy_u16(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, idx == 0u ? k_fine : k_basic);
        copy_u16(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, idx == 0u ? k_fine : k_basic);
        copy_u16(mx.help_zh, FX_Z63_MENU3_HELP_UTF16, u"切换 N-RAW 压缩档位；选原厂恢复。");
        copy_u16(mx.help_en, FX_Z63_MENU3_HELP_UTF16, u"Select N-RAW quality tier.");
        r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), 0u,
                            &mx, (uint32_t)sizeof(mx));
    } else {
        FxZ63Menu3Badge bg;
        zero_bytes(&bg, (uint32_t)sizeof(bg));
        bg.size = (uint32_t)sizeof(bg);
        bg.version = FX_Z63_MENU3_VERSION;
        bg.group = 2u;
        bg.page_id = FX_Z63_M3_PAGE_VIDEO_FILE;
        bg.row_id = (idx == 2u) ? FX_Z63_M3_ROW_NRAW_A : FX_Z63_M3_ROW_NRAW_B;
        copy_u16(bg.label, FX_Z63_MENU3_LIST_LABEL_UTF16, tier_badge_label());
        r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND), 0u,
                            &bg, (uint32_t)sizeof(bg));
    }
    if (r != FX_OK) return (int)r;
    phase = PH_REG_M3;
    return 0;
}

static int queue_m3_sync(const FxServiceModule *api, uint32_t idx) {
    uint32_t want_tier = idx == 0u ? NRAW_TIER_FINE : NRAW_TIER_BASIC;
    FxZ63Menu3SetValue sv = {m3_handle[idx], observed_tier == want_tier ? 1 : 0};
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                 FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                 &sv, (uint32_t)sizeof(sv));
    if (r != FX_OK) return (int)r;
    phase = PH_SYNC_M3;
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

static int queue_apply(const FxServiceModule *api, uint32_t tier) {
    pending_apply = 1u;
    if (tier == NRAW_TIER_NONE) {
        FxResult r = fx_sdk_z63_nraw_restore(&client, api, svc_binding);
        if (r != FX_OK) { pending_apply = 0u; m3_sync_dirty = 1u; return (int)r; }
        phase = PH_APPLY;
        return 0;
    }
    nraw_tier_policy_config_t config;
    if (!nraw_tier_policy_config(&config)) {
        pending_apply = 0u; m3_sync_dirty = 1u;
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
    if (r != FX_OK) { pending_apply = 0u; m3_sync_dirty = 1u; return (int)r; }
    phase = PH_APPLY;
    return 0;
}

static int queue_ext_unreg_next(const FxServiceModule *api) {
    while (ext_unreg_idx < 2u) {
        uint32_t h = m3_handle[ext_unreg_idx++];
        if (h && fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                 FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                                 &h, (uint32_t)sizeof(h)) == FX_OK) {
            m3_handle[ext_unreg_idx - 1u] = 0u;
            phase = PH_EXT_UNREG_M3;
            return 0;
        }
    }
    m3_badge_dirty = 1u;
    if (observed_tier != NRAW_TIER_NONE) return queue_apply(api, NRAW_TIER_NONE);
    phase = PH_IDLE;
    return 0;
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
        const int confirmed = owned && (!pending_apply || st.revision == observed_revision + 1u);
        writable = confirmed && st.writable && st.revision != UINT32_MAX;
        if (confirmed) {
            observed_revision = st.revision;
            if (observed_tier != st.observed_tier) {
                m3_badge_dirty = 1u;
                m3_sync_dirty = 1u;
            }
            observed_tier = st.observed_tier;
            if (pending_apply) { pending_apply = 0u; m3_sync_dirty = 1u; }
        } else if (reply->result != FX_BUSY) {
            if (observed_tier != NRAW_TIER_NONE) {
                m3_badge_dirty = 1u;
                m3_sync_dirty = 1u;
            }
            observed_tier = NRAW_TIER_NONE;
            if (pending_apply) { pending_apply = 0u; m3_sync_dirty = 1u; }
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
            return queue_reg_gate(api);
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REG_GATE) {
        uint32_t h = 0u;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_register(&copy, &h) == FX_OK && h) {
            gate_handle = h;
            m3_reg_idx = ext_enabled ? 0u : 2u;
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
            m3_sync_dirty = 1u;
        } else if (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT) {
            m3_unsupported = 1u;
            m3_reg_idx = NRAW_M3_ITEMS;
        }
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_SYNC_M3) {
        if (++m3_sync_idx < 2u && m3_handle[m3_sync_idx])
            return queue_m3_sync(api, m3_sync_idx);
        m3_sync_idx = 0u;
        m3_sync_dirty = 0u;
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
            pending_apply = 0u;
            m3_sync_dirty = 1u;
        }
        return queue_status(api);
    }
    if (phase == PH_EXT_UNREG_M3) return queue_ext_unreg_next(api);
    if (phase == PH_POLL_GATE) {
        FxZ63Menu2Event ev;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_event(&copy, &ev) == FX_OK &&
            ev.handle == gate_handle && !ev.reserved &&
            ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && ev.value <= 1u) {
            ext_enabled = ev.value;
            m3_badge_dirty = 1u;
            if (!m3_unsupported) {
                if (!ext_enabled) {
                    ext_unreg_idx = 0u;
                    return queue_ext_unreg_next(api);
                }
                if (!m3_handle[0u] || !m3_handle[1u]) m3_reg_idx = 0u;
            }
            if (!ext_enabled && observed_tier != NRAW_TIER_NONE)
                return queue_apply(api, NRAW_TIER_NONE);
        }
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_POLL_M3) {
        if (reply->result == FX_OK && reply->bytes == sizeof(FxZ63Menu3Event)) {
            const uint8_t *d = reply->data;
            uint32_t eh = read_u32_le(d), ek = read_u32_le(d + 4u);
            uint32_t pg = read_u32_le(d + 12u), ro = read_u32_le(d + 16u);
            if (pg == FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY &&
                (eh == m3_handle[0u] || eh == m3_handle[1u])) {
                if (ek == FX_Z63_M3_EV_MUTEX_SELECT) {
                    uint32_t want = ro == FX_Z63_M3_ROW_NRAW_FINE ? NRAW_TIER_FINE
                                  : (ro == FX_Z63_M3_ROW_NRAW_BASIC ? NRAW_TIER_BASIC : NRAW_TIER_NONE);
                    if (want != NRAW_TIER_NONE && ext_enabled && writable)
                        return queue_apply(api, want);
                    m3_sync_dirty = 1u;
                } else if (ek == FX_Z63_M3_EV_STOCK_SELECT) {
                    if (observed_tier != NRAW_TIER_NONE && writable)
                        return queue_apply(api, NRAW_TIER_NONE);
                    m3_sync_dirty = 1u;
                }
            }
        }
        phase = PH_IDLE;
        return 0;
    }
    phase = PH_IDLE;
    return 0;
}

static int stop_next(const FxServiceModule *api) {
    if (svc_binding && (observed_tier != NRAW_TIER_NONE || pending_apply)) {
        observed_tier = NRAW_TIER_NONE;
        pending_apply = 0u;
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
    if (menu_binding && gate_handle) {
        uint32_t h = gate_handle;
        gate_handle = 0u;
        if (fx_sdk_z63_menu2_unregister(&client, api, menu_binding, h) == FX_OK) {
            phase = PH_STOP_UNREG_GATE;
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
    if (!gate_handle) return queue_reg_gate(api);
    if (!m3_unsupported && m3_reg_idx < NRAW_M3_ITEMS) {
        if (!ext_enabled && m3_reg_idx < 2u) m3_reg_idx = 2u;
        return queue_reg_m3(api, m3_reg_idx);
    }
    if (!m3_unsupported && m3_sync_dirty && m3_handle[0u]) {
        m3_sync_idx = 0u;
        return queue_m3_sync(api, 0u);
    }
    if (!m3_unsupported && m3_badge_dirty && m3_reg_idx >= NRAW_M3_ITEMS) {
        m3_badge_idx = 0u;
        return queue_m3_badge(api, 0u);
    }
    if (api->time_ms >= next_status_at) return queue_status(api);
    if (!m3_unsupported && m3_handle[0u] && !(++poll_turn & 1u)) {
        FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u, 0, 0u);
        if (r == FX_OK) { phase = PH_POLL_M3; return 0; }
        return (int)r;
    }
    FxResult r = fx_sdk_z63_menu2_event(&client, api, menu_binding, gate_handle);
    if (r == FX_OK) { phase = PH_POLL_GATE; return 0; }
    return (int)r;
}
