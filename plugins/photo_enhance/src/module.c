/*
 * photo_enhance runtime adapter.
 *
 * Port exposes only stock observation/writes, hook reporting, raw config I/O
 * and the two photo routes. This module owns selection, rollback, config
 * codec, menu state and retries; it never touches card or firmware directly.
 */

#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "photo_enhance_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "photoenh.gate",
    .gate_id = "photo_enhance",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 30,
    .title_zh = u"照片增强",
    .title_en = u"Photo enhance",
    .help_zh = u"优化延时曝光过渡与长曝降噪结束估算。",
    .help_en = u"Smooth timelapse & NR ETA.",
};

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

#define PE_FEATURE_ID 26u
#define PE_RETRY_TICKS 8u
#define PE_POLL_TICKS 6u
#define PE_BUSY_TICKS 2u
#define PE_ROW_POLL_MS 125u
#define PE_ROW_RETRY_TICKS 64u
#define PE_ROW_UNKNOWN UINT32_MAX

_Static_assert(FX_Z63_PHOTO_ENHANCE_VERSION == 2u,
               "photo enhance primitive ABI");
_Static_assert(FX_Z63_PHOTO_ENHANCE_STATUS == 0u &&
                   FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING == 1u &&
                   FX_Z63_PHOTO_ENHANCE_REPORT == 2u &&
                   FX_Z63_PHOTO_ENHANCE_CLEAR == 3u &&
                   FX_Z63_PHOTO_ENHANCE_CONFIG_READ == 4u &&
                   FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE == 5u,
               "photo enhance operation ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "photo enhance gate ABI");
_Static_assert(FX_Z63_MENU2_VERSION == 2u, "photo enhance menu v2 ABI");

static void pe_m2_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static void pe_m2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

enum { PE_ROW_SMOOTH = 0u, PE_ROW_DARK = 1u, PE_ROW_COUNT = 2u };

/* The two level rows. They are shown only while the switch is on. */
static const struct {
    const char *id;
    uint32_t place;
    int32_t order;
    uint32_t options;
    const uint16_t *title_zh, *title_en, *help_zh, *help_en;
    const uint16_t *option[3];
} k_rows[PE_ROW_COUNT] = {
    {"photoenh.smooth", FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x0B0u), 31, PE_FLICKER_SMOOTH_COUNT, u"延时曝光平滑", u"Smooth exposure",
     u"延时视频相邻画面的曝光变化更平缓", u"Smoother time-lapse exposure",
     {u"关", u"低", u"高"}},
    {"photoenh.dark", FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x09Fu), 32, PE_DARK_CURRENT_COUNT, u"长曝结束时间", u"Long-exp. end",
     u"间隔拍摄的预计结束时间计入长曝降噪", u"Count NR in the end time",
     {u"默认", u"延长", NULL}},
};

static void pe_m2_options(uint16_t out[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16],
                          uint32_t row) {
    for (uint32_t i = 0u; i < k_rows[row].options; ++i)
        pe_m2_copy_u16(out[i], FX_Z63_MENU2_OPTION_UTF16, k_rows[row].option[i]);
}

static FxResult pe_m2_register(FxSdkClient *c, const FxServiceModule *api, uint64_t b,
                               uint32_t which, uint32_t value, uint32_t enabled) {
    (void)enabled;
    FxZ63Menu3Insert ins = {0};
    ins.size = (uint32_t)sizeof(ins);
    ins.version = FX_Z63_MENU3_VERSION;
    ins.group = 2u;
    ins.page_id = which == PE_ROW_DARK ? 0x009Fu : 0x00B0u;
    ins.position = FX_Z63_M3_POS_APPEND;
    ins.control = FX_Z63_MENU2_CONTROL_CHOICE;
    ins.order = k_rows[which].order;
    ins.option_count = k_rows[which].options;
    ins.value = value;
    pe_m2_copy_id(ins.id, k_rows[which].id);
    pe_m2_copy_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, k_rows[which].title_zh);
    pe_m2_copy_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, k_rows[which].title_en);
    pe_m2_copy_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, k_rows[which].help_zh);
    pe_m2_copy_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, k_rows[which].help_en);
    pe_m2_options(ins.options, which);
    ins.cond[0].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
    ins.cond[0].target = PE_FEATURE_ID;
    ins.cond[1].kind = FX_Z63_M3_COND_RECORDING_IDLE;
    return fx_sdk_platform(c, api, FX_BIND_CALL, b,
                           FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                           &ins, (uint32_t)sizeof(ins));
}

