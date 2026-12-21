#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"

#include <stdint.h>

#define PT_RETRY_MS 250u
#define PT_POLL_MS 250u
#define PT_STATUS_MS 1000u
#define PT_BUSY_RETRY_MS 100u
#define PT_APPLY_RETRIES 3u
#define PT_STOP_ATTEMPTS 4u

_Static_assert(FX_Z63_PHOTO_TOOLS_VERSION == 1u, "photo tools ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "photo tools menu ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "photo tools gate ABI");
_Static_assert(sizeof(FxZ63PhotoToolsStatus) == 32u, "photo tools status ABI");

enum {
    PT_PH_ACTIVE = 0,
    PT_PH_OPEN_TOOLS_REPLY,
    PT_PH_OPEN_MENU_REPLY,
    PT_PH_OPEN_GATE_REPLY,
    PT_PH_GATE_GET_REPLY,
    PT_PH_STATUS_REPLY,
    PT_PH_REGISTER_REPLY,
    PT_PH_SHOW_REPLY,
    PT_PH_APPLY_REPLY,
    PT_PH_RESTORE_REPLY,
    PT_PH_DISPATCH_REPLY,
    PT_PH_GATE_OFF_REPLY,
};

enum {
    PT_ST_OP_GATE_SET = 1,
    PT_ST_OP_PERSIST,
    PT_ST_OP_RESTORE,
    PT_ST_OP_HIDE,
    PT_ST_OP_UNREGISTER,
    PT_ST_OP_CLOSE_TOOLS,
    PT_ST_OP_CLOSE_MENU,
    PT_ST_OP_CLOSE_GATE,
    PT_ST_OP_DONE,
};

typedef struct {
    uint32_t menu_allowed;
    uint32_t sdr_heif;
    uint32_t raw_uncropped;
    uint32_t image_area;
    uint32_t ordinary_mode;
    uint32_t routeb_active;
    uint32_t sdr_route_ready;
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
    uint32_t restore_attempts;
    uint32_t disable_attempts;
    uint32_t status_valid;
    uint64_t tools_binding;
    uint64_t menu_binding;
    uint64_t gate_binding;
    uint64_t retry_at;
    uint64_t next_gate_at;
    uint64_t next_status_at;
    uint32_t dispatch_value;
    uint32_t stop_op;
    uint32_t stop_inflight;
    uint32_t stop_attempts;
    uint32_t persist_on_stop;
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
    out->menu_allowed = read_u32(p + 0u);
    out->sdr_heif = read_u32(p + 4u);
    out->raw_uncropped = read_u32(p + 8u);
    out->image_area = read_u32(p + 12u);
    out->ordinary_mode = read_u32(p + 16u);
    out->routeb_active = read_u32(p + 20u);
    out->sdr_route_ready = read_u32(p + 24u);
    out->reserved = read_u32(p + 28u);
}

static pt_state policy_state(const PhotoStatus *status)
{
    pt_state state = {0};
    state.feature_allowed = status->menu_allowed ? 1 : 0;
    state.sdr_wired = status->menu_allowed ? 1 : 0;
    state.preimage_ok = status->menu_allowed ? 1 : 0;
    state.routeb_preimage_ok = status->routeb_active ? 1 : 0;
    state.ordinary_release = status->ordinary_mode ? 1 : 0;
    state.tone_mode = status->sdr_route_ready ? PT_TONE_MODE_SDR
                                              : PT_TONE_MODE_HLG;
    state.current_stock_area = status->image_area;
    state.stored_stock_area = status->image_area;
    state.active_stock_area = status->image_area;
    state.sdr_heif = status->sdr_heif;
    state.raw_uncropped = status->raw_uncropped;
    state.selected_custom = status->routeb_active
                                ? (uint32_t)PT_IMAGE_AREA_239
                                : (uint32_t)PT_IMAGE_AREA_FX;
    return state;
}

static int status_policy_ok(const PhotoStatus *status)
{
    uint32_t normalized = 0u;
    pt_state state = {0};
    if (status->menu_allowed > 1u || status->sdr_heif > 1u ||
        status->raw_uncropped > 1u || status->ordinary_mode > 1u ||
        status->routeb_active > 1u || status->sdr_route_ready > 1u ||
        status->reserved != 0u)
        return 0;
    if (!pt_stock_area_valid(status->image_area))
        return 0;
    if (status->sdr_route_ready &&
        (!status->menu_allowed || !status->sdr_heif ||
         !status->ordinary_mode || status->raw_uncropped))
        return 0;
    state = policy_state(status);
    if (!pt_sync_image_area(&state, status->image_area, &normalized) ||
        normalized != status->image_area)
        return 0;
    return pt_effective_image_area(&state) == status->image_area;
}

