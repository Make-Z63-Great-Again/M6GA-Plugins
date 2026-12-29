/* N-RAW tier WLM module wired to camera.video.codec_nraw v2 and z63.menu v3.
 * Registers 精细 / 基本 (Fine / Basic) as MUTEX_OPTION rows directly inside Nikon's stock
 * "视频品质（N-RAW）" page (2:0x0119) ordered 高品质 -> 精细 -> 标准 -> 基本
 * (High -> Fine -> Normal -> Basic),
 * keeps an ON/OFF gate switch in 扩展功能 > 视频功能, and links a dynamic
 * BADGE_BIND onto the video root menu row (2:0x010a, 0x31b5). */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "nraw_tier_policy.h"

#define NRAW_RETRY_MS 250u
#define NRAW_STATUS_MS 1000u
#define NRAW_M3_ITEMS 3u /* [0]=Fine mutex, [1]=Basic mutex, [2]=badge 0x10a/0x31b5 */
#define NRAW_M3_GROUP_KEY 1u

enum {
    PH_IDLE = 0,
    PH_CONFIG_OPEN, PH_CONFIG_READ, PH_CONFIG_WRITE, PH_CONFIG_CLOSE, PH_GATE_UPDATE,
    PH_OPEN_SVC,
    PH_REBIND,
    PH_STATUS,
    PH_PRESS_STATUS,
    PH_MENU_BIND,
    PH_OPEN_MENU,
    PH_REG_GATE,
    PH_REG_M3,
    PH_SYNC_M3,
    PH_POLL_GATE,
    PH_POLL_M3,
    PH_APPLY,
    PH_EXT_UNREG_M3,
    PH_STOP_CLEAR,
    PH_STOP_UNREG_M3,
    PH_STOP_UNREG_GATE,
    PH_STOP_CLOSE_MENU,
    PH_STOP_CLOSE_SVC,
    PH_STOP_FINISH,
    PH_STOP_DRAIN,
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
static uint64_t menu_retry_at;
static uint32_t m3_retried;
static uint32_t phase;
static uint32_t stopping;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t observed_revision;
static uint32_t writable;
static uint32_t observed_tier = NRAW_TIER_NONE;
static uint32_t pending_apply;
static uint32_t applied_target;
static uint64_t config_binding, config_retry_at, restore_retry_at;
static uint32_t config_loaded, config_dirty, config_restore, gate_update, gate_on_pending;
static uint64_t gate_retry_at;
static uint32_t saved_tier = NRAW_TIER_NONE;
static uint32_t ext_enabled = 1u;
static uint32_t ext_unreg_idx;
static uint32_t stop_m3_idx;
static uint32_t poll_turn;
static uint32_t status_known, menu_protocol, menu_bound;

static const uint16_t k_parent_zh[] = {'N','-','R','A','W',' ',0x6863u,0x4f4du,0u}; /* N-RAW 档位 */
static const uint16_t k_parent_en[] = {'N','-','R','A','W',' ','T','i','e','r',0u};
static const uint16_t k_fine_zh[] = u"精细";
static const uint16_t k_basic_zh[] = u"基本";
static const uint16_t k_fine_en[] = {'F','i','n','e',0u};
static const uint16_t k_basic_en[] = {'B','a','s','i','c',0u};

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
    /* A newly launched catalog switch receives its ON event only from an OFF row. */
    row.value = 0u;
    row.visible = 1u;
    row.enabled = 1u;
    FxResult r = fx_sdk_z63_menu2_register(&client, api, menu_binding, &row);
    if (r != FX_OK) return (int)r;
    phase = PH_REG_GATE;
    return 0;
}