static FxResult pe_m2_update(FxSdkClient *c, const FxServiceModule *api, uint64_t b,
                             uint32_t handle, uint32_t which, uint32_t value,
                             uint32_t visible, uint32_t enabled) {
    (void)which; (void)visible; (void)enabled;
    FxZ63Menu3SetValue sv = {handle, (int32_t)value};
    return fx_sdk_platform(c, api, FX_BIND_CALL, b,
                           FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                           &sv, (uint32_t)sizeof(sv));
}

typedef enum {
    PE_OP_NONE = 0,
    PE_OP_OPEN_GATE,
    PE_OP_OPEN_MENU,
    PE_OP_OPEN_PHOTO,
    PE_OP_GATE_GET,
    PE_OP_MENU_REGISTER,
    PE_OP_MENU_UPDATE,
    PE_OP_MENU_EVENT,
    PE_OP_MENU_UNREGISTER,
    PE_OP_STATUS,
    PE_OP_CONFIG_READ,
    PE_OP_WRITE_SMOOTHING,
    PE_OP_REPORT,
    PE_OP_CONFIG_WRITE,
    PE_OP_CLEAR_HOOK,
    PE_OP_CLOSE_PHOTO,
    PE_OP_CLOSE_MENU,
    PE_OP_CLOSE_GATE,
} pe_op;

enum {
    PE_TXN_NONE = 0u,
    PE_TXN_APPLY,
    PE_TXN_ROLLBACK,
    PE_TXN_RESTORE,
};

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
    uint32_t row_handle[PE_ROW_COUNT];
    uint32_t row_shown[PE_ROW_COUNT];
    uint32_t row_op;
    uint32_t row_poll;
    uint32_t row_retry;
    uint64_t row_poll_at;

    uint32_t gate_on;
    uint32_t observation_valid;
    uint32_t rows_ran;                  /* the last idle step went to the rows */
    uint32_t action_checked;            /* camera setting read since the press */
    uint32_t status_valid;
    uint32_t menu_allowed;
    uint32_t env_flags;
    uint32_t flicker;
    uint32_t dark_current;
    uint32_t stock_valid;
    uint32_t stock_smoothing;
    uint32_t smoothing_applied;
    uint32_t config_loaded;
    uint32_t config_pending;
    uint32_t config_valid;
    uint32_t config_flicker;
    uint32_t config_dark;

    uint32_t action_pending;
    uint32_t action_dark;
    uint32_t action_level;

    uint32_t txn_kind;
    uint32_t txn_save;
    uint32_t txn_initial;
    uint32_t txn_prev_f;
    uint32_t txn_prev_d;
    uint32_t txn_next_f;
    uint32_t txn_next_d;
    uint32_t txn_prev_smoothing;
    uint32_t txn_next_smoothing;
    uint32_t txn_value;

    uint32_t stopping;
    uint32_t stopped;
    uint32_t stop_phase;
} pe_runtime;

