/*
 * photo_enhance runtime adapter.
 *
 * Policy stays in photo_enhance_policy.c. This file only binds the Port's
 * camera.photo.enhance / z63.gate / z63.menu services and never performs
 * direct card I/O, firmware access, or feature-gate writes.
 */

#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "photo_enhance_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

#define PE_FEATURE_ID 26u
#define PE_RETRY_TICKS 8u
#define PE_POLL_TICKS 6u
#define PE_BUSY_TICKS 2u
#define PE_STOP_ATTEMPTS 4u

_Static_assert(FX_Z63_PHOTO_ENHANCE_VERSION == 1u,
               "photo enhance service ABI");
_Static_assert(FX_Z63_PHOTO_ENHANCE_STATUS == 0u &&
                   FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER == 1u &&
                   FX_Z63_PHOTO_ENHANCE_SELECT_DARK_CURRENT == 2u &&
                   FX_Z63_PHOTO_ENHANCE_RESTORE == 3u,
               "photo enhance operation ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "photo enhance gate ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "photo enhance menu ABI");
_Static_assert(PE_FLICKER_SMOOTH_COUNT ==
                   FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH + 1u,
               "flicker level ABI");
_Static_assert(PE_DARK_CURRENT_COUNT ==
                   FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED + 1u,
               "dark-current level ABI");

enum {
    PE_ACTION_FLICKER_OFF = 0u,
    PE_ACTION_FLICKER_LOW = 1u,
    PE_ACTION_FLICKER_HIGH = 2u,
    PE_ACTION_DARK_STOCK = 3u,
    PE_ACTION_DARK_EXTENDED = 4u,
};

typedef enum {
    PE_OP_NONE = 0,
    PE_OP_OPEN_GATE,
    PE_OP_OPEN_MENU,
    PE_OP_OPEN_PHOTO,
    PE_OP_GATE_GET,
    PE_OP_MENU_REGISTER,
    PE_OP_MENU_SHOW,
    PE_OP_MENU_DISPATCH,
    PE_OP_MENU_UNREGISTER,
    PE_OP_STATUS,
    PE_OP_SELECT_FLICKER,
    PE_OP_SELECT_DARK,
    PE_OP_RESTORE,
    PE_OP_CLOSE_PHOTO,
    PE_OP_CLOSE_MENU,
    PE_OP_CLOSE_GATE,
} pe_op;

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t session_ready;
    uint32_t policy_checked;

    uint32_t op;
    uint32_t wait_ticks;
    uint32_t gate_poll_ticks;
    uint32_t status_poll_ticks;

    uint64_t gate_binding;
    uint64_t menu_binding;
    uint64_t photo_binding;
    uint32_t menu_handle;
    uint32_t menu_visible;
    uint32_t menu_show_want;
    uint32_t menu_register_failed;

    uint32_t gate_on;
    uint32_t status_valid;
    uint32_t flicker;
    uint32_t dark_current;
    uint32_t menu_allowed;
    uint32_t restore_needed;
    uint32_t last_flicker;
    uint32_t last_dark_current;
    uint32_t dispatched;
    uint32_t after_restore_close;
    uint32_t close_photo_pending;

    uint32_t action_pending;
    uint32_t action_dark;
    uint32_t action_level;

    uint32_t stopping;
    uint32_t stopped;
    uint32_t stop_phase;
    uint32_t stop_attempts;
} pe_runtime;

static pe_runtime rt;

static uint32_t read_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static uint32_t retry_for(uint32_t result)
{
    if (result == (uint32_t)FX_BUSY) return PE_BUSY_TICKS;
    return PE_RETRY_TICKS;
}

static void reset_runtime(void)
{
    memset(&rt, 0, sizeof(rt));
}

/* Keep the extracted decisions linked and reject an inconsistent policy
 * build before any service request is made. */
