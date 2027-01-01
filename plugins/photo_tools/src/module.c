#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "phototls.gate",
    .gate_id = "photo_tools",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 10,
    .title_zh = u"SDR HEIF",
    .title_en = u"SDR HEIF",
    .help_zh = u"在色调模式的 SDR 上按右键选择格式。",
    .help_en = u"Right on SDR for JPEG or HEIF.",
};

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif
#include <stddef.h>
#include <stdint.h>

#define PT_RETRY_MS 250u
#define PT_POLL_MS 250u
#define PT_STATUS_MS 1000u
#define PT_BUSY_RETRY_MS 100u
#define PT_APPLY_RETRIES 3u
#define PT_STOP_ATTEMPTS 4u

_Static_assert(FX_Z63_PHOTO_TOOLS_VERSION == 2u, "photo tools ABI");
_Static_assert(FX_Z63_MENU2_VERSION == 2u, "photo tools menu v2 ABI");

static void pt_m2_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static void pt_m2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static FxResult pt_m2_update(FxSdkClient *c, const FxServiceModule *api, uint64_t b,
                             uint32_t handle, uint32_t visible, uint32_t value) {
    static const uint16_t k_off[] = u"关闭";
    static const uint16_t k_on[] = u"已启用";
    FxZ63Menu2Update upd = {0};
    upd.handle = handle;
    upd.visible = visible ? 1u : 0u;
    upd.enabled = 1u;
    pt_m2_copy_u16(upd.options[0], FX_Z63_MENU2_OPTION_UTF16, value ? k_on : k_off);
    return fx_sdk_z63_menu2_update(c, api, b, &upd);
}
_Static_assert(FX_Z63_GATE_VERSION == 1u, "photo tools gate ABI");
_Static_assert(sizeof(FxZ63PhotoToolsStatus) == 24u, "photo tools status ABI");
_Static_assert(sizeof(FxZ63PhotoToolsReport) == 24u, "photo tools report ABI");

enum {
    PT_NROW_SDR,
    PT_NROW_COUNT
};

enum {
    PT_PH_ACTIVE = 0,
    PT_PH_CONFIG_OPEN, PT_PH_CONFIG_READ, PT_PH_CONFIG_WRITE,
    PT_PH_OPEN_TOOLS_REPLY,
    PT_PH_OPEN_MENU_REPLY,
    PT_PH_OPEN_GATE_REPLY,
    PT_PH_GATE_GET_REPLY,
    PT_PH_STATUS_REPLY,
    PT_PH_REGISTER_REPLY,
    PT_PH_SHOW_REPLY,
    PT_PH_APPLY_REPLY,
    PT_PH_REPORT_REPLY,
    PT_PH_RESTORE_REPLY,
    PT_PH_DISPATCH_REPLY,
    PT_PH_GATE_OFF_REPLY,
    PT_PH_NROW_REG_REPLY,
    PT_PH_NROW_UPD_REPLY,
    PT_PH_NROW_EVENT_REPLY,
};

/* What the plugin is waiting for in PT_PH_APPLY_REPLY. */
enum {
    PT_APPLY_NONE = 0,
    PT_APPLY_WRITE_TONE,
};

enum {
    PT_ST_OP_RESTORE = 1,
    PT_ST_OP_HIDE,
    PT_ST_OP_UNREGISTER_SDR,
    PT_ST_OP_UNREGISTER,
    PT_ST_OP_CLOSE_TOOLS,
    PT_ST_OP_CLOSE_MENU,
    PT_ST_OP_CLOSE_GATE,
    PT_ST_OP_CLOSE_CONFIG,
    PT_ST_OP_DONE,
};

typedef struct {
    uint32_t flags;
    uint32_t stock_area;
    uint32_t tone_mode;
    uint32_t release_mode;
    uint32_t stock_sdr_heif;
    uint32_t reserved;
} PhotoStatus;

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t phase;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t ready;
    uint32_t gate_on;
    uint32_t dirty;
    uint32_t need_restore;
    uint32_t turn_off;
    uint32_t setup_done;
    uint32_t menu_visible;
    uint32_t menu_synced;
    uint32_t stock_menu_pending;
    uint32_t menu_handle;
    uint32_t seen_menu_value;
    uint32_t pending_action;
    uint32_t apply_attempts;
    uint32_t apply_kind;
    uint32_t apply_value;
    uint32_t restore_attempts;
    uint32_t disable_attempts;
    uint32_t status_valid;
    /* Plugin-owned selection state, published to the Port through REPORT. */
    uint32_t sdr_heif; /* 0 JPEG, 1 HEIF, 2 HEIF Ultra. */
    uint32_t pending_pick;
    uint32_t report_dirty;
    uint32_t report_retries;
    uint32_t report_published;
    /* the last REPORT: a change of the camera's state sends a new one */
    uint32_t reported_flags, reported_area;
    uint64_t tools_binding;
    uint64_t menu_binding;
    uint64_t gate_binding;
    uint64_t config_binding, config_retry;
    uint32_t config_loaded, config_resume, config_pick, config_dirty, config_value;
    uint64_t retry_at;
    uint64_t next_gate_at;
    uint64_t next_status_at;
    uint32_t dispatch_value;
    uint32_t stop_op;
    uint32_t stop_inflight;
    uint32_t stop_attempts;
    uint32_t nrow_handles[PT_NROW_COUNT];
    uint8_t nrow_vis[PT_NROW_COUNT];
    uint32_t nrow_val[PT_NROW_COUNT];
    uint32_t sdr_hide_pending;
    uint32_t heif_note;                 /* the text HEIF has in its row now */
    uint32_t nrow_idx;
    uint32_t nrow_op_idx;
    uint64_t next_nrow_poll_at;
    uint64_t nrow_retry_at;
    PhotoStatus status;
} PhotoRuntime;

static PhotoRuntime photo;
static uint32_t policy_checked;

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t later(const FxServiceModule *api, uint32_t delay_ms)
{
    if (api->time_ms > UINT64_MAX - (uint64_t)delay_ms)
        return UINT64_MAX;
    return api->time_ms + (uint64_t)delay_ms;
}

static int waitable_result(FxResult result)
{
    return result == FX_CAPABILITY || result == FX_INTERRUPTED ||
           result == FX_BUSY || result == FX_STATE;
}

static void decode_status(const FxServiceReply *reply, PhotoStatus *out)
{
    const uint8_t *p = reply->data;
    out->flags = read_u32(p + 0u);
    out->stock_area = read_u32(p + 4u);
    out->tone_mode = read_u32(p + 8u);
    out->release_mode = read_u32(p + 12u);
    out->stock_sdr_heif = read_u32(p + 16u);
    out->reserved = read_u32(p + 20u);
}

static pt_state policy_state(const PhotoStatus *status)
{
    pt_state state = {0};
    state.feature_allowed = (status->flags & FX_Z63_PT_F_ADMITTED) ? 1 : 0;
    const uint32_t required = FX_Z63_PT_F_SDR_WIRED | FX_Z63_PT_F_SDR_PREIMAGE |
                              FX_Z63_PT_F_SDR_CONFIRMED;
    state.sdr_wired = (status->flags & required) == required;
    state.sdr_burst = !!(status->flags & FX_Z63_PT_F_SDR_BURST);
    state.preimage_ok = (status->flags & FX_Z63_PT_F_PREIMAGE) ? 1 : 0;
    state.ordinary_release = (status->flags & FX_Z63_PT_F_ORDINARY) ? 1 : 0;
    state.release_mode = status->release_mode;
    state.record_busy = (status->flags & FX_Z63_PT_F_RECORD_BUSY) ? 1 : 0;
    state.tone_mode = status->tone_mode;
    state.current_stock_area = status->stock_area;
    state.stored_stock_area = status->stock_area;
    state.active_stock_area = status->stock_area;
    state.sdr_heif = photo.sdr_heif;
    return state;
}