static pe_runtime rt;

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static uint32_t retry_for(uint32_t result)
{
    return result == (uint32_t)FX_BUSY ? PE_BUSY_TICKS : PE_RETRY_TICKS;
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
    uint8_t src[64];
    pe_roi_plane plane = {8u, 8u, 1u, 1u, 1u, 8u, 0u, sizeof(src)};
    pe_roi_span span;
    uint8_t dst[32];
    memset(src, 0x5a, sizeof(src));
    memset(dst, 0u, sizeof(dst));
    if (!pe_roi_plane_span(&small, &plane, &span) ||
        !pe_roi_copy_plane(&small, &plane, src, dst, 8u, sizeof(dst)) ||
        dst[29] != 0x5au || dst[30] != 0u)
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
    if (pe_enhance_flicker_limit_q8(PE_FLICKER_SMOOTH_HIGH) != 43u ||
        pe_enhance_lenr_units_floor(PE_DARK_CURRENT_EXTENDED) != 352u)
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

static int queue(pe_op op, FxResult result)
{
    if (result != FX_OK) {
        rt.wait_ticks = retry_for((uint32_t)result);
        return 0;
    }
    rt.op = (uint32_t)op;
    return 1;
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

static int submit_config_read(const FxServiceModule *api)
{
    return queue(PE_OP_CONFIG_READ,
                 fx_sdk_z63_photo_enhance_config_read(
                     &rt.client, api, rt.photo_binding));
}

static int submit_config_write(const FxServiceModule *api,
                               uint32_t flicker, uint32_t dark)
{
    uint8_t raw[PE_ENHANCE_CFG_BYTES];
    if (pe_enhance_cfg_encode(raw, sizeof(raw), flicker, dark) != PE_OK)
        return 0;
    return queue(PE_OP_CONFIG_WRITE,
                 fx_sdk_z63_photo_enhance_config_write(
                     &rt.client, api, rt.photo_binding, raw, sizeof(raw)));
}

static int submit_write_smoothing(const FxServiceModule *api, uint32_t value)
{
    return queue(PE_OP_WRITE_SMOOTHING,
                 fx_sdk_z63_photo_enhance_write_smoothing(
                     &rt.client, api, rt.photo_binding, value));
}

static int submit_report(const FxServiceModule *api,
                         uint32_t flicker, uint32_t dark)
{
    FxZ63PhotoEnhanceReport report = {
        .active = (uint32_t)pe_enhance_selected(flicker, dark),
        .flicker_level = flicker,
        .dark_level = dark,
        .flicker_limit_q8 = pe_enhance_flicker_limit_q8(flicker),
        .lenr_units_floor = pe_enhance_lenr_units_floor(dark),
        .reserved = 0u,
    };
    return queue(PE_OP_REPORT,
                 fx_sdk_z63_photo_enhance_report(
                     &rt.client, api, rt.photo_binding, &report));
}

static int submit_clear(const FxServiceModule *api)
{
    return queue(PE_OP_CLEAR_HOOK,
                 fx_sdk_z63_photo_enhance_clear(
                     &rt.client, api, rt.photo_binding));
}

static int submit_close(const FxServiceModule *api, uint64_t binding, pe_op op)
{
    return queue(op, fx_sdk_platform(&rt.client, api, FX_BIND_CLOSE,
                                     binding, 0u, 0u, NULL, 0u));
}

static int start_transaction(const FxServiceModule *api,
                             uint32_t next_f, uint32_t next_d,
                             uint32_t save, uint32_t initial)
{
    if (next_f >= PE_FLICKER_SMOOTH_COUNT ||
        next_d >= PE_DARK_CURRENT_COUNT)
        return 0;
    rt.txn_kind = PE_TXN_APPLY;
    rt.txn_save = save;
    rt.txn_initial = initial;
    rt.txn_prev_f = rt.flicker;
    rt.txn_prev_d = rt.dark_current;
    rt.txn_next_f = next_f;
    rt.txn_next_d = next_d;
    rt.txn_prev_smoothing = initial
        ? (rt.stock_valid ? rt.stock_smoothing : 0u)
        : rt.smoothing_applied;
    /* Off gives the camera's own setting back instead of forcing it off. */
    rt.txn_next_smoothing = next_f == PE_FLICKER_SMOOTH_OFF
        ? rt.stock_smoothing : pe_enhance_flicker_stock_value(next_f);
    rt.status_valid = 0u;
    if (rt.txn_next_smoothing != rt.smoothing_applied) {
        rt.txn_value = rt.txn_next_smoothing;
        return submit_write_smoothing(api, rt.txn_value);
    }
    return submit_report(api, next_f, next_d);
}

static int start_idle_report(const FxServiceModule *api)
{
    rt.txn_kind = PE_TXN_APPLY;
    rt.txn_save = 0u;
    rt.txn_initial = 0u;
    rt.txn_prev_f = rt.flicker;
    rt.txn_prev_d = rt.dark_current;
    rt.txn_next_f = PE_FLICKER_SMOOTH_OFF;
    rt.txn_next_d = PE_DARK_CURRENT_STOCK;
    rt.txn_prev_smoothing = rt.smoothing_applied;
    rt.txn_next_smoothing = rt.smoothing_applied;
    rt.status_valid = 0u;
    return submit_report(api, PE_FLICKER_SMOOTH_OFF, PE_DARK_CURRENT_STOCK);
}

static int rollback_transaction(const FxServiceModule *api)
{
    rt.txn_kind = PE_TXN_ROLLBACK;
    rt.txn_save = 0u;
    if (rt.txn_prev_smoothing != rt.smoothing_applied) {
        rt.txn_value = rt.txn_prev_smoothing;
        return submit_write_smoothing(api, rt.txn_value);
    }
    return submit_report(api, rt.txn_prev_f, rt.txn_prev_d);
}

static void finish_transaction(void)
{
    rt.txn_kind = PE_TXN_NONE;
    rt.txn_save = 0u;
    rt.txn_initial = 0u;
    rt.action_pending = 0u;
    rt.status_valid = rt.gate_on && rt.observation_valid ? 1u : 0u;
    rt.status_poll_ticks = PE_POLL_TICKS;
    rt.gate_poll_ticks = PE_POLL_TICKS;
}

static void finish_rollback(void)
{
    rt.flicker = rt.txn_prev_f;
    rt.dark_current = rt.txn_prev_d;
    finish_transaction();
}

static void finish_commit(void)
{
    rt.flicker = rt.txn_next_f;
    rt.dark_current = rt.txn_next_d;
    finish_transaction();
}

static int start_restore(const FxServiceModule *api)
{
    rt.txn_kind = PE_TXN_RESTORE;
    rt.txn_value = rt.stock_valid ? rt.stock_smoothing : 0u;
    if (rt.stock_valid && rt.smoothing_applied != rt.stock_smoothing)
        return submit_write_smoothing(api, rt.txn_value);
    return submit_clear(api);
}

static void handle_row_event(const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_STALE) {
        rt.row_handle[rt.row_op] = 0u;
        return;
    }
    if (reply->result != (uint32_t)FX_OK || reply->bytes != sizeof(FxZ63Menu3Event))
        return;
    FxZ63Menu3Event ev;
    memcpy(&ev, reply->data, sizeof(ev));
    uint32_t row = PE_ROW_COUNT;
    for (uint32_t i = 0u; i < PE_ROW_COUNT; ++i)
        if (rt.row_handle[i] && rt.row_handle[i] == ev.handle) row = i;
    if (row >= PE_ROW_COUNT ||
        (ev.kind != FX_Z63_M3_EV_CHOICE && ev.kind != FX_Z63_M3_EV_ROW_CLICK) ||
        ev.value >= k_rows[row].options)
        return;
    /* The Port already shows the pressed level. Send the row again once the
     * level is in force, or was refused. */
    rt.row_shown[row] = PE_ROW_UNKNOWN;
    rt.action_dark = row == PE_ROW_DARK ? 1u : 0u;
    rt.action_level = ev.value;
    rt.action_checked = 0u;
    rt.action_pending = 1u;
}

static void handle_status_reply(const FxServiceModule *api,
                                const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_OK &&
        reply->bytes == (uint32_t)sizeof(FxZ63PhotoEnhanceStatus)) {
        FxZ63PhotoEnhanceStatus status;
        memcpy(&status, reply->data, sizeof(status));
        if (!(status.flags & FX_Z63_PHOTO_ENHANCE_FLAG_READY)) {
            rt.observation_valid = rt.status_valid = 0u;
            rt.gate_poll_ticks = rt.status_poll_ticks = 0u;
            rt.wait_ticks = PE_RETRY_TICKS;
            return;
        }
        rt.env_flags = status.flags;
        rt.menu_allowed =
            (status.flags & FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED) != 0u;
        if (!rt.stock_valid) {
            rt.stock_smoothing = status.smoothing_stock;
            rt.smoothing_applied = status.smoothing_stock;
            rt.stock_valid = 1u;
        } else if (rt.flicker == PE_FLICKER_SMOOTH_OFF) {
            /* No level in force: the camera menu owns the setting. */
            rt.stock_smoothing = status.smoothing_stock;
            rt.smoothing_applied = status.smoothing_stock;
        }
        rt.observation_valid = 1u;
        rt.status_poll_ticks = PE_POLL_TICKS;
        rt.gate_poll_ticks = PE_POLL_TICKS;
        rt.wait_ticks = 0u;
        if (!rt.config_loaded) {
            rt.status_valid = 0u;
            (void)submit_config_read(api);
        }
        return;
    }
    if (reply->result == (uint32_t)FX_BUSY) {
        rt.observation_valid = 0u;
        rt.wait_ticks = PE_BUSY_TICKS;
    } else {
        rt.observation_valid = 0u;
        rt.status_valid = 0u;
        rt.wait_ticks = retry_for(reply->result);
        rt.gate_poll_ticks = 0u;
    }
}