static uint32_t photo_menu_value(const PhotoStatus *status)
{
    pt_state state = policy_state(status);
    return pt_protocol_menu_value(pt_effective_image_area(&state),
                                  pt_sdr_heif_selected(&state),
                                  pt_raw_uncropped_active(&state),
                                  pt_routeb_active(&state));
}

static int policy_self_check(void)
{
    pt_rect roi;
    pt_rect stock_af;
    pt_routeb_af_box af_box;
    pt_routeb_view view;
    pt_state state = {0};
    int32_t corners_in[4] = {100, 100, 500, 500};
    int32_t corners_out[4] = {0, 0, 0, 0};

    if (!pt_stock_area_valid((uint32_t)PT_IMAGE_AREA_FX) ||
        !pt_stock_area_valid((uint32_t)PT_IMAGE_AREA_11) ||
        !pt_retired_area((uint32_t)PT_IMAGE_AREA_239) ||
        !pt_wide_area((uint32_t)PT_IMAGE_AREA_6524) ||
        pt_normalize_image_area((uint32_t)PT_IMAGE_AREA_239,
                                (uint32_t)PT_IMAGE_AREA_FX) !=
            (uint32_t)PT_IMAGE_AREA_FX)
        return 0;
    if (!pt_rect_fit(PT_FX_WIDTH, PT_FX_HEIGHT, PT_RATIO_239_NUM,
                     PT_RATIO_239_DEN, PT_ROI_ALIGN, &roi) ||
        roi.x != 0u || roi.y != 752u || roi.w != PT_FX_WIDTH ||
        roi.h != 2528u)
        return 0;
    if (!pt_roi_area((uint32_t)PT_ROI_AREA_6524, PT_FX_WIDTH,
                     PT_FX_HEIGHT, &roi) ||
        roi.x != 0u || roi.y != 900u || roi.w != PT_FX_WIDTH ||
        roi.h != 2232u)
        return 0;

    state.feature_allowed = 1;
    state.sdr_wired = 1;
    state.preimage_ok = 1;
    state.routeb_preimage_ok = 1;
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
    state.raw_uncropped = 1u;
    if (pt_sdr_route_ready(&state))
        return 0;
    state.raw_uncropped = 0u;
    state.sdr_heif = 0u;
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_239;
    if (!pt_routeb_selectable(&state) ||
        pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_6524) !=
            PT_OK ||
        pt_display_area(&state) != (uint32_t)PT_IMAGE_AREA_239)
        return 0;
    if (!pt_routeb_liveview(&state, 1600u, 1066u, &view) ||
        view.width != 1600u || view.height != 668u ||
        view.stride != 1600u)
        return 0;
    if (!pt_routeb_af_map(&state, corners_in, corners_out) ||
        corners_out[0] != 100 || corners_out[1] != 0 ||
        corners_out[2] != 500 || corners_out[3] != 0)
        return 0;
    stock_af.x = 4000u;
    stock_af.y = 1000u;
    stock_af.w = 200u;
    stock_af.h = 200u;
    if (!pt_routeb_af(&state, &stock_af, 4100u, 1100u, 50u, &af_box) ||
        af_box.w == 0u || af_box.h == 0u)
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

static int submit_register(const FxServiceModule *api)
{
    return stage_wait(api,
        fx_sdk_z63_menu_register(&photo.client, api, photo.menu_binding,
                                 PT_CATALOG_FEATURE_ID),
        PT_PH_REGISTER_REPLY);
}

static int submit_show(const FxServiceModule *api, uint32_t visible)
{
    return stage_wait(api,
        fx_sdk_z63_menu_show(&photo.client, api, photo.menu_binding,
                             photo.menu_handle, visible),
        PT_PH_SHOW_REPLY);
}