static int status_policy_ok(const PhotoStatus *status)
{
    /* The Port normalises a retired stock value before reporting, so a
     * non-stock identity here means the reply is not a v2 STATUS. */
    return status->reserved == 0u && status->tone_mode <= PT_TONE_MODE_HLG &&
           pt_stock_area_valid(status->stock_area);
}

static uint32_t photo_menu_value(const PhotoStatus *status)
{
    pt_state state = policy_state(status);
    return pt_protocol_menu_value(status->stock_area, pt_sdr_heif_selected(&state), 0, 0);
}

static int policy_self_check(void)
{
    pt_state state = {0};
    state.feature_allowed = 1;
    state.sdr_wired = 1;
    state.preimage_ok = 1;
    state.ordinary_release = 1;
    state.tone_mode = PT_TONE_MODE_SDR;
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_FX;
    state.sdr_heif = 1u;
    if (pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u,
                          PT_DCF_TYPE_HEIF, PT_CONTAINER_HEIF) !=
            PT_SDR_MODE_HEIF ||
        pt_sdr_effective_mode(&state, PT_SDR_MODE_HEIF, 0u) !=
            PT_SDR_MODE_HEIF)
        return 0;
    return 1;
}

static void schedule_retry(const FxServiceModule *api, uint32_t delay_ms)
{
    photo.retry_at = later(api, delay_ms);
}

static int stage_wait(const FxServiceModule *api, FxResult result,
                      uint32_t reply_phase)
{
    if (result == FX_OK) {
        photo.phase = reply_phase;
        photo.retry_at = 0u;
        return 0;
    }
    if (result == FX_ARGUMENT || result == FX_INTEGRITY)
        return (int)result;
    schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS : PT_RETRY_MS);
    photo.phase = PT_PH_ACTIVE;
    return 0;
}

static int finish_open(const FxServiceModule *api,
                       const FxServiceReply *reply, uint64_t *binding)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK && reply->value[0] != 0u) {
        *binding = reply->value[0];
        photo.phase = PT_PH_ACTIVE;
        return 0;
    }
    if (result == FX_OK || waitable_result(result) ||
        result == FX_STALE) {
        schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                              : PT_RETRY_MS);
        photo.phase = PT_PH_ACTIVE;
        return 0;
    }
    return (int)result;
}

static int submit_gate_get(const FxServiceModule *api)
{
    return stage_wait(api,
        fx_sdk_z63_gate_get(&photo.client, api, photo.gate_binding,
                            PT_CATALOG_FEATURE_ID),
        PT_PH_GATE_GET_REPLY);
}

static int submit_status(const FxServiceModule *api)
{
    return stage_wait(api,
        fx_sdk_z63_photo_tools_status(&photo.client, api,
                                      photo.tools_binding),
        PT_PH_STATUS_REPLY);
}

/* Give polling one turn before retrying, even when every tick exceeds the backoff. */
static int menu_retry_wait(const FxServiceModule *api, uint64_t *retry_at)
{
    if (!*retry_at) return 0;
    if (api->time_ms >= *retry_at) *retry_at = 0u;
    return 1;
}

static void pt_nrow_desired(uint32_t idx, uint32_t *vis, uint32_t *val)
{
    *vis = 0u;
    *val = 0u;
    if (!photo.gate_on || !photo.status_valid || !(photo.status.flags & FX_Z63_PT_F_ADMITTED))
        return;
    if (idx != PT_NROW_SDR || photo.sdr_hide_pending) return;
    pt_state state = policy_state(&photo.status);
    *vis = pt_sdr_menu_allowed(&state) ? 1u : 0u;
    *val = photo.sdr_heif;
}

/* Why a photo is saved as JPEG although HEIF is chosen; the same conditions as the Port's hook. */
enum { PT_HEIF_OK = 0, PT_HEIF_RECORDING, PT_HEIF_HIGH_SPEED };
static uint32_t heif_note(void)
{
    if (!photo.sdr_heif || !photo.status_valid || photo.status.tone_mode != PT_TONE_MODE_SDR)
        return PT_HEIF_OK;              /* in HLG the camera itself saves HEIF */
    if (photo.status.flags & FX_Z63_PT_F_RECORD_BUSY) return PT_HEIF_RECORDING;
    pt_state state = policy_state(&photo.status);
    return pt_sdr_route_ready(&state) ? PT_HEIF_OK : PT_HEIF_HIGH_SPEED;
}

static void sdr_options(uint16_t (*options)[FX_Z63_MENU2_OPTION_UTF16], uint32_t note)
{
    /* the camera's menu has room for about twelve characters */
    static const uint16_t *const k_heif[] = {
        u"HEIF", u"HEIF停:录像中", u"HEIF停:高速帧",
    };
    static const uint16_t *const k_ultra[] = {
        u"HEIF 超精细", u"超精细停:录像中", u"超精细停:高速帧",
    };
    pt_m2_copy_u16(options[0], FX_Z63_MENU2_OPTION_UTF16, u"JPEG");
    pt_m2_copy_u16(options[1], FX_Z63_MENU2_OPTION_UTF16, k_heif[note]);
    if (photo.status.flags & FX_Z63_PT_F_SDR_ULTRA)
        pt_m2_copy_u16(options[2], FX_Z63_MENU2_OPTION_UTF16, k_ultra[note]);
}

static int submit_nrow_register(const FxServiceModule *api, uint32_t idx)
{
    static const uint16_t k_sdr_zh[] = u"SDR";
    static const uint16_t k_sdr_en[] = u"SDR";
    static const uint16_t k_sdr_hz[] = u"在 SDR 上向右选择 JPEG 或 HEIF。";
    static const uint16_t k_sdr_he[] = u"Right for SDR JPEG or HEIF.";
    uint32_t vis = 0u, val = 0u;
    pt_nrow_desired(idx, &vis, &val);
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    pt_m2_copy_id(row.id, "phototls.sdr");
    row.visible = vis;
    row.enabled = 1u;
    row.value = val;
    row.place = FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE;
    row.control = FX_Z63_MENU2_CONTROL_CHOICE;
    row.order = 10;
    pt_m2_copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_sdr_zh);
    pt_m2_copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_sdr_en);
    pt_m2_copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, k_sdr_hz);
    pt_m2_copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, k_sdr_he);
    photo.heif_note = heif_note();
    sdr_options(row.options, photo.heif_note);
    row.option_count = (photo.status.flags & FX_Z63_PT_F_SDR_ULTRA) ? 3u : 2u;
    photo.nrow_op_idx = idx;
    photo.nrow_vis[idx] = (uint8_t)vis;
    photo.nrow_val[idx] = val;
    return stage_wait(api,
        fx_sdk_z63_menu2_register(&photo.client, api, photo.menu_binding, &row),
        PT_PH_NROW_REG_REPLY);
}