static void handle_normal_reply(const FxServiceModule *api,
                                const FxServiceReply *reply)
{
    pe_op op = (pe_op)rt.op;
    rt.op = (uint32_t)PE_OP_NONE;
    switch (op) {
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
            rt.observation_valid = 0u;
            rt.status_valid = 0u;
            rt.config_loaded = 0u;
            rt.config_pending = 0u;
            rt.status_poll_ticks = 0u;
            rt.gate_poll_ticks = PE_POLL_TICKS;
            rt.wait_ticks = 0u;
        } else {
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_GATE_GET:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 1u) {
            uint32_t was_on = rt.gate_on;
            rt.gate_on = (uint32_t)reply->value[0];
            rt.gate_poll_ticks = PE_POLL_TICKS;
            if (!rt.gate_on) {
                rt.observation_valid = 0u;
                rt.status_valid = 0u;
                rt.config_loaded = 0u;
                rt.config_pending = 0u;
                rt.action_pending = 0u;
                rt.flicker = PE_FLICKER_SMOOTH_OFF;
                rt.dark_current = PE_DARK_CURRENT_STOCK;
                /* Keep the stock snapshot until CLEAR acknowledges the restore. */
            } else if (!was_on) {
                rt.observation_valid = 0u;
                rt.status_valid = 0u;
                rt.config_loaded = 0u;
                rt.config_pending = 0u;
                rt.status_poll_ticks = 0u;
                rt.wait_ticks = 0u;
            }
        } else {
            rt.gate_on = 0u;
            rt.observation_valid = 0u;
            rt.status_valid = 0u;
            rt.wait_ticks = retry_for(reply->result);
            rt.gate_poll_ticks = PE_BUSY_TICKS;
        }
        break;
    case PE_OP_MENU_REGISTER:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX)
            rt.row_handle[rt.row_op] = (uint32_t)reply->value[0];
        else
            rt.row_retry = PE_ROW_RETRY_TICKS;
        break;
    case PE_OP_MENU_UPDATE:
        if (reply->result == (uint32_t)FX_STALE)
            rt.row_handle[rt.row_op] = 0u;
        else if (reply->result != (uint32_t)FX_OK) {
            rt.row_shown[rt.row_op] = PE_ROW_UNKNOWN;
            rt.row_retry = PE_ROW_RETRY_TICKS;
        }
        break;
    case PE_OP_MENU_EVENT:
        handle_row_event(reply);
        break;
    case PE_OP_STATUS:
        handle_status_reply(api, reply);
        break;
    case PE_OP_CONFIG_READ:
        if (reply->result == (uint32_t)FX_OK &&
            reply->bytes == PE_ENHANCE_CFG_BYTES) {
            uint32_t flicker = PE_FLICKER_SMOOTH_OFF;
            uint32_t dark = PE_DARK_CURRENT_STOCK;
            int valid = pe_enhance_cfg_decode(reply->data, reply->bytes,
                                              &flicker, &dark) ? 1 : 0;
            if (!valid) {
                flicker = PE_FLICKER_SMOOTH_OFF;
                dark = PE_DARK_CURRENT_STOCK;
            }
            rt.config_loaded = 1u;
            rt.config_pending = 1u;
            rt.config_valid = (uint32_t)valid;
            rt.config_flicker = flicker;
            rt.config_dark = dark;
            rt.wait_ticks = 0u;
        } else if (reply->result == (uint32_t)FX_EMPTY) {
            rt.config_loaded = 1u;
            rt.config_pending = 1u;
            rt.config_valid = 0u;
            rt.config_flicker = PE_FLICKER_SMOOTH_OFF;
            rt.config_dark = PE_DARK_CURRENT_STOCK;
            rt.wait_ticks = 0u;
        } else {
            rt.observation_valid = 0u;
            rt.gate_poll_ticks = rt.status_poll_ticks = 0u;
            rt.wait_ticks = retry_for(reply->result);
        }
        break;
    case PE_OP_WRITE_SMOOTHING:
        if (reply->result == (uint32_t)FX_OK) {
            rt.smoothing_applied = rt.txn_value;
            if (rt.txn_kind == PE_TXN_RESTORE)
                (void)submit_clear(api);
            else if (rt.txn_kind == PE_TXN_ROLLBACK)
                (void)submit_report(api, rt.txn_prev_f, rt.txn_prev_d);
            else
                (void)submit_report(api, rt.txn_next_f, rt.txn_next_d);
        } else if (rt.txn_kind == PE_TXN_APPLY) {
            (void)rollback_transaction(api);
        } else {
            (void)submit_clear(api);
        }
        break;
    case PE_OP_REPORT:
        if (reply->result == (uint32_t)FX_OK) {
            if (rt.txn_kind == PE_TXN_ROLLBACK) {
                finish_rollback();
            } else if (rt.txn_kind == PE_TXN_RESTORE) {
                (void)submit_clear(api);
            } else {
                rt.flicker = rt.txn_next_f;
                rt.dark_current = rt.txn_next_d;
                if (rt.txn_save)
                    (void)submit_config_write(api, rt.txn_next_f,
                                              rt.txn_next_d);
                else
                    finish_commit();
            }
        } else if (rt.txn_kind == PE_TXN_APPLY) {
            (void)rollback_transaction(api);
        } else {
            (void)submit_clear(api);
        }
        break;
    case PE_OP_CONFIG_WRITE:
        if (reply->result == (uint32_t)FX_OK)
            finish_commit();
        else
            (void)rollback_transaction(api);
        break;
    case PE_OP_CLEAR_HOOK:
        if (reply->result == (uint32_t)FX_OK)
            rt.stock_valid = 0u;
        rt.flicker = PE_FLICKER_SMOOTH_OFF;
        rt.dark_current = PE_DARK_CURRENT_STOCK;
        rt.observation_valid = 0u;
        rt.status_valid = 0u;
        rt.config_loaded = 0u;
        rt.config_pending = 0u;
        rt.action_pending = 0u;
        rt.txn_kind = PE_TXN_NONE;
        rt.wait_ticks = reply->result == (uint32_t)FX_OK
            ? PE_RETRY_TICKS : retry_for(reply->result);
        break;
    default:
        break;
    }
}