static int policy_self_check(void)
{
    pe_color_state color = {0u, 0u, 0u};
    pe_color_normalize(0u, 0u, 0u, &color);
    if (color.picture_control != 0u || color.wb_mode != 0u ||
        color.wb_variant != 0u)
        return 0;
    if (pe_color_advance(PE_COLOR_NEXT_PC, &color) != PE_COLOR_ACTION_OK ||
        color.picture_control != 1u)
        return 0;
    if (!pe_color_request_valid(PE_COLOR_READ, 0u, 0u) ||
        !pe_color_write_allowed(0u, 0u))
        return 0;

    pe_crop_dims_t dims;
    if (!pe_crop_dims(PE_PHOTO_AREA_FX, PE_PHOTO_FULL_WIDTH,
                      PE_PHOTO_FULL_HEIGHT, &dims) ||
        dims.width != PE_PHOTO_FULL_WIDTH ||
        dims.height != PE_PHOTO_FULL_HEIGHT)
        return 0;
    pe_crop_rect_t full_rect;
    pe_crop_rect_t crop_rect;
    if (!pe_crop_rect(PE_PHOTO_AREA_FX, &full_rect) ||
        !pe_crop_rect(PE_PHOTO_AREA_239, &crop_rect) ||
        crop_rect.height == 0u)
        return 0;
    uint32_t aspect = PE_UNKNOWN;
    if (!pe_crop_xmp_aspect(PE_PHOTO_AREA_239, &aspect) ||
        aspect != PE_XMP_ASPECT_239_100)
        return 0;
    pe_crop_view_t crop_view;
    if (!pe_crop_view(PE_PHOTO_AREA_239, 1024u, 682u, &crop_view) ||
        crop_view.shown_width == 0u)
        return 0;
    uint16_t sensor_y = 0u;
    uint16_t sensor_height = 0u;
    if (!pe_crop_view_to_sensor_y(&crop_view,
                                  (uint16_t)crop_view.offset_y, &sensor_y) ||
        !pe_crop_view_height_to_sensor(
            &crop_view, (uint16_t)crop_view.shown_height, &sensor_height) ||
        sensor_height == 0u)
        return 0;

    if (!pe_raw_selectable(1, 1, 0))
        return 0;
    pe_crop_rect_t nef;
    pe_crop_rect_t compressed;
    if (!pe_raw_frames(1, 1, 0, PE_PHOTO_AREA_DX, &nef, &compressed) ||
        !pe_raw_xmp_aspect(1, 1, 0, PE_PHOTO_AREA_239, &aspect))
        return 0;

    pe_roi_rect roi = {0u, 752u, PE_PHOTO_FULL_WIDTH, 2528u};
    if (!pe_roi_in_bounds(PE_PHOTO_FULL_WIDTH, PE_PHOTO_FULL_HEIGHT, &roi) ||
        !pe_roi_aligned(&roi, PE_ROI_ALIGN) ||
        !pe_roi_ratio_ok(&roi, PE_ROI_RATIO_239_NUM, PE_ROI_RATIO_239_DEN,
                         PE_ROI_ALIGN) ||
        !pe_roi_valid(PE_PHOTO_FULL_WIDTH, PE_PHOTO_FULL_HEIGHT, &roi,
                      PE_ROI_RATIO_239_NUM, PE_ROI_RATIO_239_DEN,
                      PE_ROI_ALIGN))
        return 0;
    pe_roi_rect fit;
    if (!pe_roi_fit(PE_PHOTO_FULL_WIDTH, PE_PHOTO_FULL_HEIGHT,
                    PE_ROI_RATIO_239_NUM, PE_ROI_RATIO_239_DEN, 8u, &fit) ||
        !pe_roi_area(PE_ROI_AREA_239, PE_PHOTO_FULL_WIDTH,
                     PE_PHOTO_FULL_HEIGHT, &fit))
        return 0;
    pe_roi_rect small = {2u, 2u, 6u, 4u};
    pe_roi_plane plane = {8u, 8u, 1u, 1u, 1u, 8u, 0u, 64u};
    pe_roi_span span;
    uint8_t src[32];
    uint8_t dst[32];
    memset(src, 0x5a, sizeof(src));
    memset(dst, 0u, sizeof(dst));
    if (!pe_roi_plane_span(&small, &plane, &span) ||
        !pe_roi_copy_plane(&small, &plane, src, dst, 8u, sizeof(dst)))
        return 0;
    pe_roi_rect view_rect = {0u, 0u, 1024u, 682u};
    uint32_t sx = 0u;
    uint32_t sy = 0u;
    uint32_t view_x = 0u;
    uint32_t view_y = 0u;
    if (!pe_roi_rect_contains(&roi, 0u, 752u) ||
        !pe_roi_view_to_source(&roi, &view_rect, 0u, 0u, &sx, &sy) ||
        !pe_roi_source_to_view(&roi, &view_rect, sx, sy, &view_x, &view_y))
        return 0;
    pe_roi_rect stock_af = {0u, 0u, PE_PHOTO_FULL_WIDTH,
                            PE_PHOTO_FULL_HEIGHT};
    pe_roi_rect inner;
    pe_roi_rect box;
    if (!pe_roi_af_inner(&roi, &stock_af, 64u, &inner) ||
        !pe_roi_af_box(&roi, &stock_af, 1024u, 1024u, 64u, &box) ||
        view_x >= view_rect.w || view_y >= view_rect.h)
        return 0;

    uint8_t cfg[PE_ENHANCE_CFG_BYTES];
    if (pe_enhance_cfg_encode(cfg, sizeof(cfg), PE_FLICKER_SMOOTH_HIGH,
                              PE_DARK_CURRENT_EXTENDED) != PE_OK)
        return 0;
    uint32_t flicker = PE_UNKNOWN;
    uint32_t dark = PE_UNKNOWN;
    if (!pe_enhance_cfg_decode(cfg, sizeof(cfg), &flicker, &dark) ||
        flicker != PE_FLICKER_SMOOTH_HIGH ||
        dark != PE_DARK_CURRENT_EXTENDED)
        return 0;
    if (pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_HIGH, 300u, 5u) != 43u ||
        pe_enhance_dark_threshold(0u, 0u, 20u) != 72u)
        return 0;
    if (!pe_enhance_runtime_allowed(1, 1) ||
        !pe_enhance_menu_allowed(1, 1, 0) ||
        !pe_enhance_select_allowed(1, 1, 1, 0, 1, 0, 2u) ||
        pe_enhance_flicker_stock_value(PE_FLICKER_SMOOTH_LOW) != 1u ||
        !pe_enhance_selected(PE_FLICKER_SMOOTH_HIGH,
                             PE_DARK_CURRENT_STOCK))
        return 0;
    pe_exposure_state exposure = {0u, 0u, 0u, 0u};
    if (pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &exposure, 100u) != 100u ||
        pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &exposure, 200u) != 101u ||
        pe_lenr_should_run(1, 1, 0u, PE_DARK_CURRENT_EXTENDED, 400u) != 1u)
        return 0;

    uint8_t record[16];
    memset(record, 0, sizeof(record));
    if (pe_nef_write_crop45(record, &full_rect) != PE_OK ||
        pe_nef_write_info0b(record, &crop_rect) != PE_OK ||
        !pe_nef_rect_full_frame(&full_rect) ||
        !pe_nef_patch_rect(1, 1, 0, PE_PHOTO_AREA_DX, &nef) ||
        pe_nef_xpacket_begin() == NULL || pe_nef_xpacket_end() == NULL ||
        pe_nef_xpacket_measure(16u) <= 16u)
        return 0;
    return 1;
}

