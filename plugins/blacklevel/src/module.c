#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "blacklevel_policy.h"

/*
 * C2.01 black-level plugin. The Port only executes stock calls and the
 * mechanical rule published here; this module computes the fast/slow policy,
 * self-declares its Monitor row and radio subpage via z63.menu v2, and uses
 * only copied SDK services.
 */

#define BL_RETRY_MS 250u
#define BL_STATUS_MS 100u
#define BL_STOP_ATTEMPTS 4u

enum {
    BL_PH_IDLE = 0,
    BL_PH_OPEN,
    BL_PH_STATUS,
    BL_PH_SET,
    BL_PH_STILLS,
    BL_PH_MENU_OPEN,
    BL_PH_MENU_REG,
    BL_PH_MENU_UPD,
    BL_PH_MENU_POLL,
    BL_PH_STOP_CLEAR,
    BL_PH_STOP_CLOSE,
    BL_PH_STOPPED,
};

static FxSdkClient client;
static uint64_t binding;
static uint64_t menu_binding;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t owner;
static uint32_t generation;
static uint32_t phase;
static uint32_t session_ready;
static uint32_t stopping;
static uint32_t stopped;
static uint32_t revision;
static uint32_t writable;
static uint32_t stills;
static uint32_t pending_stills;
static uint32_t applied;
static uint32_t applied_stills;
static uint32_t applied_revision;
static uint32_t stop_attempts;

/* z63.menu v2 self-declared state: parent SUBPAGE on Monitor row + 2 RADIO rows + CAT_VIDEO gate. */
static uint32_t m2_parent_handle;
static uint32_t m2_radio[2];
static uint32_t m2_ext_handle;
static uint32_t m2_ext_on = 1u;
static uint32_t m2_ext_dirty;
static uint32_t m2_step;      /* 0=parent, 1=off, 2=on, 3=cat_video toggle, 4=ready */
static uint32_t m2_failed;
static uint32_t m2_shown_valid;
static uint32_t m2_shown_stills;
static uint32_t m2_upd_idx;
static uint32_t m2_poll_idx;
static uint32_t m2_poll_turn;
static uint32_t m2_want_stills;
static uint32_t m2_stills_dirty;
static uint32_t m2_stills_target;

static const uint16_t k_bl_title_zh[] = u"静态照片黑电平";
static const uint16_t k_bl_title_en[] = u"Black level";
static const uint16_t k_bl_opt0_zh[] = u"关闭";
static const uint16_t k_bl_opt0_en[] = u"Off";
static const uint16_t k_bl_opt1_zh[] = u"开启";
static const uint16_t k_bl_opt1_en[] = u"On";

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void zero_bytes(void *out, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)out;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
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

static void reset_session(const FxServiceModule *api)
{
    zero_bytes(&client, (uint32_t)sizeof(client));
    binding = 0u;
    menu_binding = 0u;
    retry_at = 0u;
    next_status_at = 0u;
    owner = api->owner;
    generation = api->generation;
    phase = BL_PH_IDLE;
    session_ready = 1u;
    stopping = stopped = 0u;
    revision = writable = stills = pending_stills = 0u;
    applied = applied_stills = applied_revision = 0u;
    stop_attempts = 0u;
    m2_parent_handle = 0u;
    m2_radio[0] = m2_radio[1] = 0u;
    m2_ext_handle = 0u;
    m2_ext_on = 1u;
    m2_ext_dirty = 0u;
    m2_step = m2_failed = m2_shown_valid = m2_shown_stills = 0u;
    m2_upd_idx = m2_poll_idx = m2_poll_turn = m2_want_stills = 0u;
    m2_stills_dirty = m2_stills_target = 0u;
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms)
{
    retry_at = api->time_ms > UINT64_MAX - delay_ms ? UINT64_MAX
                                                    : api->time_ms + delay_ms;
    next_status_at = retry_at;
    phase = BL_PH_IDLE;
}