static void handle_stop_reply(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    pe_op op = (pe_op)rt.op;
    rt.op = (uint32_t)PE_OP_NONE;
    switch (op) {
    case PE_OP_WRITE_SMOOTHING:
        if (reply->result == (uint32_t)FX_OK)
            rt.smoothing_applied = rt.txn_value;
        (void)submit_clear(api);
        break;
    case PE_OP_CLEAR_HOOK:
        rt.txn_kind = PE_TXN_NONE;
        rt.flicker = PE_FLICKER_SMOOTH_OFF;
        rt.dark_current = PE_DARK_CURRENT_STOCK;
        rt.status_valid = 0u;
        rt.observation_valid = 0u;
        rt.config_loaded = 0u;
        rt.config_pending = 0u;
        rt.stop_phase = 1u;
        break;
    case PE_OP_CLOSE_PHOTO:
        rt.photo_binding = 0u;
        rt.stop_phase = 2u;
        break;
    case PE_OP_MENU_UNREGISTER:
        break;
    case PE_OP_CLOSE_MENU:
        rt.menu_binding = 0u;
        rt.stop_phase = 5u;
        break;
    case PE_OP_CLOSE_GATE:
        rt.gate_binding = 0u;
        rt.stop_phase = 6u;
        break;
    default:
        rt.txn_kind = PE_TXN_NONE;
        break;
    }
}