static void finish_stop_reply(const FxServiceReply *reply)
{
    uint32_t done = rt.op;
    rt.op = (uint32_t)PE_OP_NONE;
    if (done == (uint32_t)PE_OP_OPEN_GATE && open_reply_ok(reply))
        rt.gate_binding = reply->value[0];
    else if (done == (uint32_t)PE_OP_OPEN_MENU && open_reply_ok(reply))
        rt.menu_binding = reply->value[0];
    else if (done == (uint32_t)PE_OP_OPEN_PHOTO && open_reply_ok(reply))
        rt.photo_binding = reply->value[0];
    else if (done == (uint32_t)PE_OP_MENU_REGISTER &&
             reply->result == (uint32_t)FX_OK &&
             reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
        rt.menu_handle = (uint32_t)reply->value[0];
        rt.menu_visible = 0u;
    } else if (done == (uint32_t)PE_OP_MENU_SHOW) {
        rt.menu_visible = reply->result == (uint32_t)FX_OK ?
                              rt.menu_show_want : 0u;
    } else if (done == (uint32_t)PE_OP_MENU_UNREGISTER) {
        rt.menu_handle = 0u;
        rt.menu_visible = 0u;
    } else if (done == (uint32_t)PE_OP_RESTORE) {
        if (reply->result == (uint32_t)FX_BUSY &&
            rt.stop_attempts < PE_STOP_ATTEMPTS)
            return;
        rt.restore_needed = 0u;
        rt.stop_phase = 1u;
    } else if (done == (uint32_t)PE_OP_CLOSE_PHOTO) {
        rt.photo_binding = 0u;
        rt.stop_phase = 2u;
    } else if (done == (uint32_t)PE_OP_CLOSE_MENU) {
        rt.menu_binding = 0u;
        rt.stop_phase = 5u;
    } else if (done == (uint32_t)PE_OP_CLOSE_GATE) {
        rt.gate_binding = 0u;
        rt.stop_phase = 6u;
    }
}