static uint32_t packet_word(blacklevel_send_t action)
{
    uint8_t bytes[BLACKLEVEL_FRAME_BYTES] = {0};
    if (blacklevel_packet_bytes(action, bytes) != 1) return 0u;
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int build_policy(uint32_t rev, uint32_t stills_on,
                        FxZ63BlacklevelSet *set)
{
    const blacklevel_context_t ctx = {
        BLACKLEVEL_MODE_FIRST, 0u, 0u,
    };
    zero_bytes(set, (uint32_t)sizeof(*set));
    set->revision = rev;
    set->active = 1u;
    set->mode_first = BLACKLEVEL_MODE_FIRST;
    set->mode_last = BLACKLEVEL_MODE_LAST;
    set->mode_inhibit_mask = UINT32_C(0xff);
    set->mode_inhibit_allowed = 0u;
    set->capture_inhibit_mask = 0u;
    set->capture_inhibit_allowed = 0u;
    set->gain_action = (uint32_t)blacklevel_gain_action(1, 0u);
    set->publish_action =
        (uint32_t)blacklevel_publish_action(1, 0u, 1u, 0u, &ctx, 1u, 0u);
    set->pass_action =
        (uint32_t)blacklevel_pass_action(1, 0u, 2u, 0u, &ctx);
    set->start_action = (uint32_t)blacklevel_start_action(1, 0u, &ctx);
    set->capture_action = (uint32_t)blacklevel_capture_action(
        1, 0u, &ctx, stills_on ? 1 : 0);
    set->publish_selector = 1u;
    set->publish_step_blocked = 2u;
    set->publish_flags_mask = 4u;
    set->publish_flags_blocked = 4u;
    set->publish_skip_mask = 1u;
    set->publish_skip_blocked = 1u;
    set->publish_aux_mask = ~UINT32_C(0);
    set->publish_aux_blocked = 1u;
    set->pass_step_before = 2u;
    set->pass_step_after = 0u;
    set->fast_packet = packet_word(BLACKLEVEL_SEND_FAST);
    set->slow_packet = packet_word(BLACKLEVEL_SEND_SLOW);
    set->lens_word = BLACKLEVEL_LENS_WORD;
    set->row_hide_limit = 97u;
    set->row_value_id = 0x3487u;
    set->row_value_widget = 0x4dc0u;
    set->offset_group = 3u;
    set->offset_from = 2u;
    set->offset_to = 1u;
    set->blocked_code = 0x4033u;
    return set->fast_packet && set->slow_packet;
}

static int queue_open(const FxServiceModule *api)
{
    FxResult result = fx_sdk_open(&client, api, FX_Z63_BLACKLEVEL_BINDING,
                                  FX_Z63_BLACKLEVEL_VERSION);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_OPEN;
    return 0;
}

static int queue_status(const FxServiceModule *api)
{
    FxResult result = fx_sdk_z63_blacklevel_status(&client, api, binding);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_STATUS;
    return 0;
}

static int queue_set(const FxServiceModule *api)
{
    FxZ63BlacklevelSet set;
    if (!build_policy(revision, stills, &set)) return (int)FX_INTEGRITY;
    pending_stills = stills;
    FxResult result = fx_sdk_z63_blacklevel_set(&client, api, binding, &set);
    if (result != FX_OK) return (int)result;
    phase = BL_PH_SET;
    return 0;
}

static int queue_menu_open(const FxServiceModule *api)
{
    FxResult r = fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION);
    if (r != FX_OK) return 0;
    phase = BL_PH_MENU_OPEN;
    return 1;
}

static int queue_menu_reg(const FxServiceModule *api)
{
    FxZ63Menu2Row row;
    zero_bytes(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    row.visible = 1u;
    row.enabled = 1u;
    if (m2_step == 0u) {
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "blacklvl.stills");
        row.place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW;
        row.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
        row.order = 10;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_bl_title_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_bl_title_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关静态照片暗部基准校正，排查暗部偏色。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle stills black level.");
    } else if (m2_step == 1u) {
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "blacklvl.off");
        row.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        row.control = FX_Z63_MENU2_CONTROL_RADIO;
        row.order = 10;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_bl_opt0_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_bl_opt0_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"关闭校正，使用相机默认暗部处理。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Use default black level.");
        row.option_count = 2u;
        copy_u16(row.options[0], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt0_zh);
        copy_u16(row.options[1], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt0_en);
        row.value = stills ? 0u : 1u;
    } else if (m2_step == 3u) {
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "blacklvl.gate");
        row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = 10;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_bl_title_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_bl_title_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关静态照片黑电平校正功能。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle stills black level feature.");
        row.value = m2_ext_on ? 1u : 0u;
    } else {
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "blacklvl.on");
        row.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        row.control = FX_Z63_MENU2_CONTROL_RADIO;
        row.order = 20;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_bl_opt1_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_bl_opt1_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"启用静态照片的暗部基准校正。");
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Enable stills black level.");
        row.option_count = 2u;
        copy_u16(row.options[0], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt1_zh);
        copy_u16(row.options[1], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt1_en);
        row.value = stills ? 1u : 0u;
    }
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    phase = BL_PH_MENU_REG;
    return 1;
}

static int queue_menu_update(const FxServiceModule *api, uint32_t idx, uint32_t val)
{
    FxZ63Menu2Update upd;
    zero_bytes(&upd, (uint32_t)sizeof(upd));
    upd.handle = m2_radio[idx];
    upd.value = val ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = writable ? 1u : 0u;
    if (idx == 0u) {
        copy_u16(upd.options[0], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt0_zh);
        copy_u16(upd.options[1], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt0_en);
    } else {
        copy_u16(upd.options[0], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt1_zh);
        copy_u16(upd.options[1], FX_Z63_MENU2_OPTION_UTF16, k_bl_opt1_en);
    }
    m2_upd_idx = idx;
    m2_want_stills = stills;
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) != FX_OK)
        return 0;
    phase = BL_PH_MENU_UPD;
    return 1;
}