static int submit_nrow_update(const FxServiceModule *api, uint32_t idx,
                              uint32_t vis, uint32_t val)
{
    FxZ63Menu2Update upd = {0};
    upd.handle = photo.nrow_handles[idx];
    upd.visible = vis ? 1u : 0u;
    upd.enabled = 1u;
    upd.value = val;
    if (idx == PT_NROW_SDR) {
        photo.heif_note = heif_note();
        sdr_options(upd.options, photo.heif_note);
    }
    photo.nrow_op_idx = idx;
    FxResult result = fx_sdk_z63_menu2_update(&photo.client, api, photo.menu_binding, &upd);
    if (result == FX_OK) {
        photo.nrow_vis[idx] = (uint8_t)upd.visible;
        photo.nrow_val[idx] = val;
    } else {
        photo.nrow_val[idx] = UINT32_MAX;
    }
    return stage_wait(api, result, PT_PH_NROW_UPD_REPLY);
}

static int finish_nrow_reg(const FxServiceModule *api, FxServiceReply *reply)
{
    uint32_t h = 0u;
    uint32_t idx = photo.nrow_op_idx;
    if (idx < PT_NROW_COUNT && fx_sdk_z63_menu2_take_register(reply, &h) == FX_OK && h) {
        photo.nrow_handles[idx] = h;
    } else if (idx < PT_NROW_COUNT) {
        photo.nrow_handles[idx] = 0u;
        photo.nrow_retry_at = later(api, PT_RETRY_MS);
    }
    return 0;
}

/* Only a successful hide flushes older clicks. Keep retrying it even if the
 * gate or quality recovers before the next UPDATE. */
static void invalidate_sdr_row(void)
{
    if (photo.nrow_handles[PT_NROW_SDR] &&
        (photo.nrow_vis[PT_NROW_SDR] || photo.nrow_val[PT_NROW_SDR] == UINT32_MAX))
        photo.sdr_hide_pending = 1u;
    if (photo.pending_action == PT_ACTION_SDR_HEIF || photo.pending_action == PT_ACTION_SDR_JPEG)
        photo.pending_action = 0u;
}

static int finish_nrow_upd(const FxServiceModule *api, const FxServiceReply *reply)
{
    uint32_t idx = photo.nrow_op_idx;
    FxResult result = (FxResult)reply->result;
    if (idx == PT_NROW_SDR && (result == FX_STALE || (result == FX_OK && !photo.nrow_vis[idx])))
        photo.sdr_hide_pending = 0u;
    if (result == FX_STALE && idx < PT_NROW_COUNT) {
        photo.nrow_handles[idx] = 0u;
    } else if (result != FX_OK && idx < PT_NROW_COUNT) {
        /* The Port did not accept the cached value. Retry the row without
         * blocking gate and status checks when the menu stays busy. */
        photo.nrow_vis[idx] = 0u;
        photo.nrow_val[idx] = UINT32_MAX;
        photo.nrow_retry_at = later(api, result == FX_BUSY ? PT_BUSY_RETRY_MS : PT_RETRY_MS);
    }
    return 0;
}

static int finish_nrow_event(const FxServiceModule *api, FxServiceReply *reply)
{
    uint32_t idx = photo.nrow_op_idx;
    FxZ63Menu2Event ev;
    FxResult r = fx_sdk_z63_menu2_take_event(reply, &ev);
    if (r == FX_STALE && idx < PT_NROW_COUNT) {
        photo.nrow_handles[idx] = 0u;
        return 0;
    }
    if (r != FX_OK || idx >= PT_NROW_COUNT || ev.handle != photo.nrow_handles[idx] ||
        ev.reserved || ev.value > PT_SDR_PICK_ULTRA ||
        (ev.value == PT_SDR_PICK_ULTRA && !(photo.status.flags & FX_Z63_PT_F_SDR_ULTRA)))
        return 0;
    if (ev.event != 1u && ev.event != FX_Z63_MENU2_CONTROL_CHOICE)
        return 0;
    /* Confirm the row after the Port settles, then poll for a newer pick. */
    photo.config_resume = 0u;
    photo.nrow_val[idx] = UINT32_MAX;
    photo.next_nrow_poll_at = api->time_ms;
    photo.pending_pick = ev.value;
    photo.pending_action = ev.value ? PT_ACTION_SDR_HEIF : PT_ACTION_SDR_JPEG;
    photo.apply_attempts = 0u;
    photo.status_valid = 0u;
    photo.next_gate_at = api->time_ms;
    return 0;
}

/* Returns 1 after it sent a request; the caller must then stop for this turn. */
static int nrow_sync_step(const FxServiceModule *api)
{
    if (!photo.menu_binding || menu_retry_wait(api, &photo.nrow_retry_at))
        return 0;
    for (uint32_t i = 0u; i < PT_NROW_COUNT; ++i) {
        uint32_t vis = 0u, val = 0u;
        pt_nrow_desired(i, &vis, &val);
        if (!photo.nrow_handles[i]) {
            if (vis) {
                (void)submit_nrow_register(api, i);
                return 1;
            }
            continue;
        }
        if (photo.nrow_vis[i] != (uint8_t)vis || photo.nrow_val[i] != val ||
            (i == PT_NROW_SDR && vis && photo.heif_note != heif_note())) {
            (void)submit_nrow_update(api, i, vis, val);
            return 1;
        }
    }
    return 0;
}

static int nrow_poll_step(const FxServiceModule *api)
{
    if (!photo.menu_binding || !photo.gate_on || api->time_ms < photo.next_nrow_poll_at)
        return 0;
    for (uint32_t k = 0u; k < PT_NROW_COUNT; ++k) {
        uint32_t idx = (photo.nrow_idx + k) % PT_NROW_COUNT;
        if (idx == PT_NROW_SDR && photo.sdr_hide_pending) continue;
        if (photo.nrow_handles[idx] && photo.nrow_vis[idx]) {
            photo.nrow_idx = (idx + 1u) % PT_NROW_COUNT;
            photo.nrow_op_idx = idx;
            photo.next_nrow_poll_at = later(api, PT_POLL_MS);
            return stage_wait(api,
                fx_sdk_z63_menu2_event(&photo.client, api, photo.menu_binding,
                                       photo.nrow_handles[idx]),
                PT_PH_NROW_EVENT_REPLY);
        }
    }
    photo.next_nrow_poll_at = later(api, PT_POLL_MS);
    return 0;
}

static int submit_register(const FxServiceModule *api)
{
    /* Replaced by self-declared TOGGLE row driven via mm2_step(). */
    (void)api;
    photo.menu_handle = 0u;
    photo.menu_visible = 0u;
    photo.menu_synced = 1u;
    photo.setup_done = 1u;      /* nothing to wait for: go on to STATUS */
    photo.phase = PT_PH_ACTIVE;
    return 0;
}

static int submit_show(const FxServiceModule *api, uint32_t visible)
{
    return stage_wait(api,
        pt_m2_update(&photo.client, api, photo.menu_binding,
                     photo.menu_handle, visible, photo.seen_menu_value),
        PT_PH_SHOW_REPLY);
}

static int submit_dispatch(const FxServiceModule *api, uint32_t value)
{
    photo.dispatch_value = value;
    return stage_wait(api,
        pt_m2_update(&photo.client, api, photo.menu_binding,
                     photo.menu_handle, photo.menu_visible, value),
        PT_PH_DISPATCH_REPLY);
}

static int submit_restore(const FxServiceModule *api)
{
    photo.restore_attempts++;
    return stage_wait(api,
        fx_sdk_z63_photo_tools_restore(&photo.client, api,
                                       photo.tools_binding),
        PT_PH_RESTORE_REPLY);
}

static void drop_pending(const FxServiceModule *api)
{
    (void)api;
    photo.pending_action = 0u;
    photo.apply_attempts = 0u;
    photo.apply_kind = PT_APPLY_NONE;
    photo.status_valid = 0u;
}