static int submit_dispatch(const FxServiceModule *api, uint32_t value)
{
    photo.dispatch_value = value;
    return stage_wait(api,
        fx_sdk_z63_menu_dispatch(&photo.client, api, photo.menu_binding,
                                 photo.menu_handle, FX_INPUT_CHANGE, value),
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
    photo.status_valid = 0u;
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
        if (policy_result != PT_OK) {
            drop_pending(api);
            return 0;
        }
        photo.apply_attempts++;
        result = fx_sdk_z63_photo_tools_select_sdr(
            &photo.client, api, photo.tools_binding,
            heif ? FX_Z63_PHOTO_TOOLS_SDR_HEIF
                 : FX_Z63_PHOTO_TOOLS_SDR_JPEG);
        return stage_wait(api, result, PT_PH_APPLY_REPLY);
    }

    if (action == PT_ACTION_AREA_FX || action == PT_ACTION_AREA_DX ||
        action == PT_ACTION_AREA_16_9 || action == PT_ACTION_AREA_1_1) {
        uint32_t area = action == PT_ACTION_AREA_FX
                            ? FX_Z63_PHOTO_TOOLS_AREA_FX
                        : action == PT_ACTION_AREA_DX
                            ? FX_Z63_PHOTO_TOOLS_AREA_DX
                        : action == PT_ACTION_AREA_16_9
                            ? FX_Z63_PHOTO_TOOLS_AREA_16_9
                            : FX_Z63_PHOTO_TOOLS_AREA_1_1;
        policy_result = pt_select_area_result(&state, area);
        if (policy_result != PT_OK) {
            drop_pending(api);
            return 0;
        }
        photo.apply_attempts++;
        result = fx_sdk_z63_photo_tools_select_area(
            &photo.client, api, photo.tools_binding, area);
        return stage_wait(api, result, PT_PH_APPLY_REPLY);
    }

    if (action == PT_ACTION_RAW_TOGGLE) {
        policy_result = pt_toggle_raw_result(&state);
        if (policy_result != PT_OK) {
            drop_pending(api);
            return 0;
        }
        photo.apply_attempts++;
        result = fx_sdk_z63_photo_tools_toggle_raw(
            &photo.client, api, photo.tools_binding);
        return stage_wait(api, result, PT_PH_APPLY_REPLY);
    }

    if (action == PT_ACTION_RESTORE) {
        photo.pending_action = 0u;
        return submit_restore(api);
    }

    if (action == PT_ACTION_WIDE_239 || action == PT_ACTION_WIDE_6524) {
        uint32_t area = action == PT_ACTION_WIDE_239
                            ? (uint32_t)PT_IMAGE_AREA_239
                            : (uint32_t)PT_IMAGE_AREA_6524;
        /* z63.photo.tools v1 has no Route B selection operation. Evaluate the
         * policy and stay stock rather than writing a retired stock value. */
        (void)pt_routeb_select_result(&state, area);
        drop_pending(api);
        return 0;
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
            if (!photo.status_valid)
                photo.next_status_at = api->time_ms;
        } else {
            if (photo.gate_on ||
                (photo.menu_synced && photo.seen_menu_value != 0u))
                photo.stock_menu_pending = 1u;
            photo.gate_on = 0u;
            photo.pending_action = 0u;
            photo.status_valid = 0u;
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
        photo.status = decoded;
        photo.status_valid = 1u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        photo.next_status_at = later(api, PT_STATUS_MS);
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

static int finish_apply(const FxServiceModule *api,
                        const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        photo.pending_action = 0u;
        photo.apply_attempts = 0u;
        photo.dirty = 1u;
        photo.status_valid = 0u;
        photo.next_gate_at = later(api, PT_POLL_MS);
        photo.next_status_at = api->time_ms;
        return 0;
    }
    if (result == FX_BUSY &&
        photo.apply_attempts < PT_APPLY_RETRIES) {
        schedule_retry(api, PT_BUSY_RETRY_MS);
        return 0;
    }
    photo.pending_action = 0u;
    photo.apply_attempts = 0u;
    photo.status_valid = 0u;
    photo.next_status_at = api->time_ms;
    schedule_retry(api, waitable_result(result) ? PT_RETRY_MS
                                                : PT_BUSY_RETRY_MS);
    return 0;
}

static int finish_restore(const FxServiceModule *api,
                          const FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (result == FX_OK) {
        photo.dirty = 0u;
        photo.need_restore = 0u;
        photo.restore_attempts = 0u;
        photo.pending_action = 0u;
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
        photo.turn_off = 0u;
        photo.disable_attempts = 0u;
        photo.pending_action = 0u;
        photo.status_valid = 0u;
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

static int finish_normal_reply(const FxServiceModule *api,
                               const FxServiceReply *reply)
{
    uint32_t phase = photo.phase;
    FxResult result = (FxResult)reply->result;
    photo.phase = PT_PH_ACTIVE;
    photo.retry_at = 0u;

    switch (phase) {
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
    case PT_PH_RESTORE_REPLY:
        return finish_restore(api, reply);
    case PT_PH_DISPATCH_REPLY:
        return finish_dispatch(api, reply);
    case PT_PH_GATE_OFF_REPLY:
        return finish_gate_off(api, reply);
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

    if (photo.menu_handle) {
        uint32_t value = photo_menu_value(&photo.status);
        if (photo.stock_menu_pending && !photo.gate_on)
            value = 0u;
        if (!photo.menu_synced || value != photo.seen_menu_value)
            return submit_dispatch(api, value);
    }

    if (api->time_ms >= photo.next_gate_at)
        return submit_gate_get(api);
    if (api->time_ms >= photo.next_status_at)
        return submit_status(api);
    return 0;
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
    photo.stop_op = PT_ST_OP_GATE_SET;
    photo.stop_inflight = 0u;
    photo.stop_attempts = 0u;
    photo.persist_on_stop = 0u;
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
    case PT_ST_OP_GATE_SET:
        photo.gate_on = 0u;
        photo.persist_on_stop = (reply && reply->result == FX_OK &&
                                 photo.ready && photo.gate_binding) ? 1u : 0u;
        photo.stop_op = PT_ST_OP_PERSIST;
        break;
    case PT_ST_OP_PERSIST:
        photo.stop_op = PT_ST_OP_RESTORE;
        break;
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
        case PT_ST_OP_GATE_SET:
            if (!photo.ready || !photo.gate_on ||
                !photo.gate_binding) {
                photo.stop_op = PT_ST_OP_PERSIST;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_gate_set(
                &photo.client, api, photo.gate_binding,
                PT_CATALOG_FEATURE_ID, 0u);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_GATE_SET;
                return 0;
            }
            photo.gate_on = 0u;
            photo.persist_on_stop = 0u;
            photo.stop_op = PT_ST_OP_PERSIST;
            continue;
        case PT_ST_OP_PERSIST:
            if (!photo.persist_on_stop || !photo.ready ||
                !photo.gate_binding) {
                photo.stop_op = PT_ST_OP_RESTORE;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_gate_persist(
                &photo.client, api, photo.gate_binding);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_PERSIST;
                return 0;
            }
            photo.stop_op = PT_ST_OP_RESTORE;
            continue;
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
                photo.stop_op = PT_ST_OP_UNREGISTER;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_menu_show(
                &photo.client, api, photo.menu_binding,
                photo.menu_handle, 0u);
            if (result == FX_OK) {
                photo.stop_inflight = PT_ST_OP_HIDE;
                return 0;
            }
            photo.menu_visible = 0u;
            photo.stop_op = PT_ST_OP_UNREGISTER;
            continue;
        case PT_ST_OP_UNREGISTER:
            if (!photo.menu_binding || !photo.menu_handle) {
                photo.stop_op = PT_ST_OP_CLOSE_TOOLS;
                continue;
            }
            photo.stop_attempts++;
            result = fx_sdk_z63_menu_unregister(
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
                photo.stop_op = PT_ST_OP_DONE;
                continue;
            }
            if (submit_close(api, photo.gate_binding,
                             PT_ST_OP_CLOSE_GATE))
                return 0;
            photo.gate_binding = 0u;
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
    case PT_PH_APPLY_REPLY:
        photo.pending_action = 0u;
        photo.dirty = 1u;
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
        photo.stop_op = PT_ST_OP_GATE_SET;
    }
    if (api->event == FX_EVENT_STOP)
        start_stop();
    else if (api->event == FX_EVENT_ACTION &&
             api->event_value >= PT_ACTION_SDR_JPEG &&
             api->event_value <= PT_ACTION_WIDE_6524 &&
             !photo.stopping) {
        photo.pending_action = api->event_value;
        photo.apply_attempts = 0u;
        photo.status_valid = 0u;
        photo.next_gate_at = api->time_ms;
    }
    if (photo.stopped)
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
        return finish_normal_reply(api, &reply);
    }
    if (photo.stopping)
        return stop_step(api);
    return normal_step(api);
}