static int stop_step(const FxServiceModule *api)
{
    if (rt.wait_ticks) {
        --rt.wait_ticks;
        return 1;
    }
    switch (rt.stop_phase) {
    case 0u:
        if (!rt.photo_binding) {
            rt.stop_phase = 1u;
        } else if (rt.txn_kind == PE_TXN_NONE) {
            if (!start_restore(api)) {
                rt.stop_phase = 1u;
                rt.op = (uint32_t)PE_OP_NONE;
            }
        }
        return 1;
    case 1u:
        if (rt.photo_binding) {
            (void)submit_close(api, rt.photo_binding, PE_OP_CLOSE_PHOTO);
        } else {
            rt.stop_phase = 2u;
        }
        return 1;
    case 2u:
        for (uint32_t i = 0u; i < PE_ROW_COUNT; ++i) {
            if (!rt.row_handle[i])
                continue;
            uint32_t handle = rt.row_handle[i];
            rt.row_handle[i] = 0u;
            (void)queue(PE_OP_MENU_UNREGISTER,
                        fx_sdk_z63_menu2_unregister(
                            &rt.client, api, rt.menu_binding, handle));
            return 1;
        }
        rt.stop_phase = 4u;
        return 1;
    case 4u:
        if (rt.menu_binding) {
            (void)submit_close(api, rt.menu_binding, PE_OP_CLOSE_MENU);
        } else {
            rt.stop_phase = 5u;
        }
        return 1;
    case 5u:
        if (rt.gate_binding) {
            (void)submit_close(api, rt.gate_binding, PE_OP_CLOSE_GATE);
        } else {
            rt.stop_phase = 6u;
        }
        return 1;
    default:
        rt.menu_binding = 0u;
        rt.photo_binding = 0u;
        rt.gate_binding = 0u;
        rt.op = (uint32_t)PE_OP_NONE;
        rt.stopped = 1u;
        return 0;
    }
}