/* Publish the plugin-owned selection to the Port hooks and menu projection. */
static int submit_report(const FxServiceModule *api)
{
    FxZ63PhotoToolsReport report;
    pt_state state = policy_state(&photo.status);
    uint32_t flags = 0u;
    if (pt_report_flags(&state, &flags) != PT_OK)
        return (int)FX_ARGUMENT;
    report.flags = flags;
    report.image_area = photo.status.stock_area;
    report.selected_custom = 0u;
    report.wide_stage = 0u;
    report.wide_failed_stage = 0u;
    report.sdr_ack = (flags & PT_REPORT_F_SDR_HEIF) ? FX_Z63_PT_F_SDR_CONFIRMED : 0u;
    photo.reported_flags = flags;
    photo.reported_area = report.image_area;
    return stage_wait(api,
        fx_sdk_z63_photo_tools_report(&photo.client, api,
                                      photo.tools_binding, &report),
        PT_PH_REPORT_REPLY);
}

static void withdraw_sdr(void)
{
    photo.config_pick = 0u;
    photo.sdr_heif = 0u;
    photo.status_valid = 0u;
    photo.report_dirty = 1u;
    photo.nrow_val[PT_NROW_SDR] = UINT32_MAX;
}

static int submit_pending_action(const FxServiceModule *api)
{
    pt_state state = policy_state(&photo.status);
    pt_result policy_result;
    uint32_t action = photo.pending_action;
    FxResult result;

    if (action == PT_ACTION_SDR_JPEG || action == PT_ACTION_SDR_HEIF) {
        int heif = action == PT_ACTION_SDR_HEIF ? 1 : 0;
        policy_result = pt_select_sdr_result(&state, heif);
        if (photo.sdr_hide_pending || policy_result != PT_OK ||
            (photo.pending_pick == PT_SDR_PICK_ULTRA && !(photo.status.flags & FX_Z63_PT_F_SDR_ULTRA))) {
            if (photo.sdr_heif) withdraw_sdr();
            drop_pending(api);
            return 0;
        }
        if (pt_sdr_burst_mode(&state) && state.tone_mode == PT_TONE_MODE_SDR) {
            /* Already SDR. This includes cancelling HEIF by choosing JPEG.
             * Re-read STATUS before REPORT and never write a burst tone. */
            photo.config_pick = 1u;
            photo.sdr_heif = photo.pending_pick;
            photo.report_dirty = 1u;
            photo.dirty = 1u;
            drop_pending(api);
            return 0;
        }
        /* Both choices sit under the camera's SDR row, so both need tone mode
         * SDR: in HLG the camera only writes HEIF. The Port writes the stock
         * tone key with read-back; the selection itself is ours. */
        photo.apply_kind = PT_APPLY_WRITE_TONE;
        photo.apply_value = photo.pending_pick;
        photo.apply_attempts++;
        result = fx_sdk_z63_photo_tools_write_tone(
            &photo.client, api, photo.tools_binding,
            PT_TONE_MODE_SDR);
        return stage_wait(api, result, PT_PH_APPLY_REPLY);
    }

    if (action == PT_ACTION_RESTORE) {
        photo.pending_action = 0u;
        return submit_restore(api);
    }

    drop_pending(api);
    return 0;
}

static int finish_gate_get(const FxServiceModule *api,
                           const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        uint32_t now_on;
        if (reply->value[0] > 1u) {
            photo.ready = 0u;
            photo.status_valid = 0u;
            schedule_retry(api, PT_RETRY_MS);
            return 0;
        }
        now_on = reply->value[0] == 1u ? 1u : 0u;
        photo.ready = 1u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        if (now_on) {
            photo.gate_on = 1u;
            /* A slow worker could otherwise recheck the gate forever. */
            if (!photo.status_valid && photo.setup_done && !photo.need_restore && !photo.turn_off)
                return submit_status(api);
        } else {
            if (photo.gate_on ||
                (photo.menu_synced && photo.seen_menu_value != 0u))
                photo.stock_menu_pending = 1u;
            photo.gate_on = 0u;
            photo.config_pick = photo.config_resume = 0u;
            invalidate_sdr_row();
            photo.pending_action = 0u;
            photo.status_valid = 0u;
            photo.report_published = photo.report_retries = 0u;
            photo.next_status_at = later(api, PT_POLL_MS);
            if (photo.dirty)
                photo.need_restore = 1u;
        }
        return 0;
    }
    if (waitable_result(result)) {
        photo.ready = 0u;
        photo.gate_on = 0u;
        photo.status_valid = 0u;
        schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                              : PT_RETRY_MS);
        return 0;
    }
    return (int)result;
}

static int finish_status(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    PhotoStatus decoded;
    if (result == FX_OK) {
        if (reply->bytes != (uint32_t)sizeof(FxZ63PhotoToolsStatus)) {
            photo.status_valid = 0u;
            if (photo.gate_on)
                photo.turn_off = 1u;
            schedule_retry(api, PT_RETRY_MS);
            return 0;
        }
        decode_status(reply, &decoded);
        if (!status_policy_ok(&decoded)) {
            photo.status_valid = 0u;
            if (photo.gate_on)
                photo.turn_off = 1u;
            schedule_retry(api, PT_RETRY_MS);
            return 0;
        }
        pt_state status_state = policy_state(&decoded);
        if (!pt_sdr_menu_allowed(&status_state) ||
            (photo.status.tone_mode == PT_TONE_MODE_SDR && decoded.tone_mode == PT_TONE_MODE_HLG))
            invalidate_sdr_row();
        photo.status = decoded;
        photo.status_valid = 1u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        photo.next_status_at = later(api, PT_STATUS_MS);
        if (photo.config_resume && photo.gate_on && !photo.pending_action &&
            !photo.config_pick && pt_sdr_menu_allowed(&status_state)) {
            uint32_t saved = photo.config_resume;
            photo.config_resume = 0u;
            /* Restore by REPORT only. Do not reinterpret Ultra as stock HEIF on older Ports. */
            if (decoded.tone_mode == PT_TONE_MODE_SDR &&
                !(decoded.flags & FX_Z63_PT_F_SDR_FAILED) &&
                (saved != PT_SDR_PICK_ULTRA || (decoded.flags & FX_Z63_PT_F_SDR_ULTRA))) {
                photo.sdr_heif = saved;
                photo.report_dirty = photo.dirty = 1u;
            }
        }
        if (photo.sdr_heif) {
            /* A stock HLG change or a lost route cancels the choice. Only
             * temporary capture constraints may resume it without a click. */
            if (!pt_sdr_menu_allowed(&status_state) || decoded.tone_mode != PT_TONE_MODE_SDR ||
                (photo.sdr_heif == PT_SDR_PICK_ULTRA && !(decoded.flags & FX_Z63_PT_F_SDR_ULTRA)) ||
                (decoded.flags & FX_Z63_PT_F_SDR_FAILED)) {
                if (decoded.flags & FX_Z63_PT_F_SDR_FAILED) {
                    photo.config_value = 0u;
                    photo.config_dirty = 1u;
                }
                photo.config_pick = 0u;
                photo.sdr_heif = 0u;
                photo.report_dirty = 1u;
                if (!status_state.feature_allowed || !status_state.preimage_ok ||
                    !(decoded.flags & FX_Z63_PT_F_SDR_PREIMAGE) ||
                    !(decoded.flags & FX_Z63_PT_F_SDR_WIRED))
                    photo.need_restore = photo.dirty;
            }
        }
        if (!(decoded.flags & FX_Z63_PT_F_ADMITTED)) {
            photo.pending_action = 0u;
            return 0;
        }
        /* The Port drops its published REPORT when the gate arms; publish
         * our (possibly all-stock) selection once per enabled session so its
         * menu projection reflects the real stock key instead of assuming FX. */
        if (photo.gate_on && !photo.report_published) {
            photo.report_published = 1u;
            photo.report_dirty = 1u;
        } else if (photo.gate_on && !photo.pending_action && !photo.report_dirty) {
            /* tone, picture area, release mode or recording changed on the camera */
            pt_state state = policy_state(&photo.status);
            uint32_t flags = 0u;
            if (pt_report_flags(&state, &flags) == PT_OK &&
                (flags != photo.reported_flags || decoded.stock_area != photo.reported_area))
                photo.report_dirty = 1u;
        }
        return 0;
    }
    photo.status_valid = 0u;
    if (waitable_result(result)) {
        schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                              : PT_RETRY_MS);
        return 0;
    }
    if (result == FX_STALE) {
        photo.tools_binding = 0u;
        if (photo.gate_on)
            photo.turn_off = 1u;
        schedule_retry(api, PT_RETRY_MS);
        return 0;
    }
    if (photo.gate_on)
        photo.turn_off = 1u;
    schedule_retry(api, PT_RETRY_MS);
    return 0;
}