static int submit_close(const FxServiceModule *api, uint64_t binding,
                        pe_op op)
{
    FxResult result = fx_sdk_platform(&rt.client, api, FX_BIND_CLOSE,
                                      binding, 0u, 0u, NULL, 0u);
    if (result != FX_OK) {
        rt.wait_ticks = retry_for((uint32_t)result);
        return 0;
    }
    rt.op = (uint32_t)op;
    return 1;
}

static int submit_stop_close(const FxServiceModule *api, uint64_t binding,
                             pe_op op, uint32_t next_phase)
{
    FxResult result = fx_sdk_platform(&rt.client, api, FX_BIND_CLOSE,
                                      binding, 0u, 0u, NULL, 0u);
    if (result == FX_OK) {
        rt.op = (uint32_t)op;
    } else {
        if (binding == rt.photo_binding) rt.photo_binding = 0u;
        else if (binding == rt.menu_binding) rt.menu_binding = 0u;
        else if (binding == rt.gate_binding) rt.gate_binding = 0u;
        rt.stop_phase = next_phase;
        rt.wait_ticks = retry_for((uint32_t)result);
    }
    return 0;
}

static int stop_step(const FxServiceModule *api)
{
    if (rt.stopped) return 0;
    if (rt.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&rt.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            rt.client.pending = 0u;
            rt.op = (uint32_t)PE_OP_NONE;
            return 0;
        }
        finish_stop_reply(&reply);
        return 0;
    }
    if (rt.wait_ticks) {
        --rt.wait_ticks;
        return 0;
    }
    switch ((pe_op)rt.stop_phase) {
    case PE_OP_NONE:
        if (!rt.photo_binding) {
            rt.stop_phase = 1u;
            return 0;
        }
        if (rt.stop_attempts < PE_STOP_ATTEMPTS) {
            ++rt.stop_attempts;
            FxResult result = fx_sdk_z63_photo_enhance_restore(
                &rt.client, api, rt.photo_binding);
            if (result == FX_OK) rt.op = (uint32_t)PE_OP_RESTORE;
            else rt.wait_ticks = retry_for((uint32_t)result);
        } else {
            rt.stop_phase = 1u;
        }
        return 0;
    case 1u:
        if (rt.photo_binding)
            return submit_stop_close(api, rt.photo_binding,
                                     PE_OP_CLOSE_PHOTO, 2u);
        rt.stop_phase = 2u;
        return 0;
    case 2u:
        if (!rt.menu_handle) {
            rt.stop_phase = 3u;
            return 0;
        }
        if (rt.menu_visible) {
            rt.menu_show_want = 0u;
            FxResult result = fx_sdk_z63_menu_show(
                &rt.client, api, rt.menu_binding, rt.menu_handle, 0u);
            if (result == FX_OK) rt.op = (uint32_t)PE_OP_MENU_SHOW;
            else {
                rt.menu_visible = 0u;
                rt.wait_ticks = retry_for((uint32_t)result);
            }
            return 0;
        }
        rt.stop_phase = 3u;
        return 0;
    case 3u:
        if (!rt.menu_handle) {
            rt.stop_phase = 4u;
            return 0;
        }
        {
            FxResult result = fx_sdk_z63_menu_unregister(
                &rt.client, api, rt.menu_binding, rt.menu_handle);
            if (result == FX_OK) rt.op = (uint32_t)PE_OP_MENU_UNREGISTER;
            else {
                rt.menu_handle = 0u;
                rt.menu_visible = 0u;
                rt.stop_phase = 4u;
                rt.wait_ticks = retry_for((uint32_t)result);
            }
        }
        return 0;
    case 4u:
        if (rt.menu_binding)
            return submit_stop_close(api, rt.menu_binding,
                                     PE_OP_CLOSE_MENU, 5u);
        rt.stop_phase = 5u;
        return 0;
    case 5u:
        if (rt.gate_binding)
            return submit_stop_close(api, rt.gate_binding,
                                     PE_OP_CLOSE_GATE, 6u);
        rt.stop_phase = 6u;
        return 0;
    default:
        rt.menu_handle = 0u;
        rt.menu_visible = 0u;
        rt.menu_binding = 0u;
        rt.photo_binding = 0u;
        rt.gate_binding = 0u;
        rt.op = (uint32_t)PE_OP_NONE;
        rt.stopped = 1u;
        return 0;
    }
}