/* What a row should show now; the packed form is compared with what was sent. */
static uint32_t row_wanted(uint32_t which)
{
    uint32_t value = which == PE_ROW_DARK ? rt.dark_current : rt.flicker;
    uint32_t enabled = rt.menu_allowed ? 1u : 0u;
    return value | (enabled << 8) | (rt.gate_on ? 1u << 9 : 0u);
}

/* Returns 1 when it sent a request. */
static int rows_step(const FxServiceModule *api)
{
    if (rt.row_retry) {
        --rt.row_retry;
        return 0;
    }
    for (uint32_t i = 0u; i < PE_ROW_COUNT; ++i) {
        uint32_t want = row_wanted(i);
        if (!rt.row_handle[i] && !rt.gate_on)
            continue;
        if (rt.row_handle[i] && rt.row_shown[i] == want)
            continue;
        rt.row_op = i;
        rt.row_shown[i] = want;
        if (!rt.row_handle[i])
            return queue(PE_OP_MENU_REGISTER,
                         pe_m2_register(&rt.client, api, rt.menu_binding, i,
                                        want & 0xffu, (want >> 8) & 1u));
        return queue(PE_OP_MENU_UPDATE,
                     pe_m2_update(&rt.client, api, rt.menu_binding,
                                  rt.row_handle[i], i, want & 0xffu,
                                  (want >> 9) & 1u, (want >> 8) & 1u));
    }
    if (!rt.gate_on || api->time_ms < rt.row_poll_at)
        return 0;
    rt.row_op = rt.row_poll;
    rt.row_poll = (rt.row_poll + 1u) % PE_ROW_COUNT;
    rt.row_poll_at = api->time_ms + PE_ROW_POLL_MS;
    if (!rt.row_handle[rt.row_op])
        return 0;
    return queue(PE_OP_MENU_EVENT,
                 fx_sdk_platform(&rt.client, api, FX_BIND_CALL, rt.menu_binding,
                                 FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                 0, 0u));
}