static int finish_register(const FxServiceModule *api,
                           const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK && reply->value[0] != 0u &&
        reply->value[0] <= UINT32_MAX) {
        photo.menu_handle = (uint32_t)reply->value[0];
        photo.menu_visible = 0u;
        photo.menu_synced = 0u;
        return 0;
    }
    photo.menu_handle = 0u;
    photo.menu_visible = 0u;
    photo.menu_synced = 0u;
    if (result == FX_STATE) {
        if (photo.gate_on)
            photo.turn_off = 1u;
        schedule_retry(api, PT_STATUS_MS);
        return 0;
    }
    if (waitable_result(result)) {
        schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                              : PT_RETRY_MS);
        return 0;
    }
    if (photo.gate_on)
        photo.turn_off = 1u;
    schedule_retry(api, PT_STATUS_MS);
    return 0;
}

static int finish_show(const FxServiceModule *api,
                       const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        photo.menu_visible = 1u;
        photo.setup_done = 1u;
        photo.menu_synced = 0u;
        return 0;
    }
    photo.menu_visible = 0u;
    if (result == FX_STALE) {
        photo.menu_handle = 0u;
        photo.setup_done = 0u;
        photo.menu_synced = 0u;
        return 0;
    }
    if (waitable_result(result)) {
        if (result == FX_CAPABILITY) {
            photo.menu_handle = 0u;
            photo.setup_done = 0u;
            photo.menu_synced = 0u;
        }
        schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                              : PT_RETRY_MS);
        return 0;
    }
    photo.menu_handle = 0u;
    photo.setup_done = 0u;
    photo.menu_synced = 0u;
    if (photo.gate_on)
        photo.turn_off = 1u;
    schedule_retry(api, PT_STATUS_MS);
    return 0;
}

static void apply_settled(const FxServiceModule *api, uint32_t report_dirty)
{
    photo.pending_action = 0u;
    photo.apply_attempts = 0u;
    photo.dirty = 1u;
    photo.report_dirty = report_dirty;
    photo.status_valid = 0u;
    photo.next_gate_at = later(api, PT_POLL_MS);
    photo.next_status_at = api->time_ms;
}

static int apply_failed(const FxServiceModule *api, FxResult result)
{
    if (result == FX_BUSY && photo.apply_attempts < PT_APPLY_RETRIES) {
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    if (photo.apply_kind == PT_APPLY_WRITE_TONE && result == FX_INTERRUPTED) {
        withdraw_sdr();
    } else if (photo.apply_kind == PT_APPLY_WRITE_TONE && (photo.sdr_heif || result == FX_INTEGRITY)) {
        photo.sdr_heif = 0u;
        if (result == FX_INTEGRITY) photo.dirty = 1u;
        photo.need_restore = photo.dirty;
    }
    photo.pending_action = 0u;
    photo.apply_attempts = 0u;
    photo.apply_kind = PT_APPLY_NONE;
    photo.status_valid = 0u;
    photo.next_status_at = api->time_ms;
    schedule_retry(api, waitable_result(result) ? PT_RETRY_MS
                                                : PT_BUSY_RETRY_MS);
    return 0;
}

static int finish_apply(const FxServiceModule *api,
                        const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result != FX_OK)
        return apply_failed(api, result);
    /* The stock write succeeded. Adopt the plugin-side mirror of the choice
     * and republish the REPORT so the Port hooks see the new selection. The
     * stock key itself was already written with read-back by the Port. */
    apply_settled(api, 1u);
    if (photo.apply_kind == PT_APPLY_WRITE_TONE) {
        photo.config_pick = 1u;
        photo.sdr_heif = photo.apply_value;
    }
    photo.apply_kind = PT_APPLY_NONE;
    return 0;
}