static int queue(pe_op op, FxResult result)
{
    if (result != FX_OK) {
        rt.wait_ticks = retry_for((uint32_t)result);
        return 0;
    }
    rt.op = (uint32_t)op;
    return 1;
}

static void submit_restore_after_disable(const FxServiceModule *api)
{
    rt.restore_needed = 0u;
    rt.after_restore_close = 0u;
    if (!rt.photo_binding) return;
    FxResult result = fx_sdk_z63_photo_enhance_restore(
        &rt.client, api, rt.photo_binding);
    if (result != FX_OK)
        rt.wait_ticks = retry_for((uint32_t)result);
    else
        rt.op = (uint32_t)PE_OP_RESTORE;
}

static void finish_running_reply(const FxServiceModule *api,
                                 const FxServiceReply *reply)
{
    pe_op done = (pe_op)rt.op;
    rt.op = (uint32_t)PE_OP_NONE;
    switch (done) {
    case PE_OP_OPEN_GATE:
        if (open_reply_ok(reply)) {
            rt.gate_binding = reply->value[0];
            rt.gate_poll_ticks = 0u;
            rt.wait_ticks = 0u;
        } else {
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_OPEN_MENU:
        if (open_reply_ok(reply)) {
            rt.menu_binding = reply->value[0];
            rt.wait_ticks = 0u;
        } else {
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_OPEN_PHOTO:
        if (open_reply_ok(reply)) {
            rt.photo_binding = reply->value[0];
            rt.status_valid = 0u;
            rt.status_poll_ticks = 0u;
            rt.wait_ticks = 0u;
        } else {
            rt.wait_ticks = retry_for(reply->result);
            rt.gate_poll_ticks = 0u;
        }
        break;
    case PE_OP_GATE_GET:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 1u) {
            uint32_t was_on = rt.gate_on;
            rt.gate_on = (uint32_t)reply->value[0];
            rt.gate_poll_ticks = PE_POLL_TICKS;
            if (!rt.gate_on) {
                rt.status_valid = 0u;
                rt.action_pending = 0u;
                rt.menu_register_failed = 0u;
                if (was_on && rt.restore_needed)
                    submit_restore_after_disable(api);
                else if (rt.menu_handle)
                    (void)queue(PE_OP_MENU_UNREGISTER,
                                fx_sdk_z63_menu_unregister(
                                    &rt.client, api, rt.menu_binding,
                                    rt.menu_handle));
            } else {
                rt.status_valid = 0u;
                rt.status_poll_ticks = 0u;
            }
        } else {
            rt.gate_on = 0u;
            rt.status_valid = 0u;
            rt.action_pending = 0u;
            rt.wait_ticks = retry_for(reply->result);
            rt.gate_poll_ticks = PE_BUSY_TICKS;
        }
        break;
    case PE_OP_MENU_REGISTER:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
            rt.menu_handle = (uint32_t)reply->value[0];
            rt.menu_visible = 0u;
            rt.menu_register_failed = 0u;
            rt.wait_ticks = 0u;
        } else if (reply->result == (uint32_t)FX_STATE) {
            rt.menu_handle = 0u;
            rt.menu_visible = 0u;
            rt.menu_register_failed = 1u;
            rt.wait_ticks = PE_RETRY_TICKS;
        } else {
            rt.menu_handle = 0u;
            rt.menu_visible = 0u;
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_MENU_SHOW:
        if (reply->result == (uint32_t)FX_OK) {
            rt.menu_visible = rt.menu_show_want;
            rt.dispatched = 0u;
            rt.wait_ticks = 0u;
        } else {
            rt.menu_visible = 0u;
            if (reply->result == (uint32_t)FX_STALE ||
                reply->result == (uint32_t)FX_CAPABILITY) {
                rt.menu_handle = 0u;
                rt.wait_ticks = reply->result == (uint32_t)FX_STALE ?
                                    0u : PE_RETRY_TICKS;
            } else {
                rt.wait_ticks = retry_for(reply->result);
            }
        }
        break;
    case PE_OP_MENU_DISPATCH:
        if (reply->result == (uint32_t)FX_OK) {
            rt.last_flicker = rt.flicker;
            rt.last_dark_current = rt.dark_current;
            rt.dispatched = 1u;
            rt.wait_ticks = 0u;
        } else {
            if (reply->result == (uint32_t)FX_STALE ||
                reply->result == (uint32_t)FX_CAPABILITY) {
                rt.menu_handle = 0u;
                rt.menu_visible = 0u;
            }
            rt.dispatched = 0u;
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_MENU_UNREGISTER:
        rt.menu_handle = 0u;
        rt.menu_visible = 0u;
        rt.restore_needed = 0u;
        rt.dispatched = 0u;
        rt.wait_ticks = 0u;
        break;
    case PE_OP_STATUS:
        if (reply->result == (uint32_t)FX_OK &&
            reply->bytes == (uint32_t)sizeof(FxZ63PhotoEnhanceStatus)) {
            uint32_t allowed = read_u32(reply->data + 0u);
            uint32_t flicker = read_u32(reply->data + 4u);
            uint32_t dark = read_u32(reply->data + 8u);
            uint32_t reserved = read_u32(reply->data + 12u);
            if (allowed <= 1u && flicker < PE_FLICKER_SMOOTH_COUNT &&
                dark < PE_DARK_CURRENT_COUNT && reserved == 0u) {
                rt.menu_allowed = allowed;
                rt.flicker = flicker;
                rt.dark_current = dark;
                rt.status_valid = 1u;
                rt.restore_needed =
                    (uint32_t)pe_enhance_selected(flicker, dark);
                rt.status_poll_ticks = PE_POLL_TICKS;
                rt.gate_poll_ticks = PE_POLL_TICKS;
                rt.wait_ticks = 0u;
            } else {
                rt.status_valid = 0u;
                rt.restore_needed = 0u;
                rt.wait_ticks = PE_RETRY_TICKS;
                if (rt.photo_binding) {
                    rt.after_restore_close = 1u;
                    if (!queue(PE_OP_RESTORE,
                               fx_sdk_z63_photo_enhance_restore(
                                   &rt.client, api, rt.photo_binding)))
                        rt.after_restore_close = 0u;
                }
            }
        } else if (reply->result == (uint32_t)FX_CAPABILITY ||
                   reply->result == (uint32_t)FX_INTERRUPTED) {
            rt.status_valid = 0u;
            rt.action_pending = 0u;
            rt.wait_ticks = retry_for(reply->result);
            rt.gate_poll_ticks = 0u;
        } else if (reply->result == (uint32_t)FX_BUSY) {
            rt.status_valid = 0u;
            rt.wait_ticks = PE_BUSY_TICKS;
        } else {
            rt.status_valid = 0u;
            rt.restore_needed = 0u;
            rt.wait_ticks = PE_RETRY_TICKS;
            if (rt.photo_binding) {
                rt.after_restore_close = 1u;
                if (!queue(PE_OP_RESTORE,
                           fx_sdk_z63_photo_enhance_restore(
                               &rt.client, api, rt.photo_binding)))
                    rt.after_restore_close = 0u;
            }
        }
        break;
    case PE_OP_SELECT_FLICKER:
    case PE_OP_SELECT_DARK:
        rt.status_valid = 0u;
        rt.status_poll_ticks = 0u;
        if (reply->result == (uint32_t)FX_OK) {
            rt.restore_needed = 1u;
            rt.wait_ticks = 0u;
        } else {
            if (reply->result == (uint32_t)FX_CAPABILITY ||
                reply->result == (uint32_t)FX_INTERRUPTED)
                rt.gate_poll_ticks = 0u;
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_RESTORE:
        if (rt.after_restore_close) {
            rt.after_restore_close = 0u;
            rt.close_photo_pending = 1u;
            rt.wait_ticks = reply->result == (uint32_t)FX_BUSY ?
                                PE_BUSY_TICKS : 0u;
        } else if (reply->result == (uint32_t)FX_OK) {
            rt.restore_needed = 0u;
            if (rt.menu_handle)
                (void)queue(PE_OP_MENU_UNREGISTER,
                            fx_sdk_z63_menu_unregister(
                                &rt.client, api, rt.menu_binding,
                                rt.menu_handle));
        } else {
            rt.restore_needed = 0u;
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_CLOSE_PHOTO:
        rt.photo_binding = 0u;
        rt.close_photo_pending = 0u;
        rt.status_valid = 0u;
        rt.wait_ticks = PE_RETRY_TICKS;
        break;
    default:
        break;
    }
}

static int submit_status(const FxServiceModule *api)
{
    return queue(PE_OP_STATUS,
                 fx_sdk_z63_photo_enhance_status(&rt.client, api,
                                                 rt.photo_binding));
}

static int submit_gate_get(const FxServiceModule *api)
{
    return queue(PE_OP_GATE_GET,
                 fx_sdk_z63_gate_get(&rt.client, api, rt.gate_binding,
                                     PE_FEATURE_ID));
}

static void handle_action(const FxServiceModule *api)
{
    if (api->event != FX_EVENT_ACTION ||
        api->event_value > PE_ACTION_DARK_EXTENDED ||
        !rt.gate_on || !rt.status_valid || !rt.menu_allowed ||
        !rt.menu_visible || !rt.menu_handle)
        return;
    if (api->event_value <= PE_ACTION_FLICKER_HIGH) {
        rt.action_dark = 0u;
        rt.action_level = api->event_value;
    } else {
        rt.action_dark = 1u;
        rt.action_level = api->event_value - PE_ACTION_DARK_STOCK;
    }
    rt.action_pending = 1u;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_STATE;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!rt.policy_checked) {
        if (!policy_self_check()) return (int)FX_INTEGRITY;
        rt.policy_checked = 1u;
    }
    if (!rt.session_ready || rt.owner != api->owner ||
        rt.generation != api->generation) {
        reset_runtime();
        rt.owner = api->owner;
        rt.generation = api->generation;
        rt.session_ready = 1u;
        rt.policy_checked = 1u;
    }
    if (api->event == FX_EVENT_STOP) {
        if (!rt.stopping) {
            rt.stopping = 1u;
            rt.stop_phase = 0u;
            rt.stop_attempts = 0u;
            rt.action_pending = 0u;
        }
        return stop_step(api);
    }
    if (rt.stopping) return stop_step(api);
    if (rt.stopped) return 0;

    if (api->event == FX_EVENT_ACTION) handle_action(api);
    if (rt.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&rt.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            rt.client.pending = 0u;
            rt.op = (uint32_t)PE_OP_NONE;
            return 0;
        }
        finish_running_reply(api, &reply);
        return 0;
    }
    if (rt.wait_ticks) {
        --rt.wait_ticks;
        return 0;
    }
    if (!rt.gate_binding) {
        (void)queue(PE_OP_OPEN_GATE,
                    fx_sdk_open(&rt.client, api, FX_Z63_GATE_BINDING,
                                FX_Z63_GATE_VERSION));
        return 0;
    }
    if (!rt.gate_on) {
        if (rt.menu_handle) {
            (void)queue(PE_OP_MENU_UNREGISTER,
                        fx_sdk_z63_menu_unregister(
                            &rt.client, api, rt.menu_binding,
                            rt.menu_handle));
            return 0;
        }
        if (rt.gate_poll_ticks) {
            --rt.gate_poll_ticks;
            return 0;
        }
        (void)submit_gate_get(api);
        return 0;
    }
    if (rt.close_photo_pending) {
        if (rt.photo_binding)
            (void)submit_close(api, rt.photo_binding, PE_OP_CLOSE_PHOTO);
        else {
            rt.close_photo_pending = 0u;
            rt.wait_ticks = PE_RETRY_TICKS;
        }
        return 0;
    }
    if (!rt.menu_binding) {
        (void)queue(PE_OP_OPEN_MENU,
                    fx_sdk_open(&rt.client, api, FX_Z63_MENU_BINDING,
                                FX_Z63_MENU_VERSION));
        return 0;
    }
    if (!rt.photo_binding) {
        (void)queue(PE_OP_OPEN_PHOTO,
                    fx_sdk_open(&rt.client, api, FX_Z63_PHOTO_ENHANCE_BINDING,
                                FX_Z63_PHOTO_ENHANCE_VERSION));
        return 0;
    }
    if (rt.gate_poll_ticks == 0u) {
        (void)submit_gate_get(api);
        return 0;
    }
    if (!rt.status_valid) {
        if (rt.status_poll_ticks) {
            --rt.status_poll_ticks;
            return 0;
        }
        (void)submit_status(api);
        return 0;
    }
    uint32_t want_visible = rt.menu_allowed ? 1u : 0u;
    if (!want_visible) rt.action_pending = 0u;
    if (want_visible && !rt.menu_handle) {
        if (rt.menu_register_failed) {
            if (rt.wait_ticks) {
                --rt.wait_ticks;
                return 0;
            }
            rt.menu_register_failed = 0u;
        }
        (void)queue(PE_OP_MENU_REGISTER,
                    fx_sdk_z63_menu_register(
                        &rt.client, api, rt.menu_binding, PE_FEATURE_ID));
        return 0;
    }
    if (rt.menu_handle && rt.menu_visible != want_visible) {
        rt.menu_show_want = want_visible;
        (void)queue(PE_OP_MENU_SHOW,
                    fx_sdk_z63_menu_show(
                        &rt.client, api, rt.menu_binding, rt.menu_handle,
                        want_visible));
        return 0;
    }
    if (want_visible && rt.menu_visible) {
        if (rt.action_pending) {
            rt.action_pending = 0u;
            if (rt.action_dark) {
                (void)queue(PE_OP_SELECT_DARK,
                            fx_sdk_z63_photo_enhance_select_dark_current(
                                &rt.client, api, rt.photo_binding,
                                rt.action_level));
            } else {
                (void)queue(PE_OP_SELECT_FLICKER,
                            fx_sdk_z63_photo_enhance_select_flicker(
                                &rt.client, api, rt.photo_binding,
                                rt.action_level));
            }
            return 0;
        }
        if (!rt.dispatched || rt.last_flicker != rt.flicker ||
            rt.last_dark_current != rt.dark_current) {
            const uint32_t packed = (rt.flicker & UINT32_C(0xffff)) |
                ((rt.dark_current & UINT32_C(0xffff)) << 16);
            (void)queue(PE_OP_MENU_DISPATCH,
                        fx_sdk_z63_menu_dispatch(
                            &rt.client, api, rt.menu_binding, rt.menu_handle,
                            FX_INPUT_CHANGE, packed));
            return 0;
        }
    }
    --rt.gate_poll_ticks;
    if (rt.status_poll_ticks) {
        --rt.status_poll_ticks;
    } else {
        (void)submit_status(api);
    }
    return 0;
}