static int handle_open_reply(const FxServiceModule *api,
                             const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    binding = reply->value[0];
    phase = BL_PH_IDLE;
    return queue_status(api);
}

static int handle_status(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        applied = 0u;
        writable = 0u;
        schedule(api, reply->result == FX_BUSY ? 50u : BL_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63BlacklevelStatus))
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    revision = read_u32(reply->data + 0u);
    uint32_t active = read_u32(reply->data + 4u);
    writable = read_u32(reply->data + 8u);
    stills = read_u32(reply->data + 12u);
    if (!revision || active > 1u || writable > 1u || stills > 1u) return (int)FX_INTEGRITY;
    if (!writable) {
        applied = 0u;
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    if (!applied || applied_stills != stills || applied_revision != revision)
        return queue_set(api);
    schedule(api, BL_STATUS_MS);
    return 0;
}

static int handle_set(const FxServiceModule *api,
                      const FxServiceReply *reply)
{
    if (reply->result == FX_OK) {
        applied = 1u;
        applied_stills = pending_stills;
        applied_revision = revision + 1u;
        schedule(api, BL_STATUS_MS);
        return 0;
    }
    applied = 0u;
    if (reply->result == FX_STALE) {
        phase = BL_PH_IDLE;
        return queue_status(api);
    }
    if (reply->result == FX_BUSY) {
        schedule(api, 50u);
        return 0;
    }
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        schedule(api, BL_RETRY_MS);
        return 0;
    }
    return (int)reply->result;
}

static int stop_next(const FxServiceModule *api)
{
    if (phase == BL_PH_STOPPED) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            binding = 0u;
            phase = BL_PH_STOPPED;
            return 0;
        }
        if (phase != BL_PH_STOP_CLEAR && phase != BL_PH_STOP_CLOSE) {
            phase = BL_PH_IDLE;
        } else if (phase == BL_PH_STOP_CLEAR) {
            if (reply.result != FX_OK && reply.result != FX_CAPABILITY &&
                reply.result != FX_INTERRUPTED)
                return (int)reply.result;
            FxResult closed = fx_sdk_platform(
                &client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
            if (closed == FX_OK) {
                phase = BL_PH_STOP_CLOSE;
                return 0;
            }
            binding = 0u;
            phase = BL_PH_IDLE;
        } else {
            binding = 0u;
            phase = BL_PH_IDLE;
        }
    }
    for (uint32_t guard = 0u; guard < 8u; ++guard) {
        if (binding) {
            if (++stop_attempts > BL_STOP_ATTEMPTS) {
                binding = 0u;
                continue;
            }
            FxResult result = fx_sdk_z63_blacklevel_clear(
                &client, api, binding);
            if (result == FX_OK) {
                phase = BL_PH_STOP_CLEAR;
                return 0;
            }
            binding = 0u;
            continue;
        }
        stopped = 1u;
        phase = BL_PH_STOPPED;
        return 0;
    }
    stopped = 1u;
    phase = BL_PH_STOPPED;
    return 0;
}