static int finish_report(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    /* The release can change between STATUS and REPORT. On a transient
     * refusal, recompute the authorization before saving any preference.
     * INTERRUPTED still cancels an obsolete click immediately. */
    if (result == FX_BUSY && (photo.status.flags & FX_Z63_PT_F_SDR_BURST) &&
        photo.report_retries < PT_APPLY_RETRIES - 1u) {
        ++photo.report_retries;
        photo.status_valid = 0u;
        photo.next_gate_at = api->time_ms;
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    photo.report_retries = 0u;
    if (photo.config_pick) {
        photo.config_pick = photo.config_resume = 0u;
        if (result == FX_OK) {
            photo.config_value = (photo.reported_flags & PT_REPORT_F_SDR_ULTRA)
                               ? PT_SDR_PICK_ULTRA : !!(photo.reported_flags & PT_REPORT_F_SDR_HEIF);
            photo.config_loaded = photo.config_dirty = 1u;
        }
    }
    if (result == FX_OK) {
        photo.report_dirty = 0u;
        photo.status_valid = 0u;
        photo.next_status_at = api->time_ms;
        return 0;
    }
    if (result == FX_INTERRUPTED && (photo.reported_flags & PT_REPORT_F_SDR_HEIF)) {
        withdraw_sdr();
        return 0;
    }
    photo.need_restore = photo.dirty;
    photo.report_published = 0u;
    photo.report_dirty = 0u;
    photo.sdr_heif = 0u;
    /* Keep the last valid STATUS so rows can show the rollback even when
     * the next stock REPORT is refused too. Retry it on the next poll. */
    photo.next_status_at = later(api, PT_STATUS_MS);
    schedule_retry(api, PT_RETRY_MS);
    return 0;
}

static int finish_restore(const FxServiceModule *api,
                          const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        /* The Port dropped its mirrors; drop ours too so a later REPORT
         * never republishes a withdrawn selection. */
        photo.sdr_heif = 0u;
        photo.report_dirty = 0u;
        photo.dirty = 0u;
        photo.need_restore = 0u;
        photo.restore_attempts = 0u;
        photo.pending_action = 0u;
        photo.apply_attempts = 0u;
        photo.apply_kind = PT_APPLY_NONE;
        photo.status_valid = 0u;
        if (!photo.gate_on)
            photo.stock_menu_pending = 1u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        return 0;
    }
    if (result == FX_BUSY &&
        photo.restore_attempts < PT_APPLY_RETRIES) {
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    if (result == FX_STALE)
        photo.tools_binding = 0u;
    photo.restore_attempts = 0u;
    photo.need_restore = photo.dirty ? 1u : 0u;
    schedule_retry(api, result == FX_BUSY ? PT_BUSY_RETRY_MS
                                          : PT_STATUS_MS);
    return 0;
}

static int finish_dispatch(const FxServiceModule *api,
                           const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        photo.menu_synced = 1u;
        photo.seen_menu_value = photo.dispatch_value;
        photo.stock_menu_pending = 0u;
        return 0;
    }
    if (result == FX_BUSY) {
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    photo.menu_synced = 0u;
    if (result == FX_STALE) {
        photo.menu_handle = 0u;
        photo.menu_visible = 0u;
        photo.setup_done = 0u;
    }
    if (photo.gate_on)
        photo.turn_off = 1u;
    schedule_retry(api, PT_RETRY_MS);
    return 0;
}

static int finish_gate_off(const FxServiceModule *api,
                           const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        photo.gate_on = 0u;
        invalidate_sdr_row();
        photo.turn_off = 0u;
        photo.disable_attempts = 0u;
        photo.pending_action = 0u;
        photo.status_valid = 0u;
        photo.report_published = 0u;
        if (photo.dirty)
            photo.need_restore = 1u;
        photo.stock_menu_pending = 1u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        return 0;
    }
    if (result == FX_BUSY &&
        photo.disable_attempts < PT_APPLY_RETRIES) {
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    photo.turn_off = 0u;
    photo.disable_attempts = 0u;
    photo.pending_action = 0u;
    photo.status_valid = 0u;
    photo.next_gate_at = later(api, PT_STATUS_MS);
    schedule_retry(api, PT_RETRY_MS);
    return 0;
}

/* One owner-scoped record. Unavailable media must not block menu polling. */
static int config_step(const FxServiceModule *api)
{
    FxResult rc;
    FxZ63CardConfigRecord rec = {0};
    if (!photo.config_binding) {
        rc = fx_sdk_open(&photo.client, api, FX_Z63_CARD_CONFIG_BINDING, FX_Z63_CARD_CONFIG_VERSION);
        if (rc == FX_OK) photo.phase = PT_PH_CONFIG_OPEN;
    } else if (photo.config_dirty) {
        rec.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
        rec.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
        memcpy(rec.record, "SDR1", 4u);
        rec.record[4] = (uint8_t)photo.config_value;
        rec.record[5] = (uint8_t)~rec.record[4];
        rc = fx_sdk_z63_plugin_config_write(&photo.client, api, photo.config_binding, &rec);
        if (rc == FX_OK) photo.phase = PT_PH_CONFIG_WRITE;
    } else {
        rc = fx_sdk_z63_plugin_config_read(&photo.client, api, photo.config_binding, &rec);
        if (rc == FX_OK) photo.phase = PT_PH_CONFIG_READ;
    }
    if (rc != FX_OK) photo.config_retry = later(api, PT_STATUS_MS);
    return 0;
}

static int finish_normal_reply(const FxServiceModule *api,
                               FxServiceReply *reply)
{
    uint32_t phase = photo.phase;
    FxResult result = (FxResult)reply->result;
    photo.phase = PT_PH_ACTIVE;
    photo.retry_at = 0u;

    switch (phase) {
    case PT_PH_CONFIG_OPEN:
    case PT_PH_CONFIG_READ:
    case PT_PH_CONFIG_WRITE:
        if (phase == PT_PH_CONFIG_OPEN && result == FX_OK && reply->value[0]) {
            photo.config_binding = reply->value[0];
        } else if (phase == PT_PH_CONFIG_WRITE && result == FX_OK) {
            photo.config_dirty = 0u;
        } else if (phase == PT_PH_CONFIG_READ && (result == FX_OK || result == FX_EMPTY)) {
            photo.config_loaded = 1u;
            const uint8_t *d = reply->data;
            if (result == FX_OK && reply->bytes == sizeof(FxZ63CardConfigRecord) &&
                read_u32(d) == FX_Z63_CARD_CONFIG_PATH_PLUGIN &&
                read_u32(d + 4) == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
                !read_u32(d + 8) && !read_u32(d + 12) &&
                !memcmp(d + 16, "SDR1", 4u) && (d[20] == 1u || d[20] == PT_SDR_PICK_ULTRA) &&
                (d[20] ^ d[21]) == 255u) {
                photo.config_resume = d[20];
                photo.status_valid = 0u;
                photo.next_status_at = api->time_ms;
            }
        } else {
            if (result == FX_STALE) photo.config_binding = 0u;
            photo.config_retry = later(api, PT_STATUS_MS);
        }
        return 0;
    case PT_PH_OPEN_TOOLS_REPLY:
        return finish_open(api, reply, &photo.tools_binding);
    case PT_PH_OPEN_MENU_REPLY:
        return finish_open(api, reply, &photo.menu_binding);
    case PT_PH_OPEN_GATE_REPLY:
        return finish_open(api, reply, &photo.gate_binding);
    case PT_PH_GATE_GET_REPLY:
        return finish_gate_get(api, reply);
    case PT_PH_STATUS_REPLY:
        return finish_status(api, reply);
    case PT_PH_REGISTER_REPLY:
        return finish_register(api, reply);
    case PT_PH_SHOW_REPLY:
        return finish_show(api, reply);
    case PT_PH_APPLY_REPLY:
        return finish_apply(api, reply);
    case PT_PH_REPORT_REPLY:
        return finish_report(api, reply);
    case PT_PH_RESTORE_REPLY:
        return finish_restore(api, reply);
    case PT_PH_DISPATCH_REPLY:
        return finish_dispatch(api, reply);
    case PT_PH_GATE_OFF_REPLY:
        return finish_gate_off(api, reply);
    case PT_PH_NROW_REG_REPLY:
        return finish_nrow_reg(api, reply);
    case PT_PH_NROW_UPD_REPLY:
        return finish_nrow_upd(api, reply);
    case PT_PH_NROW_EVENT_REPLY:
        return finish_nrow_event(api, reply);
    default:
        if (result == FX_OK)
            return 0;
        schedule_retry(api, PT_RETRY_MS);
        return 0;
    }
}

static int active_step(const FxServiceModule *api)
{
    FxResult result;
    if (!photo.tools_binding) {
        result = fx_sdk_open(&photo.client, api,
                             FX_Z63_PHOTO_TOOLS_BINDING,
                             FX_Z63_PHOTO_TOOLS_VERSION);
        return stage_wait(api, result, PT_PH_OPEN_TOOLS_REPLY);
    }
    if (!photo.menu_binding) {
        result = fx_sdk_open(&photo.client, api, FX_Z63_MENU_BINDING,
                             FX_Z63_MENU_VERSION);
        return stage_wait(api, result, PT_PH_OPEN_MENU_REPLY);
    }
    if (!photo.gate_binding) {
        result = fx_sdk_open(&photo.client, api, FX_Z63_GATE_BINDING,
                             FX_Z63_GATE_VERSION);
        return stage_wait(api, result, PT_PH_OPEN_GATE_REPLY);
    }
    if (!photo.ready)
        return submit_gate_get(api);

    if (photo.turn_off) {
        if (photo.gate_on) {
            photo.disable_attempts++;
            result = fx_sdk_z63_gate_set(
                &photo.client, api, photo.gate_binding,
                PT_CATALOG_FEATURE_ID, 0u);
            return stage_wait(api, result, PT_PH_GATE_OFF_REPLY);
        }
        photo.turn_off = 0u;
        if (photo.dirty)
            photo.need_restore = 1u;
    }

    if (photo.need_restore && photo.tools_binding)
        return submit_restore(api);

    if (!photo.setup_done) {
        if (photo.menu_handle)
            return submit_show(api, 1u);
        return submit_register(api);
    }

    if (!photo.gate_on) {
        if (nrow_sync_step(api))
            return 0;
        if (photo.stock_menu_pending && photo.menu_handle)
            return submit_dispatch(api, 0u);
        if (photo.stock_menu_pending)
            photo.stock_menu_pending = 0u;
        if (api->time_ms >= photo.next_gate_at)
            return submit_gate_get(api);
        return 0;
    }

    if (photo.pending_action) {
        if (!photo.status_valid) {
            if (api->time_ms >= photo.next_gate_at)
                return submit_gate_get(api);
            return submit_status(api);
        }
        return submit_pending_action(api);
    }

    if (!photo.status_valid) {
        if (api->time_ms >= photo.next_gate_at)
            return submit_gate_get(api);
        return submit_status(api);
    }

    if ((!photo.config_loaded || photo.config_dirty) && !photo.config_pick &&
        !photo.pending_action && api->time_ms >= photo.config_retry &&
        !(photo.status.flags & FX_Z63_PT_F_RECORD_BUSY))
        return config_step(api);

    /* Publish a changed selection only from a fresh STATUS, so the Port
     * menu projection never combines our selector with a stale stock area. */
    if (photo.status.flags & FX_Z63_PT_F_ADMITTED) {
        if (photo.report_dirty)
            return submit_report(api);
    }
    if (nrow_sync_step(api))
        return 0;

    if (photo.menu_handle) {
        uint32_t value = photo_menu_value(&photo.status);
        if (photo.stock_menu_pending && !photo.gate_on)
            value = 0u;
        if (!photo.menu_synced || value != photo.seen_menu_value)
            return submit_dispatch(api, value);
    }

    /* A slow worker may find every poll due. Service the oldest deadline first. */
    uint64_t menu_at = photo.next_nrow_poll_at;
    if (api->time_ms >= photo.next_gate_at && photo.next_gate_at <= menu_at &&
        photo.next_gate_at <= photo.next_status_at)
        return submit_gate_get(api);
    if (api->time_ms >= photo.next_status_at && photo.next_status_at <= menu_at)
        return submit_status(api);
    return nrow_poll_step(api);
}

static int normal_step(const FxServiceModule *api)
{
    if (api->time_ms < photo.retry_at)
        return 0;
    switch (photo.phase) {
    case PT_PH_ACTIVE:
        return active_step(api);
    default:
        photo.phase = PT_PH_ACTIVE;
        return 0;
    }
}

static void start_stop(void)
{
    if (photo.stopped || photo.stopping)
        return;
    photo.stopping = 1u;
    photo.pending_action = 0u;
    /* The switch is the user's setting: it stays as it is, and is not saved
     * as off either. */
    photo.stop_op = PT_ST_OP_RESTORE;
    photo.stop_inflight = 0u;
    photo.stop_attempts = 0u;
    photo.retry_at = 0u;
}

static int stop_busy_retry(const FxServiceModule *api,
                           const FxServiceReply *reply, int *retry)
{
    *retry = 0;
    if (reply && reply->result == FX_BUSY &&
        photo.stop_attempts < PT_STOP_ATTEMPTS) {
        photo.stop_attempts++;
        schedule_retry(api, PT_BUSY_RETRY_MS);
        *retry = 1;
        return 0;
    }
    photo.stop_attempts = 0u;
    return 0;
}

static void finish_stop_reply(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    uint32_t op = photo.stop_inflight;
    int retry = 0;
    photo.stop_inflight = 0u;
    stop_busy_retry(api, reply, &retry);
    if (retry)
        return;
    switch (op) {
    case PT_ST_OP_RESTORE:
        if (reply && reply->result == FX_OK)
            photo.dirty = 0u;
        photo.stop_op = PT_ST_OP_HIDE;
        break;
    case PT_ST_OP_HIDE:
        if (reply && (reply->result == FX_OK ||
                      reply->result == FX_STALE)) {
            photo.menu_visible = 0u;
            if (reply->result == FX_STALE)
                photo.menu_handle = 0u;
        }
        photo.stop_op = PT_ST_OP_UNREGISTER_SDR;
        break;
    case PT_ST_OP_UNREGISTER_SDR:
        photo.nrow_handles[PT_NROW_SDR] = 0u;
        photo.stop_op = PT_ST_OP_UNREGISTER;
        break;
    case PT_ST_OP_UNREGISTER:
        photo.menu_handle = 0u;
        photo.menu_visible = 0u;
        photo.stop_op = PT_ST_OP_CLOSE_TOOLS;
        break;
    case PT_ST_OP_CLOSE_TOOLS:
        photo.tools_binding = 0u;
        photo.stop_op = PT_ST_OP_CLOSE_MENU;
        break;
    case PT_ST_OP_CLOSE_MENU:
        photo.menu_binding = 0u;
        photo.stop_op = PT_ST_OP_CLOSE_GATE;
        break;
    case PT_ST_OP_CLOSE_GATE:
        photo.gate_binding = 0u;
        photo.stop_op = PT_ST_OP_CLOSE_CONFIG;
        break;
    case PT_ST_OP_CLOSE_CONFIG:
        photo.config_binding = 0u;
        photo.stop_op = PT_ST_OP_DONE;
        break;
    default:
        break;
    }
}

static int submit_close(const FxServiceModule *api, uint64_t binding,
                        uint32_t inflight)
{
    FxResult result = fx_sdk_platform(&photo.client, api, FX_BIND_CLOSE,
                                      binding, 0u, 0u, 0, 0u);
    if (result != FX_OK)
        return 0;
    photo.stop_inflight = inflight;
    return 1;
}

static int stop_step(const FxServiceModule *api)
{
    uint32_t guard;
    if (photo.stopped)
        return 0;
    if (photo.retry_at && api->time_ms < photo.retry_at)
        return 0;
    photo.retry_at = 0u;
    for (guard = 0u; guard < 16u; ++guard) {
        FxResult result = FX_OK;
        switch (photo.stop_op) {
        case PT_ST_OP_RESTORE:
            if (!photo.ready || !photo.dirty ||
                !photo.tools_binding) {
                photo.stop_op = PT_ST_OP_HIDE;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_photo_tools_restore(
                &photo.client, api, photo.tools_binding);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_RESTORE;
                return 0;
            }
            photo.stop_op = PT_ST_OP_HIDE;
            continue;
        case PT_ST_OP_HIDE:
            if (!photo.menu_binding || !photo.menu_handle ||
                !photo.menu_visible) {
                photo.stop_op = PT_ST_OP_UNREGISTER_SDR;
                continue;
            }
            photo.stop_attempts++;
            result = pt_m2_update(
                &photo.client, api, photo.menu_binding,
                photo.menu_handle, 0u, 0u);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_HIDE;
                return 0;
            }
            photo.menu_visible = 0u;
            photo.stop_op = PT_ST_OP_UNREGISTER_SDR;
            continue;
        case PT_ST_OP_UNREGISTER_SDR:
            if (photo.menu_binding && photo.nrow_handles[PT_NROW_SDR]) {
                photo.stop_attempts++;
                result = fx_sdk_z63_menu2_unregister(
                    &photo.client, api, photo.menu_binding, photo.nrow_handles[PT_NROW_SDR]);
                if (result == FX_OK) {
                    photo.stop_inflight = PT_ST_OP_UNREGISTER_SDR;
                    return 0;
                }
            }
            photo.stop_op = PT_ST_OP_UNREGISTER;
            continue;
        case PT_ST_OP_UNREGISTER:
            if (!photo.menu_binding || !photo.menu_handle) {
                photo.stop_op = PT_ST_OP_CLOSE_TOOLS;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_menu2_unregister(
                &photo.client, api, photo.menu_binding,
                photo.menu_handle);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_UNREGISTER;
                return 0;
            }
            photo.menu_handle = 0u;
            photo.stop_op = PT_ST_OP_CLOSE_TOOLS;
            continue;
        case PT_ST_OP_CLOSE_TOOLS:
            if (!photo.tools_binding) {
                photo.stop_op = PT_ST_OP_CLOSE_MENU;
                continue;
            }
            if (submit_close(api, photo.tools_binding,
                             PT_ST_OP_CLOSE_TOOLS))
                return 0;
            photo.tools_binding = 0u;
            photo.stop_op = PT_ST_OP_CLOSE_MENU;
            continue;
        case PT_ST_OP_CLOSE_MENU:
            if (!photo.menu_binding) {
                photo.stop_op = PT_ST_OP_CLOSE_GATE;
                continue;
            }
            if (submit_close(api, photo.menu_binding,
                             PT_ST_OP_CLOSE_MENU))
                return 0;
            photo.menu_binding = 0u;
            photo.stop_op = PT_ST_OP_CLOSE_GATE;
            continue;
        case PT_ST_OP_CLOSE_GATE:
            if (!photo.gate_binding) {
                photo.stop_op = PT_ST_OP_CLOSE_CONFIG;
                continue;
            }
            if (submit_close(api, photo.gate_binding,
                             PT_ST_OP_CLOSE_GATE))
                return 0;
            photo.gate_binding = 0u;
            photo.stop_op = PT_ST_OP_CLOSE_CONFIG;
            continue;
        case PT_ST_OP_CLOSE_CONFIG:
            if (photo.config_binding && submit_close(api, photo.config_binding, PT_ST_OP_CLOSE_CONFIG))
                return 0;
            photo.config_binding = 0u;
            photo.stop_op = PT_ST_OP_DONE;
            continue;
        case PT_ST_OP_DONE:
        default:
            photo.stopped = 1u;
            photo.stopping = 1u;
            photo.stop_inflight = 0u;
            return 0;
        }
    }
    return 0;
}