static int queue_poll_gate(const FxServiceModule *api) {
    FxResult r = fx_sdk_z63_menu2_event(&client, api, menu_binding, gate_handle);
    if (r == FX_OK) { phase = PH_POLL_GATE; return 0; }
    return (int)r;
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
        mx.flags = FX_Z63_M3_FLAG_KEEP_GATE | FX_Z63_M3_FLAG_POS_AFTER;
        mx.order = idx == 0u ? 15 : 25;
        mx.anchor_row_id = idx == 0u ? FX_Z63_M3_ROW_NRAW_HIGH : FX_Z63_M3_ROW_NRAW_NORMAL;
        copy_ascii_id(mx.id, FX_Z63_MENU3_ID_BYTES, idx == 0u ? "nraw.fine" : "nraw.bas");
        copy_ascii_id(mx.badge, FX_Z63_MENU3_BADGE_BYTES, idx == 0u ? "Fine" : "Basic");
        copy_u16(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, idx == 0u ? k_fine_zh : k_basic_zh);
        copy_u16(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, idx == 0u ? k_fine_en : k_basic_en);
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
        bg.page_id = FX_Z63_M3_PAGE_VIDEO_ROOT;
        bg.row_id = FX_Z63_M3_ROW_NRAW_QUALITY;
        bg.handle = m3_handle[0u];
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

static int queue_policy(const FxServiceModule *api, uint32_t tier, int bind) {
    if (!bind) { applied_target = tier; pending_apply = 1u; }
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
    FxResult r = bind ? fx_sdk_platform(&client, api, FX_BIND_CALL, svc_binding, FX_Z63_NRAW_MENU_BIND, 0u, &set, sizeof set)
                      : fx_sdk_z63_nraw_set(&client, api, svc_binding, &set);
    if (r != FX_OK) { if (!bind) pending_apply = 0u; m3_sync_dirty = 1u; return (int)r; }
    phase = bind ? PH_MENU_BIND : PH_APPLY;
    return 0;
}

static int queue_apply(const FxServiceModule *api, uint32_t tier) {
    return queue_policy(api, tier, 0);
}

static int queue_ext_unreg_next(const FxServiceModule *api) {
    while (ext_unreg_idx && !m3_handle[ext_unreg_idx - 1u]) --ext_unreg_idx;
    if (!ext_unreg_idx) {
        if (!ext_enabled && writable && observed_tier != NRAW_TIER_NONE)
            return queue_apply(api, NRAW_TIER_NONE);
        phase = PH_IDLE;
        return 0;
    }
    const uint32_t h = m3_handle[ext_unreg_idx - 1u];
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                  FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                                  &h, (uint32_t)sizeof(h));
    if (r == FX_OK) phase = PH_EXT_UNREG_M3;
    else phase = PH_IDLE;
    return 0;
}

/* Release partial registrations before one delayed rebuild. If the second
 * attempt fails, leave the saved preference intact and show OFF until a
 * new explicit ON. Never borrow another plugin's slots. */
static int recover_menu(const FxServiceModule *api, int retryable) {
    m3_reg_idx = m3_sync_idx = m3_sync_dirty = 0u;
    ext_unreg_idx = NRAW_M3_ITEMS;
    if (retryable && !m3_retried) {
        m3_retried = 1u;
        menu_retry_at = api->time_ms + NRAW_RETRY_MS;
    } else {
        ext_enabled = config_dirty = 0u;
        config_restore = config_loaded = gate_update = 1u;
        gate_retry_at = 0u;
    }
    return queue_ext_unreg_next(api);
}

/* NRT1 stores the explicit gate and tier. The redundant bytes reject a torn record. */
static int config_step(const FxServiceModule *api) {
    FxResult r;
    if (!config_binding) {
        r = fx_sdk_open(&client, api, FX_Z63_CARD_CONFIG_BINDING, FX_Z63_CARD_CONFIG_VERSION);
        if (r == FX_OK) phase = PH_CONFIG_OPEN;
    } else {
        FxZ63CardConfigRecord rec = {0};
        if (config_dirty) {
            rec.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
            rec.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
            rec.record[0] = 'N'; rec.record[1] = 'R'; rec.record[2] = 'T'; rec.record[3] = 1;
            rec.record[4] = (uint8_t)ext_enabled;
            rec.record[5] = (uint8_t)saved_tier;
            rec.record[6] = (uint8_t)~rec.record[4];
            rec.record[7] = (uint8_t)~rec.record[5];
            r = fx_sdk_z63_plugin_config_write(&client, api, config_binding, &rec);
            if (r == FX_OK) phase = PH_CONFIG_WRITE;
        } else {
            r = fx_sdk_z63_plugin_config_read(&client, api, config_binding, &rec);
            if (r == FX_OK) phase = PH_CONFIG_READ;
        }
    }
    if (r != FX_OK) config_retry_at = api->time_ms + NRAW_STATUS_MS;
    return 0;
}