static int step_normal(const FxServiceModule *api)
{
    if (rt.wait_ticks) {
        --rt.wait_ticks;
        return 0;
    }
    if (rt.txn_kind != PE_TXN_NONE)
        return 0;
    if (!rt.gate_binding) {
        (void)queue(PE_OP_OPEN_GATE,
                    fx_sdk_open(&rt.client, api, FX_Z63_GATE_BINDING,
                                FX_Z63_GATE_VERSION));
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
                    fx_sdk_open(&rt.client, api,
                                FX_Z63_PHOTO_ENHANCE_BINDING,
                                FX_Z63_PHOTO_ENHANCE_VERSION));
        return 0;
    }
    if (rt.gate_poll_ticks == 0u) {
        (void)submit_gate_get(api);
        return 0;
    }
    if (!rt.gate_on) {
        /* CLEAR restores only the setting still owned by this binding. */
        if (rt.stock_valid) {
            (void)submit_clear(api);
            return 0;
        }
        if (!rows_step(api) && rt.gate_poll_ticks)
            --rt.gate_poll_ticks;
        return 0;
    }
    if (!rt.observation_valid) {
        if (rt.status_poll_ticks) {
            --rt.status_poll_ticks;
        } else {
            (void)submit_status(api);
        }
        return 0;
    }
    if (!rt.config_loaded) {
        (void)submit_config_read(api);
        return 0;
    }
    if (rt.config_pending) {
        if ((rt.env_flags & FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED) == 0u) {
            /* Match fx_z63_photo_enhance_arm: config is adopted only when
             * runtime, preimage, ordinary mode and !busy all hold.  Keep
             * polling status until the late-ready flags arrive. */
            --rt.gate_poll_ticks;
            if (rt.status_poll_ticks) {
                --rt.status_poll_ticks;
            } else {
                (void)submit_status(api);
            }
            return 0;
        }
        rt.config_pending = 0u;
        if (!rt.config_valid) {
            /* Old arm leaves stock smoothing untouched when no valid config
             * exists, and records the physical stock as applied. */
            rt.smoothing_applied = rt.stock_valid ? rt.stock_smoothing : 0u;
            (void)start_idle_report(api);
            return 0;
        }
        (void)start_transaction(api, rt.config_flicker, rt.config_dark,
                                0u, 1u);
        return 0;
    }
    if (rt.action_pending && !rt.action_checked) {
        /* What the level replaces is what the camera has now, not what the
         * last poll saw. */
        rt.action_checked = 1u;
        (void)submit_status(api);
        return 0;
    }
    if (rt.action_pending) {
        uint32_t preimage =
            (rt.env_flags & FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE) != 0u;
        uint32_t busy =
            (rt.env_flags & FX_Z63_PHOTO_ENHANCE_FLAG_BUSY) != 0u;
        uint32_t ordinary =
            (rt.env_flags & FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY) != 0u;
        uint32_t next_f = rt.flicker;
        uint32_t next_d = rt.dark_current;
        uint32_t level = rt.action_level;
        rt.action_pending = 0u;
        if (rt.action_dark) {
            if (level >= PE_DARK_CURRENT_COUNT ||
                !pe_enhance_select_allowed(1, 1, (int)preimage,
                                           (int)busy, (int)ordinary,
                                           1, level))
                return 0;
            next_d = level;
        } else {
            if (level >= PE_FLICKER_SMOOTH_COUNT ||
                !pe_enhance_select_allowed(1, 1, (int)preimage,
                                           (int)busy, (int)ordinary,
                                           0, level))
                return 0;
            next_f = level;
        }
        if (next_f == rt.flicker && next_d == rt.dark_current)
            return 0;
        (void)start_transaction(api, next_f, next_d, 1u, 0u);
        return 0;
    }
    /* The row poll is due on every step when the steps are far apart; it must
     * not keep the switch and the camera setting from being read. */
    if (!rt.rows_ran && rows_step(api)) {
        rt.rows_ran = 1u;
        return 0;
    }
    rt.rows_ran = 0u;
    if (rt.gate_poll_ticks)
        --rt.gate_poll_ticks;
    if (rt.status_poll_ticks) {
        --rt.status_poll_ticks;
    } else {
        (void)submit_status(api);
    }
    return 0;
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
        if (!policy_self_check())
            return (int)FX_INTEGRITY;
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
            rt.action_pending = 0u;
        }
        return 0;
    }
    if (mm2_waiting(&m2, api))
        return 0;
    if (rt.stopping) {
        if (rt.client.pending) {
            FxServiceReply reply;
            FxResult taken = fx_sdk_take(&rt.client, api, &reply);
            if (taken == FX_BUSY) return 0;
            if (taken != FX_OK) {
                rt.client.pending = 0u;
                rt.op = (uint32_t)PE_OP_NONE;
                return 0;
            }
            if (rt.stop_phase == 0u &&
                (rt.txn_kind == PE_TXN_APPLY ||
                 rt.txn_kind == PE_TXN_ROLLBACK))
                handle_normal_reply(api, &reply);
            else
                handle_stop_reply(api, &reply);
            return 0;
        }
        (void)stop_step(api);
        return 0;
    }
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
        handle_normal_reply(api, &reply);
        return 0;
    }
    if (mm2_step(&m2, &rt.client, api, &k_m2_spec))
        return 0;
    return step_normal(api);
}