static void absorb_pending_on_stop(const FxServiceReply *reply)
{
    if (!reply || reply->result != FX_OK)
        return;
    switch (photo.phase) {
    case PT_PH_CONFIG_OPEN:
        photo.config_binding = reply->value[0];
        break;
    case PT_PH_OPEN_TOOLS_REPLY:
        if (reply->value[0])
            photo.tools_binding = reply->value[0];
        break;
    case PT_PH_OPEN_MENU_REPLY:
        if (reply->value[0])
            photo.menu_binding = reply->value[0];
        break;
    case PT_PH_OPEN_GATE_REPLY:
        if (reply->value[0])
            photo.gate_binding = reply->value[0];
        break;
    case PT_PH_GATE_GET_REPLY:
        if (reply->value[0] <= 1u) {
            photo.ready = 1u;
            photo.gate_on = reply->value[0] == 1u ? 1u : 0u;
        }
        break;
    case PT_PH_STATUS_REPLY: {
        PhotoStatus decoded;
        if (reply->bytes == (uint32_t)sizeof(FxZ63PhotoToolsStatus)) {
            decode_status(reply, &decoded);
            if (status_policy_ok(&decoded)) {
                photo.status = decoded;
                photo.status_valid = 1u;
            }
        }
        break;
    }
    case PT_PH_REGISTER_REPLY:
        if (reply->value[0] && reply->value[0] <= UINT32_MAX)
            photo.menu_handle = (uint32_t)reply->value[0];
        break;
    case PT_PH_SHOW_REPLY:
        photo.menu_visible = 1u;
        photo.setup_done = 1u;
        break;
    case PT_PH_NROW_REG_REPLY:
        if (reply->value[0] && reply->value[0] <= UINT32_MAX)
            photo.nrow_handles[PT_NROW_SDR] = (uint32_t)reply->value[0];
        break;
    case PT_PH_APPLY_REPLY:
        photo.pending_action = 0u;
        photo.dirty = 1u;
        break;
    case PT_PH_REPORT_REPLY:
        photo.report_dirty = 0u;
        break;
    case PT_PH_RESTORE_REPLY:
        photo.dirty = 0u;
        photo.need_restore = 0u;
        break;
    case PT_PH_GATE_OFF_REPLY:
        photo.gate_on = 0u;
        break;
    default:
        break;
    }
    photo.phase = PT_PH_ACTIVE;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api =
        (const FxServiceModule *)base;
    const uint32_t required =
        FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_STATE;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!policy_checked) {
        if (!policy_self_check())
            return (int)FX_INTEGRITY;
        policy_checked = 1u;
    }

    if (photo.owner != api->owner ||
        photo.generation != api->generation) {
        photo = (PhotoRuntime){0};
        photo.owner = api->owner;
        photo.generation = api->generation;
        photo.phase = PT_PH_ACTIVE;
        photo.stop_op = PT_ST_OP_RESTORE;
    }
    if (api->event == FX_EVENT_STOP)
        start_stop();
    else if (api->event == FX_EVENT_ACTION &&
             (api->event_value == PT_ACTION_SDR_JPEG ||
              api->event_value == PT_ACTION_SDR_HEIF ||
              api->event_value == PT_ACTION_RESTORE) &&
             !photo.stopping) {
        photo.pending_pick = api->event_value == PT_ACTION_SDR_HEIF;
        photo.pending_action = api->event_value;
        photo.apply_attempts = 0u;
        photo.status_valid = 0u;
        photo.next_gate_at = api->time_ms;
    }
    if (photo.stopped)
        return 0;

    if (mm2_waiting(&m2, api))
        return 0;
    if (photo.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&photo.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        photo.client.pending = 0u;
        if (photo.stopping) {
            if (photo.stop_inflight) {
                finish_stop_reply(api, taken == FX_OK ? &reply : 0);
            } else {
                absorb_pending_on_stop(taken == FX_OK ? &reply : 0);
            }
            return stop_step(api);
        }
        if (taken != FX_OK) {
            photo.phase = PT_PH_ACTIVE;
            schedule_retry(api, PT_RETRY_MS);
            return 0;
        }
        /* The worker continues a successful exchange immediately. Use that
         * turn to advance a confirmed SDR click, never an idle poll or retry.
         * normal_step keeps the gate, status, tone readback and REPORT order.
         * After REPORT, yield to mm2 as usual. */
        uint32_t phase = photo.phase;
        int tone = phase == PT_PH_APPLY_REPLY && photo.apply_kind == PT_APPLY_WRITE_TONE;
        int rc = finish_normal_reply(api, &reply);
        if (rc || reply.result != FX_OK || photo.client.pending || photo.retry_at ||
            photo.need_restore || photo.turn_off || photo.sdr_hide_pending ||
            !photo.nrow_vis[PT_NROW_SDR] || photo.nrow_val[PT_NROW_SDR] != UINT32_MAX)
            return rc;
        int sdr = photo.pending_action == PT_ACTION_SDR_JPEG ||
                  photo.pending_action == PT_ACTION_SDR_HEIF;
        if ((phase == PT_PH_NROW_EVENT_REPLY && sdr) || tone ||
            (phase == PT_PH_STATUS_REPLY && photo.status_valid &&
             (sdr || (!photo.pending_action && photo.report_dirty))))
            return normal_step(api);
        return rc;
    }
    if (photo.stopping)
        return stop_step(api);
    if (mm2_step(&m2, &photo.client, api, &k_m2_spec))
        return 0;
    return normal_step(api);
}