static int handle_reply(const FxServiceModule *api, const FxServiceReply *reply) {
    if (phase == PH_CONFIG_OPEN || phase == PH_CONFIG_READ || phase == PH_CONFIG_WRITE) {
        if (phase == PH_CONFIG_OPEN && reply->result == FX_OK && reply->value[0]) {
            config_binding = reply->value[0];
        } else if (phase == PH_CONFIG_WRITE && reply->result == FX_OK) {
            config_dirty = 0u;
        } else if (phase == PH_CONFIG_READ && (reply->result == FX_OK || reply->result == FX_EMPTY)) {
            config_loaded = 1u;
            uint32_t loaded_on = 0u;
            const uint8_t *d = reply->data;
            if (reply->result == FX_OK && reply->bytes == sizeof(FxZ63CardConfigRecord) &&
                read_u32_le(d) == FX_Z63_CARD_CONFIG_PATH_PLUGIN &&
                read_u32_le(d+4) == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
                !read_u32_le(d+8) && !read_u32_le(d+12) &&
                d[16]=='N' && d[17]=='R' && d[18]=='T' && d[19]==1u &&
                d[20]<=1u && (d[20]^d[22])==255u && (d[21]^d[23])==255u &&
                (d[21]==NRAW_TIER_BASIC || d[21]==NRAW_TIER_FINE || d[21]==255u) &&
                (d[20] || d[21]==255u)) {
                gate_update |= gate_handle && ext_enabled != d[20];
                ext_enabled = d[20];
                loaded_on = ext_enabled;
                saved_tier = d[21]==255u ? NRAW_TIER_NONE : d[21];
                config_restore = ext_enabled && saved_tier != NRAW_TIER_NONE;
            }
            /* Loader ON enables the feature but must preserve a saved tier. */
            if (gate_on_pending) {
                ext_enabled = 1u;
                config_dirty = !loaded_on;
                gate_on_pending = 0u;
            }
        } else if (phase == PH_CONFIG_OPEN && (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT)) {
            config_loaded = 1u;
            gate_on_pending = 0u;
            config_retry_at = UINT64_MAX;
        } else {
            config_retry_at = api->time_ms + NRAW_STATUS_MS;
        }
        phase = PH_IDLE;
        if (gate_update && !ext_enabled) {
            ext_unreg_idx = NRAW_M3_ITEMS;
            return queue_ext_unreg_next(api);
        }
        return 0;
    }
    if (phase == PH_OPEN_SVC) {
        if (reply->result == FX_OK && reply->value[0]) {
            svc_binding = reply->value[0];
            return queue_status(api);
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REBIND) {
        if (reply->result == FX_OK || reply->result == FX_STALE) {
            svc_binding = 0u;
            if (menu_protocol) {
                m3_reg_idx = 0u;
                ext_unreg_idx = NRAW_M3_ITEMS;
            }
            status_known = menu_protocol = menu_bound = 0u;
            /* ATTACH resets the Port to passthrough. Restore only a previously
             * confirmed choice, never a click rejected by the outgoing lease. */
            if (ext_enabled && saved_tier != NRAW_TIER_NONE) config_restore = 1u;
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_STATUS || phase == PH_PRESS_STATUS) {
        nraw_tier_codec_status_t st;
        int valid = reply->result == FX_OK &&
                    nraw_tier_parse_codec_status(reply->data, reply->bytes, &st);
        const int owned = valid && st.bound && st.owner == api->owner &&
                          st.generation == api->generation;
        const int protocol = owned && reply->value[3] == FX_Z63_NRAW_MENU_V1;
        const uint64_t pick = protocol ? reply->value[2] : 0u;
        const uint32_t chosen = pick == 2u ? NRAW_TIER_FINE :
                                pick == 4u ? NRAW_TIER_BASIC : NRAW_TIER_NONE;
        const int manual = menu_bound && pick && pick <= 4u && chosen == st.observed_tier;
        const int confirmed = owned && (!pending_apply || st.revision == observed_revision + 1u || manual);
        writable = confirmed && st.writable && st.revision != UINT32_MAX;
        if (confirmed) {
            status_known = 1u;
            menu_protocol = (uint32_t)protocol;
            if (!menu_protocol) menu_bound = 0u;
            if (pick > 4u || (pick && !manual)) {
                writable = 0u;
                next_status_at = api->time_ms + NRAW_STATUS_MS;
                phase = PH_IDLE;
                return 0;
            }
            /* A pending gate-off CLEAR owns the old pick until the Port resets it. */
            if (manual && writable && ext_enabled && !(config_restore && saved_tier == NRAW_TIER_NONE)) {
                if (!config_loaded || saved_tier != chosen) {
                    saved_tier = chosen;
                    config_dirty = config_loaded = 1u;
                    gate_on_pending = 0u;
                }
                config_restore = 0u;
            }
            observed_revision = st.revision;
            if (observed_tier != st.observed_tier)
                m3_sync_dirty = 1u;
            observed_tier = st.observed_tier;
            if (pending_apply) {
                /* A stock selection or gate-off may supersede SET while STATUS is busy. */
                if (observed_tier == applied_target && (ext_enabled || applied_target == NRAW_TIER_NONE) &&
                    (!config_restore || saved_tier == applied_target)) {
                    config_restore = 0u;
                    if (saved_tier != observed_tier) {
                        saved_tier = observed_tier;
                        config_dirty = config_loaded = 1u;
                    }
                }
                pending_apply = 0u;
                m3_sync_dirty = 1u;
            }
        } else if (reply->result != FX_BUSY) {
            if (observed_tier != NRAW_TIER_NONE)
                m3_sync_dirty = 1u;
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
        if (phase == PH_PRESS_STATUS && writable && ext_enabled)
            return queue_apply(api, applied_target);
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_MENU_BIND) {
        if (reply->result == FX_OK && !reply->bytes) menu_bound = 1u;
        else {
            /* The previous BIND may have succeeded before its reply was lost. */
            if ((reply->result == FX_STATE || reply->result == FX_STALE) &&
                fx_sdk_platform(&client, api, FX_BIND_CLOSE, svc_binding, 0u, 0u, 0, 0u) == FX_OK) {
                phase = PH_REBIND;
                return 0;
            }
            menu_retry_at = api->time_ms + NRAW_RETRY_MS;
            next_status_at = 0u;
        }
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
    /* A stale v2 row can be registered again on the same binding. STALE on
     * REGISTER or any v3 call means the menu lease itself has expired. */
    if (reply->result == FX_STALE && (phase == PH_REG_GATE || phase == PH_REG_M3 ||
            phase == PH_SYNC_M3 || phase == PH_POLL_M3 || phase == PH_EXT_UNREG_M3)) {
        menu_binding = gate_handle = ext_unreg_idx = 0u;
        m3_reg_idx = m3_sync_idx = m3_sync_dirty = 0u;
        zero_bytes(m3_handle, sizeof(m3_handle));
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if ((phase == PH_GATE_UPDATE || phase == PH_POLL_GATE) && reply->result == FX_STALE) {
        gate_handle = 0u;
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_GATE_UPDATE) {
        gate_update = reply->result != FX_OK;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_REG_GATE) {
        uint32_t h = 0u;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_register(&copy, &h) == FX_OK && h) {
            gate_handle = h;
            gate_update = 1u;
            /* Consume a fresh loader ON before an older private OFF can hide the choices. */
            return queue_poll_gate(api);
        }
        schedule(api, NRAW_RETRY_MS);
        return 0;
    }
    if (phase == PH_REG_M3) {
        if (reply->result == FX_OK && reply->value[0]) {
            m3_handle[m3_reg_idx++] = (uint32_t)reply->value[0];
            if (m3_reg_idx < NRAW_M3_ITEMS)
                return queue_reg_m3(api, m3_reg_idx);
            m3_sync_dirty = 1u;
        } else if (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT ||
                   reply->result == FX_BUDGET) {
            return recover_menu(api, reply->result == FX_BUDGET);
        } else {
            menu_retry_at = api->time_ms + NRAW_RETRY_MS;
        }
        phase = PH_IDLE;
        return 0;
    }
    /* Keep both the dirty mark and the registration handle until acknowledged. */
    if ((phase == PH_SYNC_M3 || phase == PH_EXT_UNREG_M3) && reply->result == FX_BUSY) {
        menu_retry_at = api->time_ms + NRAW_RETRY_MS;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_SYNC_M3) {
        if (reply->result == FX_EMPTY) m3_handle[m3_sync_idx] = 0u;
        if (reply->result != FX_OK) return recover_menu(api, reply->result == FX_EMPTY);
        if (++m3_sync_idx < 2u && m3_handle[m3_sync_idx])
            return queue_m3_sync(api, m3_sync_idx);
        m3_sync_idx = 0u;
        m3_sync_dirty = m3_retried = 0u;
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_APPLY) {
        /* Only an accepted new choice supersedes an outstanding stock restore. */
        if (reply->result == FX_OK && applied_target != NRAW_TIER_NONE &&
            applied_target != saved_tier) config_restore = 0u;
        if (config_restore && applied_target == saved_tier && reply->result != FX_OK &&
            !(menu_protocol && applied_target == NRAW_TIER_NONE) &&
            reply->result != FX_BUSY && reply->result != FX_STALE)
            config_restore = 0u;
        if (reply->result != FX_OK) {
            pending_apply = 0u;
            m3_sync_dirty = 1u;
        }
        return queue_status(api);
    }
    if (phase == PH_EXT_UNREG_M3) {
        m3_handle[--ext_unreg_idx] = 0u;
        return queue_ext_unreg_next(api);
    }
    if (phase == PH_POLL_GATE) {
        FxZ63Menu2Event ev;
        FxServiceReply copy = *reply;
        if (fx_sdk_z63_menu2_take_event(&copy, &ev) == FX_OK &&
            ev.handle == gate_handle && !ev.reserved &&
            ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && ev.value <= 1u) {
            ext_enabled = ev.value;
            if (ext_enabled && !config_loaded) gate_on_pending = 1u;
            else {
                gate_on_pending = 0u;
                config_loaded = config_dirty = 1u;
            }
            if (!ext_enabled) {
                /* A quick ON must not cancel an outstanding stock restore. */
                config_restore = 1u;
                saved_tier = NRAW_TIER_NONE;
                m3_reg_idx = 0u;
                ext_unreg_idx = NRAW_M3_ITEMS;
                return queue_ext_unreg_next(api);
            }
            m3_retried = 0u;
        }
        phase = PH_IDLE;
        return 0;
    }
    if (phase == PH_POLL_M3) {
        if (menu_protocol && menu_bound) {
            if (reply->result == FX_OK) return queue_status(api);
            phase = PH_IDLE;
            return 0;
        }
        if (reply->result == FX_OK && reply->bytes == sizeof(FxZ63Menu3Event)) {
            const uint8_t *d = reply->data;
            uint32_t eh = read_u32_le(d), ek = read_u32_le(d + 4u);
            uint32_t pg = read_u32_le(d + 12u), ro = read_u32_le(d + 16u);
            if (pg == FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY &&
                (eh == m3_handle[0u] || eh == m3_handle[1u])) {
                if (ek == FX_Z63_M3_EV_MUTEX_SELECT) {
                    uint32_t want = ro == FX_Z63_M3_ROW_NRAW_FINE ? NRAW_TIER_FINE
                                  : (ro == FX_Z63_M3_ROW_NRAW_BASIC ? NRAW_TIER_BASIC : NRAW_TIER_NONE);
                    m3_sync_dirty = 1u;
                    if (want != NRAW_TIER_NONE && ext_enabled && !pending_apply) {
                        if (writable) return queue_apply(api, want);
                        /* A cached busy status can outlive the previous recording.
                         * Recheck once for this press. Never defer a refused SET. */
                        applied_target = want;
                        int rc = queue_status(api);
                        if (!rc) phase = PH_PRESS_STATUS;
                        return rc;
                    }
                } else if (ek == FX_Z63_M3_EV_STOCK_SELECT) {
                    /* A busy encoder still owns the old tier until CLEAR is confirmed. */
                    config_restore = 1u;
                    if (!config_loaded || saved_tier != NRAW_TIER_NONE) {
                        saved_tier = NRAW_TIER_NONE;
                        config_dirty = config_loaded = 1u;
                    }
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
    if (config_binding) {
        if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, config_binding, 0u, 0u, 0, 0u) == FX_OK) {
            config_binding = 0u;
            phase = PH_CONFIG_CLOSE;
        }
        return 0;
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
    if (phase == PH_STOP_DRAIN) {
        (void)fx_sdk_submit(&client, api, FX_S_EVENT, 0, 0, 0u);
    } else if (fx_sdk_lifecycle(&client, api, FX_LIFE_FINISH, 0u) == FX_OK) {
        phase = PH_STOP_FINISH;
    }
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
            if ((phase == PH_STOP_FINISH && reply.result == FX_OK) ||
                (phase == PH_STOP_DRAIN && reply.result == FX_EMPTY)) {
                phase = PH_STOPPED;
                return 0;
            }
            /* Current Core accepts FINISH for apps. Extensions acknowledge an empty event queue. */
            if (phase == PH_STOP_FINISH && reply.result == FX_STATE) phase = PH_STOP_DRAIN;
            if (phase == PH_STOP_DRAIN) return stop_next(api);
            if (phase == PH_CONFIG_OPEN && reply.result == FX_OK) config_binding = reply.value[0];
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
    const int menu_ready = ext_enabled && !ext_unreg_idx && m3_handle[2u];
    /* Never persist a fresh ON or acknowledge it to the loader until both
     * options and their parent badge have registered and synchronized. */
    const int publish = !ext_enabled || (menu_ready && !m3_sync_dirty);
    if ((!config_loaded || (config_dirty && publish && (!menu_protocol || writable))) && api->time_ms >= config_retry_at)
        return config_step(api);
    if (gate_update && publish && api->time_ms >= gate_retry_at) {
        FxZ63Menu2Update change = {.handle = gate_handle, .value = ext_enabled, .visible = 1u, .enabled = 1u};
        gate_retry_at = api->time_ms + NRAW_STATUS_MS;
        if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &change) == FX_OK) {
            phase = PH_GATE_UPDATE;
            return 0;
        }
    }
    if (ext_unreg_idx && api->time_ms >= menu_retry_at) return queue_ext_unreg_next(api);
    if (api->time_ms >= next_status_at) return queue_status(api);
    if (ext_enabled && menu_protocol && !menu_bound && writable && api->time_ms >= menu_retry_at)
        return queue_policy(api, NRAW_TIER_FINE, 1);
    if (!status_known || (ext_enabled && menu_protocol && !menu_bound)) return queue_poll_gate(api);
    if (menu_protocol && config_restore && saved_tier == NRAW_TIER_NONE) {
        if (writable && api->time_ms >= restore_retry_at) {
            restore_retry_at = api->time_ms + NRAW_STATUS_MS;
            return queue_apply(api, NRAW_TIER_NONE);
        }
        return queue_poll_gate(api);
    }
    if (ext_enabled && !ext_unreg_idx && m3_reg_idx < NRAW_M3_ITEMS && api->time_ms >= menu_retry_at)
        return queue_reg_m3(api, m3_reg_idx);
    if (menu_ready && m3_sync_dirty && api->time_ms >= menu_retry_at) {
        m3_sync_idx = 0u;
        return queue_m3_sync(api, 0u);
    }
    if (!ext_enabled && writable && observed_tier != NRAW_TIER_NONE && api->time_ms >= restore_retry_at) {
        restore_retry_at = api->time_ms + NRAW_STATUS_MS;
        return queue_apply(api, NRAW_TIER_NONE);
    }
    if (config_restore && writable && menu_ready && api->time_ms >= restore_retry_at) {
        if (saved_tier != observed_tier) {
            restore_retry_at = api->time_ms + NRAW_STATUS_MS;
            return queue_apply(api, saved_tier);
        }
        config_restore = 0u;
    }
    if (menu_ready && !(++poll_turn & 1u)) {
        FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u, 0, 0u);
        if (r == FX_OK) { phase = PH_POLL_M3; return 0; }
        return (int)r;
    }
    return queue_poll_gate(api);
}