static int step_reply(const FxServiceModule *api)
{
    FxServiceReply reply;
    FxResult taken = fx_sdk_take(&client, api, &reply);
    if (taken == FX_BUSY) return 0;
    if (taken != FX_OK) return (int)taken;
    switch (phase) {
    case BL_PH_OPEN: return handle_open_reply(api, &reply);
    case BL_PH_STATUS: return handle_status(api, &reply);
    case BL_PH_SET: return handle_set(api, &reply);
    case BL_PH_STILLS:
        if (reply.result == FX_OK) {
            stills = m2_stills_target;
            m2_shown_valid = 0u;
        }
        m2_stills_dirty = 0u;
        phase = BL_PH_IDLE;
        return queue_status(api);
    case BL_PH_MENU_OPEN:
        if (reply.result == FX_OK && reply.value[0])
            menu_binding = reply.value[0];
        else
            m2_failed = 1u;
        phase = BL_PH_IDLE;
        return 0;
    case BL_PH_MENU_REG:
        if (reply.result == FX_OK && reply.value[0]) {
            if (m2_step == 0u) m2_parent_handle = (uint32_t)reply.value[0];
            else if (m2_step == 3u) m2_ext_handle = (uint32_t)reply.value[0];
            else m2_radio[m2_step - 1u] = (uint32_t)reply.value[0];
            ++m2_step;
            m2_shown_valid = 0u;
        } else {
            m2_failed = 1u;
        }
        phase = BL_PH_IDLE;
        return 0;
    case BL_PH_MENU_UPD:
        if (reply.result == FX_OK) {
            if (m2_upd_idx == 2u) {
                m2_ext_dirty = 0u;
            } else if (m2_upd_idx == 1u) {
                m2_shown_valid = 1u;
                m2_shown_stills = m2_want_stills;
            } else {
                phase = BL_PH_IDLE;
                return queue_menu_update(api, 1u, m2_want_stills ? 1u : 0u) ? 0 : 0;
            }
        } else if (m2_upd_idx == 2u) {
            m2_ext_dirty = 0u;
        }
        phase = BL_PH_IDLE;
        return 0;
    case BL_PH_MENU_POLL:
        phase = BL_PH_IDLE;
        if (m2_poll_idx == 2u) {
            if (reply.result == FX_OK && reply.bytes == sizeof(FxZ63Menu2Event) &&
                read_u32(reply.data) == m2_ext_handle && !read_u32(reply.data + 12u)) {
                uint32_t ev = read_u32(reply.data + 4u);
                uint32_t val = read_u32(reply.data + 8u);
                if ((ev == 1u || ev == FX_Z63_MENU2_CONTROL_TOGGLE) && val <= 1u) {
                    m2_ext_on = val;
                    m2_ext_dirty = 1u;
                    if (!m2_ext_on && writable && stills) {
                        m2_stills_target = 0u;
                        m2_stills_dirty = 1u;
                    }
                }
            }
            m2_poll_idx = 0u;
            return 0;
        }
        if (m2_ext_on && writable && reply.result == FX_OK && reply.bytes == sizeof(FxZ63Menu2Event) &&
            read_u32(reply.data) == m2_radio[m2_poll_idx] && read_u32(reply.data + 8u) <= 1u &&
            !read_u32(reply.data + 12u)) {
            uint32_t ev = read_u32(reply.data + 4u);
            if (ev == 1u || ev == FX_Z63_MENU2_CONTROL_RADIO) {
                m2_stills_target = m2_poll_idx ? 1u : 0u;
                m2_stills_dirty = 1u;
            }
        }
        m2_poll_idx ^= 1u;
        return 0;
    default:
        schedule(api, BL_RETRY_MS);
        return 0;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!session_ready || owner != api->owner || generation != api->generation)
        reset_session(api);
    if (api->event == FX_EVENT_STOP) stopping = 1u;
    if (stopping) return stop_next(api);
    if (stopped) return 0;
    if (client.pending) {
        uint32_t done = phase;
        int rc = step_reply(api);
        /* An idle tick can be as long as BL_STATUS_MS. Give the menu a turn
         * after a finished sensor request, before the next status is due. */
        if (rc || client.pending || (done != BL_PH_STATUS && done != BL_PH_SET)) return rc;
    }
    if (binding && m2_stills_dirty) {
        if (fx_sdk_z63_blacklevel_stills(&client, api, binding,
                                         m2_stills_target) == FX_OK) {
            phase = BL_PH_STILLS;
            return 0;
        }
        m2_stills_dirty = 0u;
    }
    if (api->time_ms >= retry_at) {
        if (!binding) return queue_open(api);
        if (api->time_ms >= next_status_at) return queue_status(api);
    }
    if (!m2_failed) {
        if (!menu_binding) {
            (void)queue_menu_open(api);
            return 0;
        }
        if (m2_step < 4u) {
            (void)queue_menu_reg(api);
            return 0;
        }
        if (m2_ext_dirty && m2_parent_handle) {
            FxZ63Menu2Update upd;
            zero_bytes(&upd, (uint32_t)sizeof(upd));
            upd.handle = m2_parent_handle;
            upd.visible = m2_ext_on ? 1u : 0u;
            upd.enabled = 1u;
            m2_upd_idx = 2u;
            if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) == FX_OK) {
                phase = BL_PH_MENU_UPD;
                return 0;
            }
            m2_ext_dirty = 0u;
        }
        if (binding && (!m2_shown_valid || m2_shown_stills != stills)) {
            uint32_t active_val = stills ? 0u : 1u;
            (void)queue_menu_update(api, 0u, active_val);
            return 0;
        }
        if (m2_ext_handle && ((++m2_poll_turn & 3u) == 0u)) {
            if (fx_sdk_z63_menu2_event(&client, api, menu_binding,
                                       m2_ext_handle) == FX_OK) {
                m2_poll_idx = 2u;
                phase = BL_PH_MENU_POLL;
                return 0;
            }
        }
        if (m2_radio[m2_poll_idx] &&
            fx_sdk_z63_menu2_event(&client, api, menu_binding,
                                   m2_radio[m2_poll_idx]) == FX_OK) {
            phase = BL_PH_MENU_POLL;
            return 0;
        }
    }
    return 0;
}
