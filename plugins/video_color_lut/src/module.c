#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_lut_config.h"
#include "vcl_alias.h"
#include "vcl_menu.h"
#include "vcl_view_assist.h"
/*
 * Portable ABI-1 runtime for video_color_lut.
 *
 * FxModuleServices calls are asynchronous: submit at most one copied request
 * and consume its reply on a later entry. Services are opened in a fixed
 * order, with z63.file last. Its attach is refused before APP_READY, so every
 * card call and every policy mutation stays gated by a successful attach.
 * With no ACTION event or with the feature gate off, the module is dormant:
 * it opens/checks bindings but never stages or commits curve/tone/VA writes.
 *
 * Canonical bindings: camera.video.color (v2 transaction), camera.video.tone,
 * camera.video.photo_log, camera.video.log_display, z63.file (read-only LUT),
 * z63.menu and z63.gate. Legacy z63.log_curve/z63.view_assist/z63.tone
 * write bindings are not used.
 */

#define VCL_LUT_READ_CHUNK \
    (FX_SERVICE_BYTES - (uint32_t)sizeof(FxFileRequest))
#define VCL_LUT_BULK_BYTES 32768u
#define VCL_MENU_RETRY_MS 1000u
#define VCL_MENU_POLL_MS 25u
#define VCL_FEATURE_CODE 14u

_Static_assert(FX_Z63_TONE_KEY_FILE_TYPE == VCL_LOG_FILE_TYPE_KEY,
               "z63.tone file type key");
_Static_assert(FX_Z63_TONE_KEY_TONE_H265 == VCL_LOG_TONE_KEY_H265,
               "z63.tone H.265 tone key");
_Static_assert(FX_Z63_TONE_KEY_TONE_PRORES == VCL_LOG_TONE_KEY_PRORES,
               "z63.tone ProRes tone key");
_Static_assert(FX_Z63_TONE_KEY_VIEW_ASSIST == VCL_VA_KEY,
               "z63.tone View Assist key");
_Static_assert(FX_Z63_LOG_CURVE_NLOG == VCL_LOG_NLOG &&
               FX_Z63_LOG_CURVE_SLOG3 == VCL_LOG_SLOG3 &&
               FX_Z63_LOG_CURVE_LOG3G10 == VCL_LOG_LOG3G10,
               "z63.log_curve type ids");
_Static_assert(FX_Z63_LOG_CURVE_POINTS == 229u, "log curve points");
_Static_assert(FX_Z63_VIDEO_COLOR_POINTS == 229u &&
               FX_Z63_VIDEO_COLOR_VA_BYTES == 280u &&
               FX_Z63_VIDEO_COLOR_CURVE_CUSTOM == 0u &&
               FX_Z63_VIDEO_COLOR_NAME_LUT == 0u,
               "camera.video.color fixed payloads");
_Static_assert(FX_Z63_VIDEO_COLOR_TONE_LOG == VCL_LOG_TONE_NLOG,
               "camera.video.color tone 2 carrier");
_Static_assert(VCL_VA_RECORD_BYTES == FX_Z63_VIDEO_COLOR_VA_BYTES,
               "View Assist record length");

enum {
    VCL_STEP_IDLE = 0,
    VCL_STEP_OPEN_COLOR,
    VCL_STEP_OPEN_TONE,
    VCL_STEP_OPEN_PHOTO,
    VCL_STEP_OPEN_DISPLAY,
    VCL_STEP_OPEN_CONFIG,
    VCL_STEP_OPEN_FILE,
    VCL_STEP_COLOR_STATUS,
    VCL_STEP_GET_FILE_TYPE,
    VCL_STEP_GET_TONE,
    VCL_STEP_GET_VA,
    VCL_STEP_CFG_OPEN,
    VCL_STEP_CFG_READ,
    VCL_STEP_CFG_CLOSE,
    VCL_STEP_CFG_MIGRATE,
    VCL_STEP_LUT_OPEN,
    VCL_STEP_LUT_READ,
    VCL_STEP_LUT_CLOSE,
    VCL_STEP_COMPILE,
    VCL_STEP_STAGE_CURVE,
    VCL_STEP_STAGE_VA,
    VCL_STEP_COMMIT,
    VCL_STEP_STATUS_AFTER,
    VCL_STEP_DISPLAY_CONFIG,
    VCL_STEP_DISPLAY_COMMIT,
    VCL_STEP_PUBLISH_PHOTO,
    VCL_STEP_APPLY_RESTORE,
    VCL_STEP_CLEAN_FILE,
    VCL_STEP_CLEAN_RESTORE,
    VCL_STEP_CLEAN_PHOTO,
    VCL_STEP_CLEAN_DISPLAY,
    VCL_STEP_CLEAN_VA,
    VCL_STEP_CLEAN_TONE,
    VCL_STEP_CLEAN_DONE,
    VCL_STEP_GET_STOCK_FILE_TYPE,
    VCL_STEP_SET_STOCK_TONE,
    VCL_STEP_STOPPED,
    VCL_STEP_MENU_WAIT,
    VCL_STEP_UI_WAIT,
    VCL_STEP_CFG_WRITE,
    VCL_STEP_DIR_OPEN,
    VCL_STEP_DIR_NEXT,
    VCL_STEP_DIR_CLOSE,
    VCL_STEP_SET_VA,
    VCL_STEP_ALIAS_OPEN,
    VCL_STEP_ALIAS_READ,
    VCL_STEP_ALIAS_CLOSE,
};

enum {
    VCL_UI_NONE = 0,
    VCL_UI_POLL,
    VCL_UI_PUBLISH,
    VCL_UI_CONFIG_WRITE,
    VCL_UI_DIR_OPEN,
    VCL_UI_DIR_NEXT,
    VCL_UI_DIR_CLOSE,
    VCL_UI_SCAN_CLOSE,
};

enum {
    VCL_FILE_NONE = 0,
    VCL_FILE_CFG,
    VCL_FILE_LUT,
};

enum {
    VCL_UI_PHASE_NONE = 0,
    VCL_UI_PHASE_POLL,
    VCL_UI_PHASE_PUBLISH,
    VCL_UI_PHASE_CFG_WRITE,
    VCL_UI_PHASE_DIR_OPEN,
    VCL_UI_PHASE_DIR_NEXT,
    VCL_UI_PHASE_DIR_CLOSE,
    VCL_UI_PHASE_DISPLAY_STATUS,
    VCL_UI_PHASE_QUERY_FORMAT,
    VCL_UI_PHASE_DIAG,
};

#define VCL_LUT_DIR_LIMIT 256u
#define VCL_IO_RETRIES 5u

enum {
    VCL_LOG_ERR_NONE = 0,
    VCL_LOG_ERR_FORMAT = -1,
    VCL_LOG_ERR_TONE = -2,
    VCL_LOG_ERR_CURVE = -3,
    VCL_LOG_ERR_INSTALL = -4,
    VCL_LOG_ERR_COMMIT = -5,
    VCL_LOG_ERR_VERIFY = -6,
    VCL_LOG_ERR_RESTORE = -7,
};

enum {
    VCL_MENU_IDLE = 0,
    VCL_MENU_GATE_OPEN,
    VCL_MENU_LOOKUP,
    VCL_MENU_GET,
    VCL_MENU_OPEN,
    VCL_MENU_REGISTER,
    VCL_MENU_REGISTER_VA,
    VCL_MENU_EVENT,
    VCL_MENU_EVENT_VA,
    VCL_MENU_SET_GATE,
    VCL_MENU_UPDATE,
    VCL_MENU_UPDATE_VA,
    VCL_MENU_PERSIST,
    VCL_MENU_RESYNC,
    VCL_MENU_REGISTER_SUB,
    VCL_MENU_REGISTER_LUT,
    VCL_MENU_REGISTER_GATE,
    VCL_MENU_UPDATE_GATE,
    VCL_MENU_EVENT_GATE,
    VCL_MENU_LIST_UPLOAD,
    VCL_MENU_UPDATE_SUB,
    VCL_MENU_EVENT_SUB,
    VCL_MENU_M3_OP,
    VCL_MENU_M3_EVENT,
    VCL_MENU_UPDATE_LUT,
    VCL_MENU_M3_SET_VAL,
};

typedef struct {
    char name[VCL_CFG_NAME_MAX];
    uint32_t size, route, strength, kind;
    uint16_t curve[229];
    uint8_t record[VCL_VA_RECORD_BYTES];
} VclLutPlan;

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t step;
    uint32_t requested_type;
    uint32_t armed;
    uint32_t cycle_requested;
    uint32_t cleanup_needed;
    uint32_t cleaning;
    uint32_t force_restore;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t ready;
    uint32_t file_type;
    uint32_t tone;
    uint32_t tone_key;
    uint32_t expected_tone;
    uint32_t va_mode;
    uint32_t va_read_ok;
    uint32_t lut_failed;
    uint32_t lut_ready;
    uint32_t lut_bulk_ok;
    uint32_t lut_bulk_in_flight;
    uint32_t lut_bytes_read;
    uint32_t lut_load_pending;
    uint32_t lut_bg_loading;
    uint32_t resume;         /* the cycle brings back a saved N-Log LUT; nobody asked for it */
    uint32_t resumed;
    uint32_t resume_wait;    /* the camera is not on N-Log; look again at resume_at */
    uint64_t resume_at;
    uint32_t lut_load_done;
    VclLutPlan plans[VCL_LOG_COUNT];
    uint32_t grid_log;
    uint32_t queued_log;
    uint32_t file_kind;
    uint32_t alias_tried, alias_bytes;
    uint32_t cleanup_retry;
    uint64_t cleanup_retry_at;
    uint64_t apply_retry_at;
    uint32_t va_query_role;
    uint32_t va_active;
    uint32_t cfg_valid;
    uint32_t cfg_legacy;
    uint32_t cfg_migrate;
    vcl_lut_cfg cfg_state;
    uint32_t candidate, candidate_log;
    char prior_name[VCL_CFG_NAME_MAX];
    uint32_t dirty_tone;
    uint32_t dirty_curve;
    uint32_t dirty_va;
    uint32_t tone_attempted;
    uint32_t curve_attempted;
    uint32_t va_attempted;
    uint32_t applied_type;
    uint32_t color_generation;
    uint32_t tone_generation;
    uint32_t va_stage;
    uint64_t color_binding;
    uint64_t tone_binding;
    uint64_t photo_binding;
    uint64_t display_binding;
    uint64_t config_binding;
    uint64_t file_binding;
    uint64_t file_handle;
    uint8_t file_name[64];
    uint8_t cache_invalid;
    uint8_t va_record[VCL_VA_RECORD_BYTES];
    char curve_name[FX_Z63_VIDEO_COLOR_NAME_BYTES];
    const uint16_t *curve;
    vcl_lut3d_parser parser;
    vcl_va_state va;
    uint64_t menu_binding;
    uint64_t gate_binding;
    uint32_t menu_handle;
    uint32_t menu_phase;
    uint32_t gate_code;
    uint32_t legacy_gate_on;
    uint32_t gate_value_ready;
    uint32_t menu_detect_done;
    uint32_t menu_setup_done;
    uint32_t menu_registered;
    uint32_t menu_value;
    uint32_t pending_choice;
    uint32_t menu_update_pending;
    uint32_t menu_persist_pending;
    uint64_t menu_retry_at;
    /* Log, View Assist, sub rows, LUT subpage, then CAT_VIDEO gate row. */
    uint64_t menu_row_retry_at[4u + VCL_SUB_COUNT];
    uint32_t ui_phase;
    uint32_t ui_next_poll;
    uint32_t ui_dirty;
    uint32_t ui_save_wanted;
    uint32_t ui_pending_op;
    uint32_t ui_pending_arg;
    uint32_t ui_select_lut_pending;
    uint32_t ui_select_lut_arg;
    uint32_t ui_select_file_pending;    /* the same, from the menu's file list */
    uint32_t ui_select_file_idx;
    uint32_t ui_scan_wanted;
    uint32_t auto_mask, scan_default;
    uint32_t ui_scan_log;
    uint32_t ui_poll_due;
    uint64_t ui_dir_handle;
    uint32_t ui_dir_entries, scan_retries, save_failures;
    FxResult scan_error;
    uint64_t scan_retry_at;
    uint64_t ui_save_retry_at;
    uint64_t cfg_retry_at;
    uint32_t cfg_failures;
    uint32_t gate_set_pending;
    uint32_t gate_target;
    uint32_t gate_off_after_cleanup;
    uint32_t ui_format_ready;
    uint32_t photo_generation;
    uint32_t cfg_only;       /* LUT.CFG is read on its own, no apply cycle */
    uint32_t stock_tone_target;
    uint32_t stock_tone_pending;
    uint64_t gate_poll_at;
    uint32_t ui_file_idx[VCL_LOG_COUNT];
    uint32_t ui_slots[VCL_LOG_COUNT];
    uint32_t ui_page;
    uint32_t ui_log_selected;
    uint32_t save_log;
    uint32_t ui_scan_done;
    int32_t ui_lut_error;
    uint32_t va_saved;
    uint32_t va_saved_valid;
    uint32_t va_owned;
    uint32_t commit_type;
    uint32_t curve_type;
    uint32_t has_curve;
    uint32_t has_va;
    uint32_t plan_stock;
    uint32_t plan_failed;
    uint32_t cfg_read;
    uint32_t cfg_write_blocked;
    uint32_t va_target;
    int32_t log_error;
    uint32_t curve_active;
    uint32_t menu_va_handle;
    uint32_t menu_va_registered;
    uint32_t menu_lut_handle;
    uint32_t menu_lut_registered;
    uint32_t menu_lut_update_pending;
    uint32_t menu_lut_shown;
    uint32_t menu_gate_handle;
    uint32_t menu_gate_registered;
    uint32_t menu_gate_update_pending;
    uint32_t menu_va_value;
    uint32_t menu_va_update_pending;
    uint32_t menu_poll_va;
    uint32_t menu_sub_handles[VCL_SUB_COUNT];
    uint32_t menu_sub_reg_mask;
    uint32_t menu_sub_upd_mask;
    uint32_t menu_sub_active;
    uint32_t menu_sub_poll_idx;
    VclFolders folders;
    uint32_t scan_folder;
    uint32_t menu_file_list_dirty;
    uint32_t menu_file_list_offset;
    uint32_t menu_file_drain;
    uint32_t m3_reg_mask;
    uint32_t m3_active;
    uint32_t m3_disabled;
    uint32_t m3_handles[5];
    uint32_t m3_synced_log;
    uint32_t m3_sync_step;
    uint32_t m3_sync_valid;
    uint32_t m3_events_drained;
    uint64_t m3_retry_at;
    uint32_t diag_step;
    int32_t diag_err;
    uint32_t diag_err_step;
    uint32_t diag_retry;
    int32_t diag_menu_err;
    uint32_t diag_dirty;
    uint32_t diag_loops;
    uint32_t diag_m2_ev;
    uint32_t diag_m2_polls;
    uint32_t diag_ui_cmd;
    uint32_t diag_last_cmd;
    uint32_t diag_rej;
    uint32_t diag_saved_step;
    uint64_t diag_last_ms;
    uint32_t fmt_tried;
    uint64_t fmt_retry_at;
    uint64_t setup_retry_at;
    vcl_lut_scan scan;
} VclRuntime;

static VclRuntime vcl;
/* Directory scans and LUT/manifest reads never overlap. Publish only after CLOSE. */
static union {
    uint8_t bytes[VCL_LUT_BULK_BYTES];
    vcl_lut_scan scan;
} scratch;
static vcl_lut3d_state grid;
static int accept_log_choice(uint32_t wanted);
static void handle_ui_command(const FxServiceModule *api,
                              const FxZ63VideoColorCommand *cmd);

static void zero_bytes(void *dst, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < bytes; ++i)
        p[i] = 0u;
}

static void copy_bytes(void *dst, const void *src, uint32_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < bytes; ++i)
        d[i] = s[i];
}

static uint32_t text_length(const char *text)
{
    uint32_t n = 0u;
    while (text && text[n])
        ++n;
    return n;
}

static void text_copy(char *dst, uint32_t cap, const char *src)
{
    if (!dst || !cap)
        return;
    uint32_t n = 0u;
    while (n + 1u < cap && src && src[n]) {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = '\0';
}

static const char *ui_log_dir(uint32_t type)
{
    if (type == VCL_LOG_SLOG3)
        return "LUTS\\SLOG3";
    if (type == VCL_LOG_LOG3G10)
        return "LUTS\\LOG3G10";
    return "LUTS\\NLOG";
}

static uint32_t ui_page_count(void)
{
    return (vcl.scan.count + 3u) / 4u;
}

static uint32_t active_list_source(uint32_t lt, const char (**names)[64])
{
    if (names) *names = vcl.scan.names;
    return vcl.ui_scan_done && vcl.ui_scan_log == lt ? vcl.scan.count : 0u;
}

static uint32_t ui_selected_file(void)
{
    if (vcl.requested_type >= VCL_LOG_COUNT)
        return VCL_LUT3D_FILE_OFF;
    uint32_t count = active_list_source(vcl.requested_type, 0);
    uint32_t idx = vcl.ui_file_idx[vcl.requested_type];
    return idx < count ? idx : VCL_LUT3D_FILE_OFF;
}

static int cfg_name_for_type(char name[VCL_CFG_NAME_MAX]);

#define VCL_DEFAULT_KIND_MASK ((1u << VCL_LOG_COUNT) - 1u)

static uint32_t lut_kind_mask(void)
{
    return vcl.cfg_valid ? (vcl.cfg_state.flags & 7u) : VCL_DEFAULT_KIND_MASK;
}

static void ui_ensure_cfg(void)
{
    if (vcl.cfg_valid)
        return;
    zero_bytes(&vcl.cfg_state, (uint32_t)sizeof(vcl.cfg_state));
    vcl.cfg_state.flags = VCL_DEFAULT_KIND_MASK;
    vcl.cfg_state.strength = VCL_LUT3D_STRENGTH_DEFAULT;
    vcl.cfg_state.route = VCL_LUT3D_ROUTE_DEFAULT;
    vcl.cfg_valid = 1u;
}

/* Preserve per-Log names, never inherit burn or photo settings. */
static void ui_apply_pending_cfg(void)
{
    if (!vcl.cfg_valid) return;
    vcl.cfg_state.flags = (vcl.cfg_state.flags & VCL_CFG_LOG_MASK) | VCL_DEFAULT_KIND_MASK;
    if (vcl.cfg_state.route != VCL_VA_MODE_OFF)
        vcl.cfg_state.route = VCL_VA_MODE_MONITOR;
    vcl.cfg_state.strength = VCL_LUT3D_STRENGTH_100;
}

static const char *vcl_step_svc(uint32_t step)
{
    switch (step) {
    case VCL_STEP_OPEN_COLOR: return "color";
    case VCL_STEP_OPEN_TONE: return "tone";
    case VCL_STEP_OPEN_PHOTO: return "photo";
    case VCL_STEP_OPEN_DISPLAY: return "display";
    case VCL_STEP_OPEN_CONFIG: return "config";
    case VCL_STEP_OPEN_FILE: return "file";
    case VCL_STEP_COLOR_STATUS: return "status";
    case VCL_STEP_GET_FILE_TYPE: return "fmt";
    case VCL_STEP_GET_TONE: return "tone_get";
    case VCL_STEP_GET_VA: return "va_get";
    case VCL_STEP_LUT_OPEN: return "lut_open";
    case VCL_STEP_LUT_READ: return "lut_read";
    case VCL_STEP_LUT_CLOSE: return "lut_close";
    case VCL_STEP_MENU_WAIT: return "menu";
    case VCL_STEP_UI_WAIT: return "ui";
    case VCL_STEP_IDLE: return "idle";
    default: return "run";
    }
}

static void note_diag(uint32_t step, int32_t err, int is_retry)
{
    int changed = (vcl.diag_step != step) || (err != 0 && vcl.diag_err != err);
    vcl.diag_step = step;
    if (err != 0) {
        vcl.diag_err = err;
        vcl.diag_err_step = step;
    }
    if (is_retry) {
        ++vcl.diag_retry;
        changed = 1;
    }
    if (changed)
        vcl.diag_dirty = 1u;
}

static void note_menu_err(int32_t err)
{
    if (vcl.diag_menu_err != err) {
        vcl.diag_menu_err = err;
        vcl.diag_dirty = 1u;
    }
}

static FxResult submit_diag_report(const FxServiceModule *api)
{
    FxZ63VideoColorDiag diag;
    zero_bytes(&diag, (uint32_t)sizeof(diag));
    diag.step = vcl.diag_step ? vcl.diag_step : vcl.step;
    diag.err = (uint32_t)vcl.diag_err;
    diag.retry = vcl.diag_retry;
    diag.menu_state = (vcl.menu_registered ? 1u : 0u) |
                      (vcl.menu_va_registered ? 2u : 0u) |
                      (vcl.gate_value_ready ? 4u : 0u) |
                      (vcl.legacy_gate_on ? 8u : 0u);
    diag.menu_err = (uint32_t)vcl.diag_menu_err;
    diag.format_type = vcl.file_type;
    diag.ready = vcl.ready;
    diag.flags = (vcl.ready ? 1u : 0u) |
                 (vcl.gate_value_ready ? 2u : 0u) |
                 (vcl.legacy_gate_on ? 4u : 0u) |
                 (vcl.ui_format_ready ? 8u : 0u) |
                 (vcl.ui_dirty ? 16u : 0u) |
                 (vcl.cycle_requested ? 32u : 0u) |
                 (vcl.armed ? 64u : 0u) |
                 (vcl.curve_active ? 128u : 0u);
    diag.loops = vcl.diag_loops;
    diag.m2_ev = vcl.diag_m2_ev;
    diag.ui_cmd = vcl.diag_ui_cmd;
    diag.last_cmd = vcl.diag_last_cmd;
    diag.rej = vcl.diag_rej;
    diag.m2_polls = vcl.diag_m2_polls;
    text_copy(diag.svc, (uint32_t)sizeof(diag.svc),
              vcl_step_svc(vcl.diag_err && vcl.diag_err_step ? vcl.diag_err_step : diag.step));
    return fx_sdk_z63_video_color_ui_diag(&vcl.client, api,
                                          vcl.color_binding, &diag);
}

static uint32_t ui_supported_logs(void)
{
    /* Rows declared on 0x117 stay visible regardless of the saved format;
     * hardware-safe curve gating runs in compile_curve_plan()/log_interlock. */
    return 0x7u;
}

static void ui_fill_view(FxZ63VideoColorView *view)
{
    zero_bytes(view, (uint32_t)sizeof(*view));
    view->flags = (vcl.legacy_gate_on ? FX_Z63_VIDEO_COLOR_VIEW_ACTIVE : 0u) |
                  (vcl.legacy_gate_on ? FX_Z63_VIDEO_COLOR_VIEW_GATE : 0u) |
                  (vcl.lut_ready ?
                   FX_Z63_VIDEO_COLOR_VIEW_LUT_READY : 0u);
    if (vcl.ui_scan_done)
        view->flags |= FX_Z63_VIDEO_COLOR_VIEW_SCAN_DONE;
    view->log_type = vcl.requested_type < VCL_LOG_COUNT ?
        vcl.requested_type : VCL_LOG_NLOG;
    view->log_selected = vcl.legacy_gate_on && vcl.armed ? 1u : 0u;
    view->va_mode = vcl.va_read_ok ? vcl.va_mode : VCL_VA_OFF;
    view->va_selected = vcl.va_owned ? 1u : 0u;
    view->lut_file_count = vcl.scan.count;
    view->lut_name_count = vcl.scan.count < VCL_LUT3D_MAX_FILES ?
        vcl.scan.count : VCL_LUT3D_MAX_FILES;
    view->lut_page = vcl.ui_page;
    view->lut_page_count = ui_page_count();
    if (!view->lut_page_count)
        view->lut_page = 0u;
    else if (view->lut_page >= view->lut_page_count)
        view->lut_page = view->lut_page_count - 1u;
    view->page_base = view->lut_page * 4u;
    view->lut_file_idx = ui_selected_file();
    view->lut_slot = vcl.requested_type < VCL_LOG_COUNT ?
        vcl.ui_slots[vcl.requested_type] : VCL_LUT3D_OFF;
    view->lut_selected = (view->lut_file_idx < vcl.scan.count ||
                          view->lut_slot < VCL_LUT3D_SLOTS) ? 1u : 0u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        view->lut_slots[i] = i < VCL_LOG_COUNT ? vcl.ui_slots[i] : VCL_LUT3D_OFF;
        view->lut_file_idx_by_log[i] = i < VCL_LOG_COUNT ?
            vcl.ui_file_idx[i] : VCL_LUT3D_FILE_OFF;
    }
    view->lut_kind_mask = lut_kind_mask();
    view->lut_strength = vcl.cfg_valid ?
        vcl.cfg_state.strength : VCL_LUT3D_STRENGTH_DEFAULT;
    view->lut_route = vcl.cfg_valid && vcl.cfg_state.route < VCL_VA_MODE_COUNT ?
        vcl.cfg_state.route : VCL_LUT3D_ROUTE_DEFAULT;
    view->lut_photo_log = vcl.cfg_valid ? ((vcl.cfg_state.flags >> 3) & 1u) : 0u;
    view->lut_error = (uint32_t)(vcl.save_failures ? VCL_LUT3D_ERR_SAVE :
        vcl.cfg_failures ? VCL_LUT3D_ERR_IO :
        vcl.ui_lut_error ? vcl.ui_lut_error :
        vcl.scan_error && !vcl.lut_ready ? VCL_LUT3D_ERR_IO : 0);
    view->lut_active = vcl.lut_ready ? 1u : 0u;
    if (view->lut_active) view->lut_selected = 1u;
    view->lut_size = view->lut_active ? vcl.plans[vcl.requested_type].size : 0u;
    view->supported_logs = ui_supported_logs();
    view->format_type = vcl.file_type;
    view->curve_type = vcl.curve_active ? vcl.curve_type : VCL_LOG_NLOG;
    view->curve_active = vcl.curve_active;
    view->log_error = (uint32_t)vcl.log_error;
    view->va_active = vcl.va_owned && vcl.va_read_ok &&
                      vcl.va_mode == VCL_VA_ON ? 1u : 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint32_t idx = view->page_base + i;
        if (idx < vcl.scan.count) {
            text_copy(view->slot_names[i],
                      (uint32_t)sizeof(view->slot_names[i]),
                      vcl.scan.names[idx]);
            text_copy(view->page_names[i],
                      (uint32_t)sizeof(view->page_names[i]),
                      vcl.scan.names[idx]);
        }
    }
    if (ui_selected_file() < vcl.scan.count) {
        text_copy(view->file_name, (uint32_t)sizeof(view->file_name),
                  vcl.scan.names[ui_selected_file()]);
    } else if (cfg_name_for_type(view->file_name)) {
        if (vcl.requested_type == VCL_LOG_LOG3G10 &&
            !vcl.cfg_state.names[vcl.requested_type][0])
            text_copy(view->file_name, sizeof(view->file_name), "RED_BASE_to_Rec709_BT1886.cube");
    } else if (vcl.requested_type < VCL_LOG_COUNT && vcl.cfg_valid) {
        text_copy(view->file_name, (uint32_t)sizeof(view->file_name),
                  vcl.cfg_state.names[vcl.requested_type]);
    }
}

static FxResult submit_ui_publish(const FxServiceModule *api)
{
    FxZ63VideoColorView view;
    ui_fill_view(&view);
    return fx_sdk_z63_video_color_ui_publish(&vcl.client, api,
                                             vcl.color_binding, &view);
}

static FxResult submit_ui_poll(const FxServiceModule *api)
{
    return fx_sdk_z63_video_color_ui_poll(&vcl.client, api,
                                          vcl.color_binding);
}

static FxResult submit_photo_publish(const FxServiceModule *api)
{
    FxZ63PhotoLogCache cache;
    zero_bytes(&cache, (uint32_t)sizeof(cache));
    if (!vcl.photo_binding)
        return FX_CAPABILITY;
    /* Invalidate any cache left by a previous release, never publish a LUT. */
    cache.generation = ++vcl.photo_generation;
    return fx_sdk_z63_video_photo_log_publish(&vcl.client, api,
                                               vcl.photo_binding, &cache);
}

static int retryable_io(FxResult result)
{
    return result == FX_IO || result == FX_BUSY || result == FX_INTERRUPTED ||
           result == FX_TIMEOUT || result == FX_INTEGRITY;
}

/* A pending or exhausted write still owns the newest complete record. */
static int unsaved_cfg(void)
{
    return vcl.cfg_valid && !vcl.cfg_write_blocked && (vcl.ui_save_wanted || vcl.save_failures);
}

static void request_save(void)
{
    vcl.ui_save_wanted = 1u;
    vcl.save_failures = 0u;
    vcl.ui_save_retry_at = 0u;
}

static void save_result(const FxServiceModule *api, FxResult result)
{
    vcl.ui_save_wanted = 0u;
    vcl.ui_dirty = 1u;
    if (result == FX_OK) {
        vcl.save_failures = 0u;
    } else if (++vcl.save_failures <= VCL_IO_RETRIES && retryable_io(result)) {
        vcl.ui_save_wanted = 1u;
        vcl.ui_save_retry_at = api->time_ms + (VCL_MENU_RETRY_MS << (vcl.save_failures - 1u));
    }
}

static FxResult submit_cfg_write(const FxServiceModule *api)
{
    FxZ63CardConfigRecord rec;
    zero_bytes(&rec, (uint32_t)sizeof(rec));
    rec.path = FX_Z63_CARD_CONFIG_PATH_LUT_CFG;
    rec.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
    ui_ensure_cfg();
    if (vcl_lut_cfg_build(rec.record, &vcl.cfg_state) != 0)
        return FX_ARGUMENT;
    return fx_sdk_z63_card_config_write(&vcl.client, api,
                                        vcl.config_binding, &rec);
}

static FxResult submit_ui_phase(const FxServiceModule *api, uint32_t phase)
{
    switch (phase) {
    case VCL_UI_PHASE_POLL:
        return submit_ui_poll(api);
    case VCL_UI_PHASE_PUBLISH:
        return submit_ui_publish(api);
    case VCL_UI_PHASE_QUERY_FORMAT:
        return fx_sdk_z63_video_tone_get(&vcl.client, api, vcl.tone_binding,
                                         FX_Z63_TONE_KEY_FILE_TYPE);
    case VCL_UI_PHASE_DIAG:
        return submit_diag_report(api);
    default:
        return FX_ARGUMENT;
    }
}



static int is_cleanup_step(uint32_t step)
{
    return step >= VCL_STEP_CLEAN_FILE && step <= VCL_STEP_SET_STOCK_TONE;
}

static void reset_runtime(const FxServiceModule *api)
{
    zero_bytes(&vcl, (uint32_t)sizeof(vcl));
    (void)vcl_alias_load(0, 0u);
    grid.active = VCL_LUT3D_INACTIVE;
    vcl.grid_log = vcl.queued_log = VCL_LOG_COUNT;
    vcl.owner = api->owner;
    vcl.generation = api->generation;
    vcl.requested_type = VCL_LOG_NLOG;
    vcl.stock_tone_target = UINT32_MAX;
    vcl.step = VCL_STEP_OPEN_COLOR;
    vcl.lut_bulk_ok = 1u;
    for (uint32_t i = 0u; i < VCL_LOG_COUNT; ++i) {
        vcl.ui_file_idx[i] = VCL_LUT3D_FILE_OFF;
        vcl.ui_slots[i] = VCL_LUT3D_OFF;
    }
    vcl_lut_scan_reset(&vcl.scan);
}

static void request_cleanup(int from_action)
{
    vcl.armed = 0u;
    vcl.cycle_requested = 1u;
    vcl.cleanup_needed = 1u;
    if (from_action &&
        (vcl.legacy_gate_on || vcl.dirty_curve || vcl.dirty_tone ||
         vcl.dirty_va))
        vcl.force_restore = 1u;
}

static void start_cleanup(void)
{
    if (!vcl.ready) {
        vcl.cleanup_needed = 0u;
        vcl.cycle_requested = 0u;
        vcl.force_restore = 0u;
        vcl.dirty_tone = 0u;
        vcl.dirty_curve = 0u;
        vcl.dirty_va = 0u;
        vcl.tone_attempted = 0u;
        vcl.curve_attempted = 0u;
        vcl.va_attempted = 0u;
        if (vcl.stopping) {
            vcl.stopped = 1u;
            vcl.step = VCL_STEP_STOPPED;
        }
        return;
    }
    if (!vcl.file_handle && !vcl.ui_dir_handle && !vcl.va_saved_valid &&
        !vcl.dirty_tone && !vcl.dirty_curve &&
        !vcl.dirty_va && !vcl.tone_attempted && !vcl.curve_attempted &&
        !vcl.va_attempted && !vcl.force_restore) {
        vcl.cleanup_needed = 0u;
        vcl.cleaning = 1u;
        vcl.step = VCL_STEP_CLEAN_DONE;
        return;
    }
    vcl.cleaning = 1u;
    vcl.cleanup_needed = 0u;
    vcl.cleanup_retry = 0u;
    if (vcl.file_handle || vcl.ui_dir_handle)
        vcl.step = VCL_STEP_CLEAN_FILE;
    else
        vcl.step = VCL_STEP_CLEAN_RESTORE;
}

static vcl_va_state va_snapshot(void)
{
    vcl_va_state state;
    zero_bytes(&state, (uint32_t)sizeof(state));
    state.master = 1u;
    state.allowed_mask = VCL_ITEM51_ALLOW_LOG_ALL;
    state.log_type_ok = 1u;
    state.log_type = vcl.requested_type;
    state.view_assist_selected = vcl.va_read_ok &&
        vcl.va_mode == VCL_VA_ON ? 1u : 0u;
    state.lut3d_selected = vcl.lut_ready ? 1u : 0u;
    state.lut3d_active = vcl.lut_ready ? 1u : 0u;
    state.lut3d_route = vcl.cfg_valid && vcl.cfg_state.route < VCL_VA_MODE_COUNT ?
        vcl.cfg_state.route : VCL_LUT3D_ROUTE_DEFAULT;
    state.lut3d_strength = vcl.cfg_valid ?
        vcl.cfg_state.strength : VCL_LUT3D_STRENGTH_DEFAULT;
    state.lut3d_kind_mask = lut_kind_mask();
    state.native_va = vcl.va_mode;
    state.native_va_ok = vcl.va_read_ok ? 1 : 0;
    state.va_index = 0u;
    state.va_variant = 0u;
    return state;
}

/* Empty names mean Auto. Never replace a per-Log user choice on disk. */
static const char *restore_name(uint32_t lt)
{
    if (lt == VCL_LOG_NLOG) return "n-log_bt2020_to_rec709_bt1886_size_33.cube";
    if (lt == VCL_LOG_SLOG3) return "slog3sgamut3.cinetolc-709.cube";
    return "red_base_to_rec709_bt1886.cube";
}

static int preview_enabled(void)
{
    return !vcl.cfg_valid || vcl.cfg_state.route != VCL_VA_MODE_OFF;
}

static int cfg_name_for_type(char name[VCL_CFG_NAME_MAX])
{
    if (!vcl.cfg_valid || vcl.requested_type >= VCL_LOG_COUNT)
        return 0;
    if (!preview_enabled()) return 0;
    const char *raw = vcl.cfg_state.names[vcl.requested_type];
    if (!raw[0] && (vcl.auto_mask & (1u << vcl.requested_type)))
        raw = restore_name(vcl.requested_type);
    uint32_t n = text_length(raw);
    if (!n || n >= VCL_CFG_NAME_MAX)
        return 0;
    copy_bytes(name, raw, n + 1u);
    return vcl_lut_cfg_relative_valid(name, VCL_CFG_NAME_MAX);
}

static const char *relative_lut_prefix(uint32_t type)
{
    if (type == VCL_LOG_NLOG)
        return "LUTS\\NLOG\\";
    if (type == VCL_LOG_SLOG3)
        return "LUTS\\SLOG3\\";
    if (type == VCL_LOG_LOG3G10)
        return "LUTS\\LOG3G10\\";
    return NULL;
}

static int ui_name_equal(const char *a, const char *b);
static int build_lut_path(const char *name)
{
    if (vcl.requested_type == VCL_LOG_LOG3G10 &&
        ui_name_equal(name, restore_name(VCL_LOG_LOG3G10)))
        name = "RED_BASE_to_Rec709_BT1886.cube";
    const char *full_prefix = vcl_lut3d_log_prefix(vcl.requested_type);
    const char *rel_prefix = relative_lut_prefix(vcl.requested_type);
    uint32_t name_len = text_length(name);
    uint32_t full_prefix_len = text_length(full_prefix);
    uint32_t rel_prefix_len = text_length(rel_prefix);
    if (!full_prefix || !rel_prefix || name_len == 0u ||
        full_prefix_len + name_len >= VCL_LUT3D_PATH_MAX ||
        rel_prefix_len + name_len >= sizeof(vcl.file_name))
        return 0;
    char full[VCL_LUT3D_PATH_MAX];
    copy_bytes(full, full_prefix, full_prefix_len);
    copy_bytes(full + full_prefix_len, name, name_len + 1u);
    if (!vcl_lut3d_path_valid(full) &&
        !(name[0] != '.' &&
          vcl_lut_cfg_relative_valid(name, VCL_CFG_NAME_MAX)))
        return 0;
    copy_bytes(vcl.file_name, rel_prefix, rel_prefix_len);
    copy_bytes(vcl.file_name + rel_prefix_len, name, name_len + 1u);
    return 1;
}

static int plan_matches(const VclLutPlan *plan)
{
    return plan->size && plan->route == vcl.cfg_state.route &&
           plan->strength == vcl.cfg_state.strength &&
           plan->kind == ((lut_kind_mask() >> vcl.requested_type) & 1u);
}

static int compile_curve_plan(void)
{
    vcl.has_curve = 0u;
    vcl.has_va = 0u;
    vcl.va_stage = 0u;
    vcl.plan_stock = 0u;
    vcl.plan_failed = 0u;
    vcl.commit_type = vcl.requested_type;
    vcl.curve_type = vcl.requested_type;
    vcl.curve = 0;
    if (vcl.requested_type >= VCL_LOG_COUNT) {
        vcl.plan_failed = 1u;
        vcl.log_error = VCL_LOG_ERR_FORMAT;
        return 0;
    }
    uint32_t route = vcl.cfg_valid ? vcl.cfg_state.route :
                                      VCL_LUT3D_ROUTE_DEFAULT;
    if (route >= VCL_VA_MODE_COUNT) {
        vcl.ui_lut_error = VCL_LUT3D_ERR_INSTALL;
        vcl.plan_failed = 1u;
        vcl.log_error = VCL_LOG_ERR_INSTALL;
        return 0;
    }
    uint32_t strength = vcl.cfg_valid ? vcl.cfg_state.strength :
                                        VCL_LUT3D_STRENGTH_DEFAULT;
    if (strength != VCL_LUT3D_STRENGTH_100 &&
        strength != VCL_LUT3D_STRENGTH_75 &&
        strength != VCL_LUT3D_STRENGTH_50 &&
        strength != VCL_LUT3D_STRENGTH_25)
        strength = VCL_LUT3D_STRENGTH_DEFAULT;
    int monitor = route == VCL_VA_MODE_MONITOR;
    VclLutPlan *plan = &vcl.plans[vcl.requested_type];
    int cached = vcl.lut_ready && plan_matches(plan);
    int lut_ok = cached || (vcl.lut_ready && vcl.grid_log == vcl.requested_type &&
                            vcl_lut3d_active(&grid));
    if (lut_ok && !cached)
        plan->size = 0u;

    uint32_t key = vcl_log_tone_key(vcl.file_type);
    if (!key) {
        vcl.plan_failed = 1u;
        vcl.log_error = VCL_LOG_ERR_FORMAT;
        return 0;
    }
    vcl.tone_key = key;

    uint32_t curve_type = vcl.requested_type;
    uint32_t expected = curve_type == VCL_LOG_NLOG
        ? (uint32_t)VCL_LOG_TONE_NLOG
        : vcl_log_expected_tone(vcl.file_type, curve_type);
    int need_custom = curve_type != VCL_LOG_NLOG;
    if (need_custom &&
        (expected == UINT32_MAX ||
         !vcl_log_tone_gate(vcl.file_type, expected) ||
         !vcl_log_custom_allowed(vcl.file_type, expected, curve_type) ||
         vcl_log_selected_type(1u, 1, curve_type, vcl.file_type,
                               1, expected) != curve_type)) {
        vcl.plan_failed = 1u;
        vcl.log_error = VCL_LOG_ERR_FORMAT;
        return 0;
    }
    vcl.expected_tone = expected;

    if (need_custom) {
        vcl_log_curve_choice choice;
        if (!vcl_log_curve_select(curve_type, NULL, NULL, &choice) ||
            !choice.custom || !choice.curve) {
            vcl.ui_lut_error = VCL_LUT3D_ERR_INSTALL;
            vcl.plan_failed = 1u;
            vcl.log_error = VCL_LOG_ERR_CURVE;
            return 0;
        }
        vcl.curve = choice.curve;
        vcl.has_curve = 1u;
        vcl.curve_type = curve_type;
        vcl.commit_type = curve_type;
        zero_bytes(vcl.curve_name, (uint32_t)sizeof(vcl.curve_name));
        if (choice.name) {
            uint32_t n = text_length(choice.name);
            if (n >= (uint32_t)sizeof(vcl.curve_name))
                n = (uint32_t)sizeof(vcl.curve_name) - 1u;
            copy_bytes(vcl.curve_name, choice.name, n);
        }
    }

    vcl.va = va_snapshot();
    vcl.va_active = monitor && lut_ok ? 1u : 0u;
    /* Port gates built-in preview on native View Assist. Only an external
     * monitor LUT may temporarily enable it on the user's behalf. */
    /* Both explicit Off and external preview own the native setting. */
    if ((!monitor || vcl.va_active) && !vcl.va_read_ok) {
        vcl.log_error = VCL_LOG_ERR_TONE;
        return 0;
    }
    if (vcl.va_active || (monitor && need_custom)) {
        uint32_t kind = vcl_va_effective_kind(&vcl.va, vcl.requested_type);
        if (cached && vcl.va_active) {
            copy_bytes(vcl.va_record, plan->record, VCL_VA_RECORD_BYTES);
        } else if (!vcl_va_build_record(vcl.va_active ? &grid : NULL, strength,
                                        vcl.requested_type, kind, 0, vcl.va_record)) {
            vcl.ui_lut_error = VCL_LUT3D_ERR_INSTALL;
            vcl.plan_failed = 1u;
            vcl.log_error = VCL_LOG_ERR_INSTALL;
            return 0;
        }
        vcl.va_stage = 1u;
        vcl.has_va = 1u;
    }
    vcl.cache_invalid = vcl_va_cache_invalidate_value();
    if (vcl_va_table_cache_valid(vcl.cache_invalid, 0u) ||
        vcl_va_table_cache_valid(vcl.cache_invalid, 1u)) {
        vcl.ui_lut_error = VCL_LUT3D_ERR_INSTALL;
        vcl.plan_failed = 1u;
        vcl.log_error = VCL_LOG_ERR_INSTALL;
        return 0;
    }
    if (vcl.requested_type == VCL_LOG_NLOG && !vcl.has_va &&
        !vcl.has_curve && !vcl.ui_log_selected && (monitor || vcl.tone != VCL_LOG_TONE_NLOG)) {
        vcl.plan_stock = 1u;
        vcl.log_error = VCL_LOG_ERR_NONE;
        return 0;
    }
    if (lut_ok && !cached) {
        if (vcl.va_active)
            copy_bytes(plan->record, vcl.va_record, VCL_VA_RECORD_BYTES);
        plan->route = route;
        plan->strength = strength;
        plan->kind = (lut_kind_mask() >> vcl.requested_type) & 1u;
        plan->size = vcl_lut3d_size(&grid);
    }
    vcl.log_error = VCL_LOG_ERR_NONE;
    return 1;
}

static FxResult submit_file_call(const FxServiceModule *api, uint32_t op)
{
    FxFileRequest request;
    zero_bytes(&request, (uint32_t)sizeof(request));
    request.handle = vcl.file_handle;
    if (op == FX_FILE_READ)
        request.bytes = VCL_LUT_READ_CHUNK;
    else if (op != FX_FILE_CLOSE)
        return FX_ARGUMENT;
    return fx_sdk_platform(&vcl.client, api, FX_BIND_CALL,
                           vcl.file_binding, op, 0u, &request,
                           (uint32_t)sizeof(request));
}

static FxResult submit_lut_read(const FxServiceModule *api)
{
    if (vcl.lut_bulk_ok) {
        FxFileModuleRequest req;
        zero_bytes(&req, (uint32_t)sizeof(req));
        req.handle = vcl.file_handle;
        req.address = (uint64_t)(uintptr_t)scratch.bytes;
        req.bytes = (uint32_t)sizeof(scratch.bytes);
        req.reserved = 0u;
        vcl.lut_bulk_in_flight = 1u;
        return fx_sdk_platform(&vcl.client, api, FX_BIND_CALL,
                               vcl.file_binding, FX_FILE_READ_MODULE, 0u,
                               &req, (uint32_t)sizeof(req));
    }
    vcl.lut_bulk_in_flight = 0u;
    return submit_file_call(api, FX_FILE_READ);
}

static FxResult submit_stage_curve(const FxServiceModule *api)
{
    FxZ63VideoColorCurve curve;
    zero_bytes(&curve, (uint32_t)sizeof(curve));
    curve.type = vcl.curve_type;
    curve.curve_kind = FX_Z63_VIDEO_COLOR_CURVE_CUSTOM;
    curve.name_kind = FX_Z63_VIDEO_COLOR_NAME_STOCK;
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_COLOR_POINTS; ++i)
        curve.curve[i] = vcl.curve ? vcl.curve[i] : 0u;
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_COLOR_NAME_BYTES; ++i)
        curve.name[i] = vcl.curve_name[i];
    return fx_sdk_z63_video_color_stage_curve(&vcl.client, api,
                                              vcl.color_binding, &curve);
}

static FxResult submit_stage_va(const FxServiceModule *api)
{
    FxZ63VideoColorViewAssist record;
    zero_bytes(&record, (uint32_t)sizeof(record));
    record.log_type = vcl.requested_type;
    copy_bytes(record.record, vcl.va_record, VCL_VA_RECORD_BYTES);
    return fx_sdk_z63_video_color_stage_view_assist(&vcl.client, api,
                                                    vcl.color_binding,
                                                    &record);
}

static FxResult submit_commit(const FxServiceModule *api)
{
    FxZ63VideoColorCommit commit;
    zero_bytes(&commit, (uint32_t)sizeof(commit));
    commit.file_type = vcl.file_type;
    commit.log_type = vcl.commit_type;
    commit.tone = FX_Z63_VIDEO_COLOR_TONE_LOG;
    commit.expected_generation = vcl.color_generation;
    return fx_sdk_z63_video_color_commit(&vcl.client, api,
                                         vcl.color_binding, &commit);
}

static FxResult submit_display_config(const FxServiceModule *api)
{
    FxZ63LogDisplayConfig config;
    zero_bytes(&config, (uint32_t)sizeof(config));
    config.selected = vcl.requested_type;
    const char *label = vcl.requested_type == VCL_LOG_SLOG3 ? "S-Log3" :
                                                             "Log3G10";
    uint32_t n = text_length(label) + 1u;
    /* File-type slots are per codec. Only H.265 10-bit carries a custom
     * curve. Keep the separate ProRes donor and its 422 grades on N-Log. */
    copy_bytes(config.label[0], "N-Log", sizeof "N-Log");
    copy_bytes(config.label[1], label, n);
    return fx_sdk_z63_video_log_display_config(&vcl.client, api,
                                               vcl.display_binding, &config);
}

static void begin_lut_or_compile(void);

/* LUT.CFG has been read. A read of its own ends here: the menu shows the saved
 * choices, and the current video format does not matter. */
/* An N-Log LUT counts as a choice too, although N-Log itself is the camera's
 * own curve and leaves `armed` clear. */
static int nlog_lut_wanted(void)
{
    char name[VCL_CFG_NAME_MAX];
    return vcl.requested_type == VCL_LOG_NLOG && vcl.cfg_valid &&
           (!preview_enabled() || cfg_name_for_type(name));
}

static uint32_t saved_log(void)
{
    return vcl.cfg_valid ? vcl.cfg_state.flags >> VCL_CFG_LOG_SHIFT : VCL_LOG_NLOG;
}

static void take_pending_lut(void);
static void ui_refresh_selection(void);

static void cfg_read_result(const FxServiceModule *api, FxResult result)
{
    vcl.cfg_retry_at = 0u;
    if (retryable_io(result)) {
        if (++vcl.cfg_failures <= VCL_IO_RETRIES)
            vcl.cfg_retry_at = api->time_ms + (VCL_MENU_RETRY_MS << (vcl.cfg_failures - 1u));
        note_diag(vcl.step, (int32_t)result, vcl.cfg_retry_at != 0u);
    } else {
        vcl.cfg_failures = 0u;
    }
    vcl.ui_dirty = 1u;
}

static void cfg_done(void)
{
    /* Close first, then give menu polling a turn during the backoff. */
    if (vcl.cfg_retry_at) {
        vcl.cfg_read = vcl.cfg_only = 0u;
        vcl.step = VCL_STEP_IDLE;
        return;
    }
    if (!vcl.cfg_write_blocked) {
        take_pending_lut();
        if (vcl.ui_scan_done) {
            ui_refresh_selection();
            vcl.menu_file_list_dirty = VCL_FILE_LISTS;
            vcl.menu_file_list_offset = 0u;
        }
    }
    if (!vcl.cfg_only) {
        begin_lut_or_compile();
        return;
    }
    vcl.cfg_only = 0u;
    vcl.menu_sub_upd_mask = (1u << VCL_SUB_COUNT) - 1u;
    vcl.ui_dirty = 1u;
    vcl.step = VCL_STEP_IDLE;
    /* N-Log is the camera's own setting and outlives the power switch, so the
     * LUT saved with it comes back too. The menu names it either way. */
    if (vcl.legacy_gate_on && !vcl.cycle_requested && (saved_log() || nlog_lut_wanted()) && !vcl.resumed) {
        vcl.resumed = 1u;       /* once: a file that fails is not tried again */
        vcl.resume = 1u;
        vcl.cycle_requested = 1u;
    }
}

static void begin_lut_or_compile(void)
{
    char name[VCL_CFG_NAME_MAX];
    if (vcl.requested_type >= VCL_LOG_COUNT) {
        vcl.step = VCL_STEP_COMPILE;
        return;
    }
    int has_lut = cfg_name_for_type(name) && build_lut_path(name);
    if (!vcl.ui_scan_done && !vcl.scan_error)
        vcl.ui_scan_wanted = 1u;
    /* Only the derived tables are retained per Log. The large grid is shared. */
    VclLutPlan *plan = &vcl.plans[vcl.requested_type];
    int reusable = has_lut && ui_name_equal(plan->name, name) &&
        (plan_matches(plan) || (vcl.grid_log == vcl.requested_type && vcl_lut3d_active(&grid)));
    if (vcl.lut_ready && !reusable) {
        vcl.lut_ready = 0u;
        vcl.lut_load_done = 0u;
    }
    if (has_lut && !vcl.lut_ready && !vcl.lut_load_done) {
        if (reusable) {
            vcl.lut_ready = 1u;
            vcl.lut_load_done = 1u;
            vcl.lut_load_pending = 0u;
            vcl.ui_lut_error = 0;
            vcl.step = VCL_STEP_COMPILE;
            return;
        }
        plan->size = 0u;
        plan->name[0] = 0;
        int same_log = (vcl.applied_type == vcl.requested_type &&
                        vcl.applied_type != VCL_LOG_NLOG);
        if (!vcl.candidate && !same_log && !vcl.lut_load_pending) {
            /* Monitor/Off route across a Log curve switch: commit the Log
             * curve FIRST immediately so the badge updates without stalling,
             * then bulk-load the .cube and refresh View Assist.
             * When already on the target Log curve (switching .cube LUTs),
             * load the .cube first and commit ONCE with VA staged so
             * s_va_active never drops to VA_NONE between commits. */
            vcl.lut_load_pending = 1u;
            vcl.step = VCL_STEP_COMPILE;
            return;
        }
        /* Bulk-read the configured .cube directly via
         * FX_FILE_READ_MODULE without waiting for the 32-file dir scan. */
        vcl.lut_failed = 0u;
        vcl.lut_bytes_read = 0u;
        vcl.lut_bulk_in_flight = 0u;
        vcl.step = VCL_STEP_LUT_OPEN;
        return;
    }
    vcl.step = VCL_STEP_COMPILE;
}

static FxResult submit_dir_open(const FxServiceModule *api)
{
    char path[64];
    text_copy(path, sizeof(path), ui_log_dir(vcl.ui_scan_log));
    if (vcl.scan_folder) {
        uint32_t n = text_length(path);
        path[n++] = '\\';
        text_copy(path+n, sizeof(path)-n, vcl.folders.names[vcl.scan_folder - 1u]);
    }
    return fx_sdk_platform(&vcl.client, api, FX_BIND_CALL,
                           vcl.file_binding, FX_FILE_DIRECTORY_OPEN, 0u,
                           path, text_length(path) + 1u);
}

static FxResult submit_dir_next(const FxServiceModule *api)
{
    return fx_sdk_platform(&vcl.client, api, FX_BIND_CALL,
                           vcl.file_binding, FX_FILE_DIRECTORY_NEXT,
                           vcl.ui_dir_handle, 0, 0u);
}

static FxResult submit_dir_close(const FxServiceModule *api)
{
    return fx_sdk_platform(&vcl.client, api, FX_BIND_CALL,
                           vcl.file_binding, FX_FILE_DIRECTORY_CLOSE,
                           vcl.ui_dir_handle, 0, 0u);
}

static void reset_scan(void)
{
    vcl.menu_file_drain = VCL_FILE_LISTS;
    vcl.ui_scan_log = vcl.requested_type;
    vcl.ui_scan_done = vcl.ui_scan_wanted = 0u;
    vcl.scan_retry_at = vcl.scan_retries = 0u;
    vcl.scan_error = FX_OK;
    vcl.ui_page = vcl.scan.count = 0u;
    vcl.ui_file_idx[vcl.requested_type] = VCL_LUT3D_FILE_OFF;
    vcl.ui_slots[vcl.requested_type] = VCL_LUT3D_OFF;
    vcl.menu_file_list_dirty = VCL_FILE_LISTS;
    vcl.menu_file_list_offset = 0u;
}

static void start_scan(void)
{
    vcl.ui_scan_wanted = 0u;
    vcl.scan_retry_at = 0u;
    vcl.scan_default = 0u;
    vcl.scan_folder = vcl.folders.count = 0u;
    vcl.scan_error = FX_OK;
    vcl.ui_dir_entries = 0u;
    vcl_lut_scan_reset(&scratch.scan);
    vcl.step = VCL_STEP_DIR_OPEN;
}

static int ui_name_equal(const char *a, const char *b)
{
    if (!a || !b)
        return 0;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void ui_refresh_selection(void)
{
    if (vcl.requested_type >= VCL_LOG_COUNT)
        return;
    const char (*names)[64] = 0;
    uint32_t count = active_list_source(vcl.requested_type, &names);
    uint32_t found = VCL_LUT3D_FILE_OFF;
    if (vcl.cfg_valid) {
        const char *want = vcl.cfg_state.names[vcl.requested_type];
        if (want[0]) {
            for (uint32_t i = 0u; i < count; ++i) {
                if (ui_name_equal(names[i], want)) {
                    found = i;
                    break;
                }
            }
        }
    }
    vcl.ui_file_idx[vcl.requested_type] = found;
    vcl.ui_slots[vcl.requested_type] = found < count ?
        found % VCL_LUT3D_SLOTS : VCL_LUT3D_OFF;
}

static int gate_coming(void)
{
    return vcl.gate_set_pending && vcl.gate_target;
}

/* A choice in one of the plugin's own rows asks for the feature, which is off
 * on a new card. Only picking S-Log3 or Log3G10 used to switch it on, so with
 * N-Log every row jumped back. */
static void gate_ask(void)
{
    if (vcl.legacy_gate_on || vcl.stopping || !vcl.gate_value_ready)
        return;
    vcl.gate_set_pending = 1u;
    vcl.gate_target = 1u;
}

static void begin_reconcile(void)
{
    if (!vcl.legacy_gate_on && !gate_coming()) {
        vcl.cycle_requested = 0u;
        return;
    }
    vcl.cycle_requested = 1u;
    if (vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va ||
        vcl.applied_type != VCL_LOG_NLOG) {
        vcl.cleanup_needed = 1u;
        vcl.force_restore = 1u;
        vcl.cleaning = 0u;
    }
}

static void menu_file_list(VclList *list, uint32_t which)
{
    vcl_menu_list(list, which, vcl.scan.names,
                  active_list_source(vcl.requested_type, 0), ui_selected_file());
}

static uint32_t menu_sub_current_value(uint32_t which)
{
    switch (which) {
    case VCL_SUB_AUTO: return preview_enabled() ? 1u : 0u;
    case VCL_SUB_FILE:
    case VCL_SUB_LOOK: {
        VclList list;
        menu_file_list(&list, which);
        return list.selected;
    }
    default:
        return 0u;
    }
}

static void apply_lut_file_index(uint32_t idx)
{
    if (vcl.requested_type >= VCL_LOG_COUNT)
        return;
    const char (*names)[64] = 0;
    uint32_t count = active_list_source(vcl.requested_type, &names);
    ui_ensure_cfg();
    if (preview_enabled() && (idx < count || (vcl.auto_mask & (1u << vcl.requested_type))) && !vcl.candidate) {
        vcl.candidate = 1u;
        vcl.candidate_log = vcl.requested_type;
        text_copy(vcl.prior_name, VCL_CFG_NAME_MAX, vcl.cfg_state.names[vcl.requested_type]);
    }
    /* The whole field: a record with leftovers of a longer name behind the
     * end is refused, and the choice would never be saved. */
    zero_bytes(vcl.cfg_state.names[vcl.requested_type], VCL_CFG_NAME_MAX);
    if (idx >= count) {
        vcl.ui_file_idx[vcl.requested_type] = VCL_LUT3D_FILE_OFF;
        vcl.ui_slots[vcl.requested_type] = VCL_LUT3D_OFF;
    } else {
        text_copy(vcl.cfg_state.names[vcl.requested_type],
                  VCL_CFG_NAME_MAX, names[idx]);
        vcl.ui_file_idx[vcl.requested_type] = idx;
        vcl.ui_slots[vcl.requested_type] = idx % VCL_LUT3D_SLOTS;
    }
    vcl.lut_ready = 0u;
    vcl.lut_load_pending = 0u;
    vcl.lut_bg_loading = 0u;
    vcl.lut_load_done = 0u;
    vcl.plans[vcl.requested_type].size = 0u;
    vcl.plans[vcl.requested_type].name[0] = 0;
    vcl.lut_bytes_read = 0u;
    vcl.lut_bulk_in_flight = 0u;
    vcl.ui_lut_error = 0;
    if (!vcl.candidate) request_save();
    vcl.ui_dirty = 1u;
    vcl.menu_file_list_dirty = VCL_FILE_LISTS;
    vcl.menu_file_list_offset = 0u;
}

/* A click proposes a name. Publish it after the VA transaction. */
static void resolve_candidate(int ok)
{
    if (!vcl.candidate) return;
    uint32_t lt = vcl.candidate_log;
    vcl.candidate = 0u;
    if (ok) {
        request_save();
    } else {
        zero_bytes(vcl.cfg_state.names[lt], VCL_CFG_NAME_MAX);
        text_copy(vcl.cfg_state.names[lt], VCL_CFG_NAME_MAX, vcl.prior_name);
        vcl.lut_ready = 0u;
        vcl.plans[lt].size = 0u;
        vcl.plans[lt].name[0] = 0;
        if (!vcl.ui_lut_error) vcl.ui_lut_error = VCL_LUT3D_ERR_INSTALL;
    }
    ui_refresh_selection();
    vcl.menu_sub_upd_mask |= VCL_FILE_LISTS;
    vcl.menu_file_list_dirty = VCL_FILE_LISTS;
    vcl.menu_file_list_offset = 0u;
    vcl.ui_dirty = 1u;
}

static void apply_lut_selection(uint32_t arg)
{
    if (arg == VCL_LUT3D_OFF) {
        apply_lut_file_index(UINT32_MAX);
        return;
    }
    uint32_t idx = vcl.ui_page * VCL_LUT3D_SLOTS + arg;
    if (arg < VCL_LUT3D_SLOTS && idx < active_list_source(vcl.requested_type, 0))
        apply_lut_file_index(idx);
}

static void drop_pending_lut(void)
{
    resolve_candidate(0);
    vcl.ui_select_lut_pending = 0u;
    vcl.ui_select_file_pending = 0u;
}

/* LUT.CFG has been looked at: now a choice made before that can go in. */
static void take_pending_lut(void)
{
    if (vcl.ui_select_lut_pending) {
        vcl.ui_select_lut_pending = 0u;
        apply_lut_selection(vcl.ui_select_lut_arg);
    }
    if (vcl.ui_select_file_pending) {
        uint32_t idx = vcl.ui_select_file_idx;
        vcl.ui_select_file_pending = 0u;
        /* The list can be empty again by now; that is not "no LUT". */
        if (idx == UINT32_MAX || idx < active_list_source(vcl.requested_type, 0))
            apply_lut_file_index(idx);
    }
}

/* A file picked in the menu list, UINT32_MAX for none. */
static void choose_lut_file(uint32_t idx)
{
    if (idx != UINT32_MAX)
        gate_ask();
    if (!vcl.legacy_gate_on && !gate_coming()) {
        vcl.diag_rej = 1u; /* gate_off */
        vcl.diag_dirty = 1u;
        vcl.menu_file_list_dirty = VCL_FILE_LISTS;  /* show the kept choice again */
        vcl.menu_file_list_offset = 0u;
        return;
    }
    if (!vcl.cfg_read) {
        /* Not before LUT.CFG was read: the record would start from defaults
         * and the save would replace every other choice in the file. */
        vcl.ui_select_file_pending = 1u;
        vcl.ui_select_file_idx = idx;
        vcl.cycle_requested = 1u;
        vcl.ui_dirty = 1u;
        return;
    }
    apply_lut_file_index(idx);
    begin_reconcile();
}

static void fail_to_stock(int32_t log_err, int32_t lut_err)
{
    resolve_candidate(0);
    vcl.save_log = 0u;
    if (log_err)
        vcl.log_error = log_err;
    if (lut_err)
        vcl.ui_lut_error = lut_err;
    vcl.armed = 0u;
    vcl.requested_type = VCL_LOG_NLOG;
    if (vcl.ui_scan_log != vcl.requested_type) reset_scan();
    vcl.menu_value = VCL_LOG_NLOG;
    vcl.cycle_requested = 0u;
    vcl.cleanup_needed = 1u;
    vcl.force_restore = 1u;
    vcl.cleaning = 0u;
    vcl.gate_off_after_cleanup = 0u;
    /* Revert menu row back to N-Log so it never stays on an unapplied choice,
     * without disabling the plugin gate bit on a single failed apply. */
    vcl.menu_update_pending = 1u;
    vcl.curve_active = 0u;
    vcl.ui_dirty = 1u;
    vcl.diag_dirty = 1u;
}

static FxResult submit_step(const FxServiceModule *api, uint32_t step)
{
    switch (step) {
    case VCL_STEP_OPEN_COLOR:
        return fx_sdk_open(&vcl.client, api, FX_Z63_VIDEO_COLOR_BINDING,
                           FX_Z63_VIDEO_COLOR_VERSION);
    case VCL_STEP_OPEN_TONE:
        return fx_sdk_open(&vcl.client, api, FX_Z63_VIDEO_TONE_BINDING,
                           FX_Z63_VIDEO_TONE_VERSION);
    case VCL_STEP_OPEN_PHOTO:
        return fx_sdk_open(&vcl.client, api, FX_Z63_VIDEO_PHOTO_LOG_BINDING,
                           FX_Z63_VIDEO_PHOTO_LOG_VERSION);
    case VCL_STEP_OPEN_DISPLAY:
        return fx_sdk_open(&vcl.client, api, FX_Z63_VIDEO_LOG_DISPLAY_BINDING,
                           FX_Z63_VIDEO_LOG_DISPLAY_VERSION);
    case VCL_STEP_OPEN_CONFIG:
        return fx_sdk_open(&vcl.client, api, FX_Z63_CARD_CONFIG_BINDING,
                           FX_Z63_CARD_CONFIG_VERSION);
    case VCL_STEP_OPEN_FILE:
        return fx_sdk_open(&vcl.client, api, FX_Z63_FILE_BINDING,
                           FX_Z63_FILE_VERSION);
    case VCL_STEP_COLOR_STATUS:
    case VCL_STEP_STATUS_AFTER:
        return fx_sdk_z63_video_color_status(&vcl.client, api,
                                             vcl.color_binding);
    case VCL_STEP_DISPLAY_CONFIG:
        return submit_display_config(api);
    case VCL_STEP_DISPLAY_COMMIT:
        return fx_sdk_z63_video_log_display_commit(&vcl.client, api,
                                                   vcl.display_binding);
    case VCL_STEP_PUBLISH_PHOTO:
        return submit_photo_publish(api);
    case VCL_STEP_GET_FILE_TYPE:
    case VCL_STEP_GET_STOCK_FILE_TYPE:
        return fx_sdk_z63_video_tone_get(&vcl.client, api,
                                         vcl.tone_binding,
                                         FX_Z63_TONE_KEY_FILE_TYPE);
    case VCL_STEP_GET_TONE:
        return fx_sdk_z63_video_tone_get(&vcl.client, api,
                                         vcl.tone_binding, vcl.tone_key);
    case VCL_STEP_GET_VA:
        return fx_sdk_z63_video_tone_get(&vcl.client, api,
                                         vcl.tone_binding,
                                         FX_Z63_TONE_KEY_VIEW_ASSIST);
    case VCL_STEP_ALIAS_OPEN:
        return fx_sdk_z63_file_open(&vcl.client, api, vcl.file_binding,
                                    VCL_ALIAS_PATH);
    case VCL_STEP_CFG_OPEN:
        return fx_sdk_z63_file_open(&vcl.client, api, vcl.file_binding,
                                    "LUT.CFG");
    case VCL_STEP_ALIAS_READ:
    case VCL_STEP_CFG_READ:
        return submit_file_call(api, FX_FILE_READ);
    case VCL_STEP_LUT_READ:
        return submit_lut_read(api);
    case VCL_STEP_ALIAS_CLOSE:
    case VCL_STEP_CFG_CLOSE:
    case VCL_STEP_LUT_CLOSE:
    case VCL_STEP_CLEAN_FILE:
        if (step == VCL_STEP_CLEAN_FILE && !vcl.file_handle)
            return submit_dir_close(api);
        return submit_file_call(api, FX_FILE_CLOSE);
    case VCL_STEP_LUT_OPEN:
        return fx_sdk_z63_file_open(&vcl.client, api, vcl.file_binding,
                                    (const char *)vcl.file_name);
    case VCL_STEP_STAGE_CURVE:
        return submit_stage_curve(api);
    case VCL_STEP_STAGE_VA:
        return submit_stage_va(api);
    case VCL_STEP_COMMIT:
        return submit_commit(api);
    case VCL_STEP_APPLY_RESTORE:
    case VCL_STEP_CLEAN_RESTORE:
        return fx_sdk_z63_video_color_restore(&vcl.client, api,
                                              vcl.color_binding);
    case VCL_STEP_CLEAN_PHOTO:
        return fx_sdk_z63_video_photo_log_clear(&vcl.client, api,
                                                vcl.photo_binding);
    case VCL_STEP_CLEAN_DISPLAY:
        return fx_sdk_z63_video_log_display_clear(&vcl.client, api,
                                                  vcl.display_binding);
    case VCL_STEP_SET_VA:
        /* The write can succeed even when its readback is lost. */
        vcl.va_read_ok = 0u;
        /* fall through */
    case VCL_STEP_CLEAN_VA:
        return fx_sdk_z63_video_tone_set(&vcl.client, api, vcl.tone_binding,
                                         FX_Z63_TONE_KEY_VIEW_ASSIST,
                                         vcl.va_target);
    case VCL_STEP_SET_STOCK_TONE:
        if (vcl.stock_tone_target > 2u || !vcl.tone_key)
            return FX_ARGUMENT;
        return fx_sdk_z63_video_tone_set(&vcl.client, api, vcl.tone_binding,
                                         vcl.tone_key,
                                         vcl.stock_tone_target);
    case VCL_STEP_DIR_OPEN:
        return submit_dir_open(api);
    case VCL_STEP_DIR_NEXT:
        return submit_dir_next(api);
    case VCL_STEP_DIR_CLOSE:
        return submit_dir_close(api);
    default:
        return FX_STATE;
    }
}

static int cleanup_should_retry(const FxServiceModule *api, FxResult result,
                                int32_t log_err)
{
    if (result == FX_OK || result == FX_STATE) {
        vcl.cleanup_retry = 0u;
        vcl.cleanup_retry_at = 0u;
        return 0;
    }
    if (log_err)
        vcl.log_error = log_err;
    vcl.curve_active = 0u;
    vcl.ui_dirty = 1u;
    if (vcl.cleanup_retry < 3u) {
        ++vcl.cleanup_retry;
        return 1;
    }
    vcl.cleanup_retry = 0u;
    vcl.cleanup_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
    return 1;
}

static int drop_resume(void)
{
    if (!vcl.resume)
        return 0;
    vcl.resume = 0u;
    vcl.resume_wait = 1u;
    vcl.cycle_requested = 0u;
    vcl.step = VCL_STEP_IDLE;
    return 1;
}

static void finish_apply(void)
{
    resolve_candidate(vcl.lut_ready && vcl.va_active);
    if (vcl.save_log && vcl.cfg_valid && !vcl.cfg_write_blocked &&
        !vcl.log_error && saved_log() != vcl.requested_type) {
        vcl.cfg_state.flags = (vcl.cfg_state.flags & ~VCL_CFG_LOG_MASK) |
                              (vcl.requested_type << VCL_CFG_LOG_SHIFT);
        request_save();
    }
    vcl.save_log = 0u;
    vcl.applied_type = vcl.requested_type;
    vcl.cycle_requested = 0u;
    if (vcl.lut_load_pending && !vcl.lut_ready && !vcl.lut_load_done &&
        vcl.legacy_gate_on && vcl.requested_type < VCL_LOG_COUNT) {
        char name[VCL_CFG_NAME_MAX];
        vcl.lut_load_pending = 0u;
        if (cfg_name_for_type(name) && build_lut_path(name)) {
            vcl.lut_failed = 0u;
            vcl.lut_bytes_read = 0u;
            vcl.lut_bulk_in_flight = 0u;
            vcl.lut_bg_loading = 1u;
            vcl.step = VCL_STEP_LUT_OPEN;
            return;
        }
    }
    vcl.lut_load_pending = 0u;
    vcl.step = VCL_STEP_IDLE;
}

static int menu_open_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK && reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static void menu_retry(const FxServiceModule *api, uint32_t ms)
{
    vcl.menu_phase = VCL_MENU_IDLE;
    vcl.step = VCL_STEP_IDLE;
    vcl.menu_retry_at = api->time_ms + ms;
}

static void menu_row_refused(const FxServiceModule *api, uint32_t row,
                             FxResult result)
{
    note_menu_err((int32_t)result);
    vcl.menu_phase = VCL_MENU_IDLE;
    vcl.step = VCL_STEP_IDLE;
    vcl.menu_row_retry_at[row] = api->time_ms + VCL_MENU_RETRY_MS;
}

static int menu_row_due(const FxServiceModule *api, uint32_t row)
{
    /* S-Log3/Log3G10 are shown directly beside N-Log on 0x117 by Port
     * video_native_pages.c; do not append a duplicate videocol.log row. */
    if (row <= 1u) return 0; /* no duplicate Log or route picker */
    int there = row == 1u ? vcl.menu_va_registered != 0u :
        row == 2u + VCL_SUB_COUNT ? vcl.menu_lut_registered != 0u :
        row == 3u + VCL_SUB_COUNT ? vcl.menu_gate_registered != 0u :
        (vcl.menu_sub_reg_mask & (1u << (row - 2u))) != 0u;
    return !there && api->time_ms >= vcl.menu_row_retry_at[row];
}

static int accept_log_choice(uint32_t wanted)
{
    vcl.resume = vcl.resume_wait = 0u;
    if (wanted >= VCL_LOG_COUNT)
        wanted = VCL_LOG_NLOG;
    uint32_t wanted_armed = wanted == VCL_LOG_NLOG ? 0u : 1u;
    int switching = wanted != vcl.requested_type;
    int same = !switching && wanted_armed == vcl.armed && !vcl.cleaning &&
        !vcl.cleanup_needed &&
        (vcl.cycle_requested ||
         (wanted_armed && vcl.applied_type == wanted) ||
         (!wanted_armed && vcl.step == VCL_STEP_IDLE &&
          !(vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va)));
    if (same) {
        if (!vcl.save_failures || vcl.ui_save_wanted || vcl.cfg_write_blocked || !vcl.cfg_valid)
            return 0;
        request_save();
        return 1;
    }
    if (switching) resolve_candidate(0);
    vcl.save_log = 1u;
    vcl.requested_type = wanted;
    vcl.armed = wanted_armed;
    vcl.ui_log_selected = 1u;
    vcl.menu_value = wanted;
    vcl.m3_sync_valid = 0u;
    vcl.ui_dirty = 1u;
    if (switching || !wanted_armed) {
        drop_pending_lut();     /* it named a file in the other Log's list */
        vcl.lut_ready = 0u;
        vcl.lut_load_pending = 0u;
        vcl.lut_bg_loading = 0u;
        vcl.lut_load_done = 0u;
        vcl.lut_bytes_read = 0u;
        vcl.lut_bulk_in_flight = 0u;
        if (!vcl.ui_save_wanted && (!vcl.cfg_valid || vcl.cfg_legacy || vcl.cfg_write_blocked)) {
            vcl.cfg_valid = 0u;
            vcl.cfg_read = 0u;
            vcl.cfg_legacy = 0u;
            vcl.cfg_migrate = 0u;
        }
        vcl.lut_failed = 0u;
        if (switching) reset_scan();
        vcl.menu_sub_upd_mask = (1u << VCL_SUB_COUNT) - 1u;
    }
    if (vcl.legacy_gate_on)
        vcl.cycle_requested = 1u;
    if (vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va ||
        vcl.applied_type != VCL_LOG_NLOG) {
        vcl.cleanup_needed = 1u;
        vcl.force_restore = 1u;
        vcl.cleaning = 0u;
    }
    return 1;
}

static void invalidate_luts(void)
{
    vcl.lut_ready = vcl.lut_load_done = 0u;
    zero_bytes(vcl.plans, sizeof(vcl.plans));
    vcl_lut3d_clear(&grid);
}

static void ui_reset_all_state(void)
{
    vcl.requested_type = VCL_LOG_NLOG;
    vcl.armed = 0u;
    vcl.ui_log_selected = 0u;
    vcl.save_failures = 0u;
    vcl.cfg_failures = 0u;
    vcl.cfg_retry_at = 0u;
    vcl.save_log = 0u;
    vcl.menu_value = VCL_LOG_NLOG;
    vcl.cfg_valid = 0u;
    vcl.cfg_read = 0u;
    vcl.cfg_legacy = 0u;
    vcl.cfg_migrate = 0u;
    invalidate_luts();
    vcl.lut_failed = 0u;
    vcl.lut_load_pending = 0u;
    vcl.lut_bg_loading = 0u;
    vcl.lut_bytes_read = 0u;
    vcl.lut_bulk_in_flight = 0u;
    reset_scan();
    vcl.menu_sub_upd_mask = (1u << VCL_SUB_COUNT) - 1u;
    for (uint32_t i = 0u; i < VCL_LOG_COUNT; ++i) {
        vcl.ui_file_idx[i] = VCL_LUT3D_FILE_OFF;
        vcl.ui_slots[i] = VCL_LUT3D_OFF;
    }
    vcl.ui_lut_error = 0;
    vcl.log_error = VCL_LOG_ERR_NONE;
    vcl.curve_active = 0u;
    vcl.stock_tone_pending = 0u;
    vcl.stock_tone_target = UINT32_MAX;
    vcl.menu_update_pending = 0u;
    vcl.ui_dirty = 1u;
}

static void handle_ui_command(const FxServiceModule *api,
                              const FxZ63VideoColorCommand *cmd)
{
    (void)api;
    uint32_t arg = cmd->arg0;
    if (cmd->op != FX_Z63_VIDEO_COLOR_UI_REFRESH &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_SCAN &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_PAGE_STEP)
        vcl.resume = vcl.resume_wait = 0u;      /* looking is not choosing */
    if (!vcl.legacy_gate_on && !gate_coming() &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_REFRESH &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_BOOT &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_SAVE &&
        cmd->op != FX_Z63_VIDEO_COLOR_UI_RESTORE) {
        vcl.diag_rej = 1u; /* gate_off */
        vcl.diag_dirty = 1u;
        vcl.ui_dirty = 1u;
        return;
    }
    switch (cmd->op) {
    case FX_Z63_VIDEO_COLOR_UI_SELECT_LOG:
        if (arg >= VCL_LOG_COUNT ||
            !(ui_supported_logs() & (1u << arg))) {
            vcl.diag_rej = 2u; /* bad_log */
            vcl.diag_dirty = 1u;
            vcl.ui_dirty = 1u;
            break;
        }
        if (!accept_log_choice(arg))
            vcl.diag_rej = 3u; /* same */
        else
            vcl.diag_rej = 0u;
        vcl.diag_dirty = 1u;
        vcl.ui_log_selected = 1u;
        if (arg == VCL_LOG_NLOG) vcl.save_log = 1u;
        if (arg == VCL_LOG_NLOG) {
            if (vcl.legacy_gate_on) {
                request_cleanup(1);
                vcl.cycle_requested = 1u;
            }
        }
        break;
    case FX_Z63_VIDEO_COLOR_UI_SELECT_LUT:
        if (vcl.requested_type >= VCL_LOG_COUNT || arg > VCL_LUT3D_OFF ||
            (arg != VCL_LUT3D_OFF && vcl.ui_page * VCL_LUT3D_SLOTS + arg >=
             active_list_source(vcl.requested_type, 0)))
            break;
        if (!vcl.cfg_read) {
            vcl.ui_select_lut_pending = 1u;
            vcl.ui_select_lut_arg = arg;
            vcl.cfg_read = 0u;
            vcl.cycle_requested = 1u;
            vcl.ui_dirty = 1u;
            break;
        }
        apply_lut_selection(arg);
        begin_reconcile();
        break;
    case FX_Z63_VIDEO_COLOR_UI_PAGE_STEP:
        if (arg == 0u) {
            if (vcl.ui_page)
                --vcl.ui_page;
        } else if (vcl.ui_page + 1u < ui_page_count()) {
            ++vcl.ui_page;
        }
        vcl.ui_dirty = 1u;
        break;
    case FX_Z63_VIDEO_COLOR_UI_STRENGTH:
    case FX_Z63_VIDEO_COLOR_UI_ROUTE:
    case FX_Z63_VIDEO_COLOR_UI_KIND:
    case FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG:
        break; /* Legacy clients cannot switch on burn or photo processing. */
    case FX_Z63_VIDEO_COLOR_UI_SCAN:
        if (arg < VCL_LOG_COUNT && arg != vcl.requested_type) break;
        vcl.scan_retries = 0u;
        vcl.ui_scan_wanted = 1u;
        if (!vcl.cfg_read)
            vcl.cycle_requested = 1u;
        break;
    case FX_Z63_VIDEO_COLOR_UI_RESTORE:
        vcl.cycle_requested = 0u;
        request_cleanup(1);
        vcl.cycle_requested = 0u;
        vcl.ui_save_wanted = 0u;
        drop_pending_lut();
        if (vcl.legacy_gate_on)
            vcl.gate_off_after_cleanup = 1u;
        ui_reset_all_state();
        break;
    case FX_Z63_VIDEO_COLOR_UI_STOCK:
        if (arg > 2u)
            break;
        vcl.cycle_requested = 0u;
        vcl.ui_save_wanted = 0u;
        drop_pending_lut();
        vcl.ui_scan_wanted = 0u;
        vcl.stock_tone_target = arg;
        vcl.stock_tone_pending = 1u;
        request_cleanup(1);
        vcl.cycle_requested = 0u;
        /* Keep the feature gate ON so S-Log3 / Log3G10 remain selectable on 0x117. */
        ui_reset_all_state();
        vcl.stock_tone_target = arg;
        vcl.stock_tone_pending = 1u;
        break;
    case FX_Z63_VIDEO_COLOR_UI_SAVE:
        request_save();
        vcl.ui_dirty = 1u;
        break;
    case FX_Z63_VIDEO_COLOR_UI_BOOT:
        invalidate_luts();
        reset_scan();
        if (vcl.legacy_gate_on) {
            if (!unsaved_cfg()) vcl.cfg_valid = vcl.cfg_read = 0u;
            vcl.cycle_requested = 1u;
        }
        vcl.ui_format_ready = 0u;
        vcl.fmt_tried = 0u;
        vcl.fmt_retry_at = 0u;
        vcl.ui_dirty = 1u;
        break;
    case FX_Z63_VIDEO_COLOR_UI_REFRESH:
        if (vcl.cfg_failures > VCL_IO_RETRIES) {
            vcl.cfg_failures = vcl.cfg_read = 0u;
        }
        /* Re-query format without blindly forcing a full restore+commit cycle;
         * QUERY_FORMAT triggers re-apply only when file_type actually changed. */
        vcl.ui_format_ready = 0u;
        vcl.fmt_tried = 0u;
        vcl.fmt_retry_at = 0u;
        vcl.ui_dirty = 1u;
        break;
    default:
        break;
    }
}

static int submit_menu_update(const FxServiceModule *api)
{
    FxZ63Menu2Update change;
    vcl_menu_update_log(&change, vcl.menu_handle, vcl.menu_value);
    if (fx_sdk_z63_menu2_update(&vcl.client, api, vcl.menu_binding,
                                &change) != FX_OK)
        return 0;
    vcl.menu_phase = VCL_MENU_UPDATE;
    vcl.step = VCL_STEP_MENU_WAIT;
    vcl.menu_update_pending = 0u;
    return 1;
}

static int submit_menu_persist(const FxServiceModule *api)
{
    if (fx_sdk_z63_gate_persist(&vcl.client, api,
                                vcl.gate_binding) != FX_OK)
        return 0;
    vcl.menu_phase = VCL_MENU_PERSIST;
    vcl.step = VCL_STEP_MENU_WAIT;
    return 1;
}

static void gate_off_cleanup(const FxServiceModule *api)
{
    int32_t keep_log = vcl.log_error;
    int32_t keep_lut = vcl.ui_lut_error;
    int had_state = vcl.legacy_gate_on || vcl.armed ||
        vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va ||
        vcl.applied_type != VCL_LOG_NLOG || vcl.va_owned ||
        vcl.curve_active;
    vcl.legacy_gate_on = 0u;
    vcl.gate_value_ready = 1u;
    vcl.gate_set_pending = 0u;
    vcl.menu_persist_pending = 0u;
    vcl.menu_value = VCL_LOG_NLOG;
    vcl.menu_va_update_pending = 1u;
    vcl.menu_lut_update_pending = 1u;
    vcl.m3_sync_valid = 0u;
    vcl.menu_phase = VCL_MENU_IDLE;
    vcl.cycle_requested = 0u;
    vcl.ui_save_wanted = 0u;
    drop_pending_lut();
    vcl.ui_scan_wanted = 0u;
    vcl.gate_off_after_cleanup = 0u;
    vcl.stock_tone_pending = 0u;
    vcl.stock_tone_target = UINT32_MAX;
    vcl.step = VCL_STEP_IDLE;
    ui_reset_all_state();
    vcl.log_error = keep_log;
    vcl.ui_lut_error = keep_lut;
    if (had_state) {
        vcl.cleanup_needed = 1u;
        vcl.force_restore = 1u;
        vcl.cleaning = 0u;
    }
    vcl.gate_poll_at = api->time_ms + 250u;
}

static void menu_lost_gate(const FxServiceModule *api)
{
    vcl.menu_registered = 0u;
    vcl.menu_setup_done = 0u;
    gate_off_cleanup(api);
}

/* Current menu2 reports 1 for a press. Older Ports echoed the control. */
static int menu_event_matches(const FxZ63Menu2Event *event, uint32_t handle,
                              uint32_t control)
{
    return handle && event->handle == handle && !event->reserved &&
           (event->event == 1u || event->event == control);
}

static void handle_menu_reply(const FxServiceModule *api,
                              FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    uint32_t phase = vcl.menu_phase;
    switch (phase) {
    case VCL_MENU_GATE_OPEN:
        if (menu_open_ok(reply)) {
            vcl.gate_binding = reply->value[0];
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            note_menu_err((int32_t)result);
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_LOOKUP: {
        uint32_t code = 0u;
        if (fx_sdk_z63_gate_take_lookup(reply, &code) == FX_OK &&
            code == VCL_FEATURE_CODE) {
            vcl.gate_code = code;
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            note_menu_err((int32_t)result);
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    }
    case VCL_MENU_GET:
        if (result == FX_OK && reply->value[0] <= 1u) {
            uint32_t now_on = (uint32_t)reply->value[0];
            if (!vcl.gate_value_ready || now_on != vcl.legacy_gate_on)
                vcl.diag_dirty = 1u;
            vcl.gate_value_ready = 1u;
            vcl.menu_detect_done = 1u;
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            if (now_on && !vcl.legacy_gate_on) {
                vcl.resumed = vcl.resume_wait = 0u;
                vcl.legacy_gate_on = 1u;
                vcl.menu_gate_update_pending = 1u;
                vcl.menu_va_update_pending = 1u;
                vcl.menu_lut_update_pending = 1u;
                vcl.m3_sync_valid = 0u;
                vcl.menu_value = vcl.requested_type < VCL_LOG_COUNT
                    ? vcl.requested_type : VCL_LOG_NLOG;
                vcl.ui_dirty = 1u;
            } else if (!now_on && vcl.legacy_gate_on) {
                vcl.menu_gate_update_pending = 1u;
                vcl.menu_va_update_pending = 1u;
                vcl.menu_lut_update_pending = 1u;
                vcl.m3_sync_valid = 0u;
                gate_off_cleanup(api);
            } else {
                vcl.legacy_gate_on = now_on;
            }
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else if (result == FX_CAPABILITY) {
            note_menu_err((int32_t)result);
            menu_lost_gate(api);
        } else {
            note_menu_err((int32_t)result);
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_OPEN:
        if (menu_open_ok(reply)) {
            vcl.menu_binding = reply->value[0];
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            note_menu_err((int32_t)result);
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_REGISTER: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_handle = handle;
            vcl.menu_registered = 1u;
            vcl.diag_dirty = 1u;
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_row_refused(api, 0u, result);
        }
        break;
    }
    case VCL_MENU_REGISTER_VA: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_va_handle = handle;
            vcl.menu_va_registered = 1u;
            vcl.menu_setup_done = 1u;
            vcl.diag_dirty = 1u;
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_row_refused(api, 1u, result);
        }
        break;
    }
    case VCL_MENU_EVENT: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        if (taken == FX_EMPTY) {
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            vcl.ui_poll_due = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
            break;
        }
        if (taken == FX_OK && menu_event_matches(&event, vcl.menu_handle,
                                                 FX_Z63_MENU2_CONTROL_CHOICE) &&
            event.value < VCL_LOG_COUNT) {
            ++vcl.diag_m2_ev;
            vcl.diag_last_cmd = (1u << 28) | ((event.event & 0xfffu) << 16) |
                                (event.value & 0xffffu);
            vcl.pending_choice = event.value;
            if (event.value != VCL_LOG_NLOG && !vcl.legacy_gate_on) {
                vcl.gate_set_pending = 1u;
                vcl.gate_target = 1u;
            }
            if (accept_log_choice(event.value)) {
                vcl.diag_rej = 0u;
                vcl.menu_update_pending = 1u;
                /* Do not persist GATE.CFG on every curve switch: VCL_MENU_SET_GATE
                 * already sets menu_persist_pending when the gate bit changes. */
            } else {
                vcl.diag_rej = 3u; /* same (already applied/pending from UI cmd) */
            }
            vcl.diag_dirty = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else if (taken == FX_STALE || taken == FX_CAPABILITY) {
            vcl.menu_registered = 0u;
            vcl.menu_setup_done = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
            if (taken == FX_CAPABILITY)
                menu_lost_gate(api);
        } else {
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    }
    case VCL_MENU_EVENT_VA: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        if (taken == FX_OK && menu_event_matches(&event, vcl.menu_va_handle,
                                                 FX_Z63_MENU2_CONTROL_CHOICE) &&
            event.value < VCL_VA_MODE_COUNT) {
            FxZ63VideoColorCommand cmd = {
                FX_Z63_VIDEO_COLOR_UI_ROUTE, event.value, 0u, 0u
            };
            vcl.menu_va_value = event.value;
            gate_ask();
            handle_ui_command(api, &cmd);
            vcl.menu_va_update_pending = 1u;
            vcl.ui_dirty = 1u;
        } else if (taken == FX_STALE || taken == FX_CAPABILITY) {
            vcl.menu_va_registered = 0u;
            vcl.menu_va_handle = 0u;
        } else if (taken == FX_EMPTY) {
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            vcl.ui_poll_due = 1u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_UPDATE_VA:
        vcl.menu_va_update_pending = 0u;
        if (result == FX_STALE || result == FX_CAPABILITY) {
            vcl.menu_va_registered = 0u;
            vcl.menu_va_handle = 0u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_REGISTER_LUT: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_lut_handle = handle;
            vcl.menu_lut_registered = 1u;
            vcl.menu_lut_update_pending = 1u;
            vcl.menu_lut_shown = 2u;
            vcl.diag_dirty = 1u;
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_row_refused(api, 2u + VCL_SUB_COUNT, result);
        }
        break;
    }
    case VCL_MENU_UPDATE_LUT:
        vcl.menu_lut_update_pending = 0u;
        if (result == FX_OK) {
            vcl.menu_lut_shown = (!vcl.m3_disabled && vcl.m3_reg_mask == 0x1fu) ? 0u : (vcl.legacy_gate_on ? 1u : 0u);
        } else if (result == FX_STALE || result == FX_CAPABILITY) {
            vcl.menu_lut_registered = 0u;
            vcl.menu_lut_handle = 0u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_REGISTER_GATE: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_gate_handle = handle;
            vcl.menu_gate_registered = 1u;
            vcl.menu_gate_update_pending = 1u;
            vcl.diag_dirty = 1u;
            note_menu_err(0);
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_row_refused(api, 3u + VCL_SUB_COUNT, result);
        }
        break;
    }
    case VCL_MENU_UPDATE_GATE:
        vcl.menu_gate_update_pending = 0u;
        if (result == FX_STALE || result == FX_CAPABILITY) {
            vcl.menu_gate_registered = 0u;
            vcl.menu_gate_handle = 0u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_EVENT_GATE: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        if (taken == FX_OK && menu_event_matches(&event, vcl.menu_gate_handle,
                                                 FX_Z63_MENU2_CONTROL_TOGGLE) &&
            event.value <= 1u) {
            vcl.gate_set_pending = 1u;
            vcl.gate_target = event.value;
            vcl.menu_gate_update_pending = 1u;
            if (!event.value && vcl.legacy_gate_on)
                gate_off_cleanup(api);
        } else if (taken == FX_STALE || taken == FX_CAPABILITY) {
            vcl.menu_gate_registered = 0u;
            vcl.menu_gate_handle = 0u;
        } else if (taken == FX_EMPTY) {
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            vcl.ui_poll_due = 1u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_REGISTER_SUB: {
        uint32_t handle = 0u;
        uint32_t which = vcl.menu_sub_active;
        if (which < VCL_SUB_COUNT &&
            fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_sub_handles[which] = handle;
            vcl.menu_sub_reg_mask |= 1u << which;
            if (which == VCL_SUB_FILE || which == VCL_SUB_LOOK) {
                vcl.menu_file_list_dirty = VCL_FILE_LISTS;
                vcl.menu_file_list_offset = 0u;
            }
            note_menu_err(0);
        } else {
            menu_row_refused(api, which < VCL_SUB_COUNT ? 2u + which : 0u, result);
            break;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_LIST_UPLOAD: {
        uint32_t which = vcl.menu_sub_active;
        if (result == FX_OK) {
            vcl.menu_file_list_offset += FX_Z63_MENU2_LIST_CHUNK;
            VclList list;
            menu_file_list(&list, which);
            if (vcl.menu_file_list_offset >= list.total) {
                vcl.menu_file_list_dirty &= ~(1u << which);
                vcl.menu_file_list_offset = 0u;
            }
        } else if (result == FX_STALE || result == FX_CAPABILITY) {
            vcl.menu_sub_reg_mask &= ~(1u << which);
            vcl.menu_sub_handles[which] = 0u;
            vcl.menu_file_list_dirty &= ~(1u << which);
            vcl.menu_file_list_offset = 0u;
        } else {
            /* A failed final chunk leaves the old menu clickable. */
            vcl.menu_file_drain |= 1u << which;
            /* The Port may have discarded a partial list. Replay it from row zero. */
            if (result == FX_ARGUMENT || result == FX_INTERRUPTED)
                vcl.menu_file_list_offset = 0u;
            menu_retry(api, 500u);
            break;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_UPDATE_SUB: {
        uint32_t which = vcl.menu_sub_active;
        if (which < VCL_SUB_COUNT) {
            vcl.menu_sub_upd_mask &= ~(1u << which);
            if (result == FX_STALE || result == FX_CAPABILITY) {
                vcl.menu_sub_reg_mask &= ~(1u << which);
                vcl.menu_sub_handles[which] = 0u;
            }
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_EVENT_SUB: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        uint32_t which = vcl.menu_sub_active;
        if ((vcl.menu_file_drain & (1u << which)) && taken == FX_OK) {
            /* The old list was still visible while we scanned or uploaded.
             * A queued row number cannot identify a file in its replacement. */
            vcl.menu_sub_upd_mask |= 1u << which;
        } else if (taken == FX_OK && which == VCL_SUB_AUTO &&
            menu_event_matches(&event, vcl.menu_sub_handles[which], FX_Z63_MENU2_CONTROL_TOGGLE)) {
            if (event.value <= 1u && vcl.cfg_read && vcl.legacy_gate_on &&
                !vcl.cfg_write_blocked && event.value != (uint32_t)preview_enabled()) {
                ui_ensure_cfg();
                vcl.cfg_state.route = event.value ? VCL_VA_MODE_MONITOR : VCL_VA_MODE_OFF;
                vcl.lut_ready = vcl.lut_load_done = vcl.lut_load_pending = 0u;
                request_save();
                vcl.ui_dirty = 1u;
                begin_reconcile();
                if (vcl.requested_type == VCL_LOG_NLOG && !vcl.ui_log_selected)
                    vcl.resume = 1u;
            }
            vcl.menu_sub_upd_mask |= 1u << which;
        } else if (taken == FX_OK && (which == VCL_SUB_FILE || which == VCL_SUB_LOOK) &&
            menu_event_matches(&event, vcl.menu_sub_handles[which], FX_Z63_MENU2_CONTROL_LIST)) {
            VclList list;
            menu_file_list(&list, which);
            if (event.value < list.total) {
                if (event.value || which == VCL_SUB_FILE || list.selected)
                    choose_lut_file(event.value ? list.index[event.value] : UINT32_MAX);
            } else {
                vcl.menu_file_list_dirty = VCL_FILE_LISTS;
                vcl.menu_file_list_offset = 0u;
            }
        } else if ((taken == FX_STALE || taken == FX_CAPABILITY) &&
                   which < VCL_SUB_COUNT) {
            vcl.menu_sub_reg_mask &= ~(1u << which);
            vcl.menu_sub_handles[which] = 0u;
        } else if (taken == FX_EMPTY) {
            vcl.menu_file_drain &= ~(1u << which);
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            vcl.ui_poll_due = 1u;
        } else if (vcl.menu_file_drain & (1u << which)) {
            menu_retry(api, VCL_MENU_RETRY_MS);
            break;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_SET_GATE:
        if (result == FX_OK) {
            vcl.gate_set_pending = 0u;
            vcl.legacy_gate_on = vcl.gate_target;
            vcl.menu_gate_update_pending = 1u;
            vcl.menu_va_update_pending = 1u;
            vcl.menu_lut_update_pending = 1u;
            vcl.m3_sync_valid = 0u;
            vcl.menu_value = vcl.legacy_gate_on ? vcl.requested_type :
                                                  VCL_LOG_NLOG;
            vcl.menu_persist_pending = 1u;
            if (vcl.legacy_gate_on && (vcl.armed || vcl.cycle_requested))
                vcl.cycle_requested = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
            vcl.ui_dirty = 1u;
        } else if (fx_sdk_z63_gate_get(&vcl.client, api, vcl.gate_binding,
                                       VCL_FEATURE_CODE) == FX_OK) {
            vcl.menu_phase = VCL_MENU_RESYNC;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_UPDATE:
        if (result == FX_OK) {
            vcl.menu_update_pending = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else if (result == FX_STALE || result == FX_CAPABILITY) {
            vcl.menu_update_pending = 0u;
            vcl.menu_registered = 0u;
            vcl.menu_setup_done = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
            if (result == FX_CAPABILITY)
                menu_lost_gate(api);
        } else {
            vcl.menu_update_pending = 1u;
            menu_retry(api, 500u);
        }
        break;
    case VCL_MENU_PERSIST:
        if (result == FX_BUSY || result == FX_INTERRUPTED) {
            vcl.menu_persist_pending = 1u;
            menu_retry(api, 500u);
        } else if (result == FX_CAPABILITY) {
            vcl.menu_persist_pending = 0u;
            menu_lost_gate(api);
        } else {
            vcl.menu_persist_pending = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    case VCL_MENU_RESYNC:
        vcl.gate_set_pending = 0u;
        if (result == FX_OK && reply->value[0] == 1u)
            vcl.legacy_gate_on = 1u;
        else
            gate_off_cleanup(api);
        vcl.menu_value =
            vcl.legacy_gate_on && vcl.requested_type < VCL_LOG_COUNT
                ? vcl.requested_type
                : VCL_LOG_NLOG;
        vcl.menu_update_pending = 1u;
        vcl.menu_persist_pending = 0u;
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_M3_OP:
        if (result == FX_OK && vcl.m3_active < 5u) {
            vcl.m3_handles[vcl.m3_active] = (uint32_t)reply->value[0];
            vcl.m3_reg_mask |= 1u << vcl.m3_active;
            if (vcl.m3_reg_mask == 0x1fu) vcl.menu_lut_update_pending = 1u;
            vcl.m3_sync_valid = 0u;
            vcl.m3_events_drained = 0u;
        } else if (result == FX_ARGUMENT || result == FX_CAPABILITY) {
            vcl.m3_disabled = 1u;
            vcl.menu_lut_update_pending = 1u;
        } else {
            vcl.m3_retry_at = api->time_ms + 2000u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_M3_SET_VAL:
        if (result == FX_OK) {
            if (vcl.m3_sync_step == 0u) vcl.m3_sync_step = 1u;
            else {
                vcl.m3_sync_step = 0u;
                vcl.m3_synced_log = vcl.legacy_gate_on ? vcl.requested_type : VCL_LOG_NLOG;
                vcl.m3_sync_valid = 1u;
            }
        } else if (result == FX_ARGUMENT || result == FX_CAPABILITY) {
            vcl.m3_disabled = 1u;
            vcl.menu_lut_update_pending = 1u;
        } else {
            vcl.m3_retry_at = api->time_ms + 1000u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_MENU_M3_EVENT:
        if (result == FX_OK && reply->bytes == sizeof(FxZ63Menu3Event)) {
            FxZ63Menu3Event ev;
            for (uint32_t b = 0u; b < (uint32_t)sizeof(ev); ++b)
                ((uint8_t *)&ev)[b] = reply->data[b];
            uint32_t want = VCL_LOG_COUNT;
            if (ev.page_id == FX_Z63_M3_PAGE_VIDEO_TONE &&
                ev.kind == FX_Z63_M3_EV_MUTEX_SELECT) {
                if (ev.row_or_option == FX_Z63_M3_TONE_HV_SLOG3) want = VCL_LOG_SLOG3;
                else if (ev.row_or_option == FX_Z63_M3_TONE_HV_LOG3G10) want = VCL_LOG_LOG3G10;
            } else if (ev.page_id == FX_Z63_M3_PAGE_VIDEO_TONE &&
                       ev.kind == FX_Z63_M3_EV_STOCK_SELECT &&
                       (ev.row_or_option == FX_Z63_M3_ROW_H265_NLOG ||
                        ev.row_or_option == FX_Z63_M3_ROW_PRORES_NLOG)) {
                /* SDR and HLG arrive separately with their actual stock tone. */
                want = VCL_LOG_NLOG;
            }
            if (want < VCL_LOG_COUNT) {
                if (want != VCL_LOG_NLOG && !vcl.legacy_gate_on) {
                    vcl.gate_set_pending = 1u;
                    vcl.gate_target = 1u;
                }
                if (accept_log_choice(want)) vcl.menu_update_pending = 1u;
                vcl.diag_dirty = 1u;
            }
            vcl.m3_events_drained = 0u;
            vcl.m3_sync_valid = 0u;
        } else if (result == FX_EMPTY) {
            vcl.m3_events_drained = 1u;
            vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
            vcl.ui_poll_due = 1u;
        } else {
            vcl.m3_events_drained = 1u;
            vcl.m3_retry_at = api->time_ms + 1000u;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    default:
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
}

static void run_menu_tail(const FxServiceModule *api)
{
    if (vcl.client.pending || api->time_ms < vcl.menu_retry_at)
        return;
    /* Declare menu rows FIRST, independently of the 6 runtime services or
     * gate state, so S-Log3/Log3G10 and View Assist appear immediately. */
    if (!vcl.menu_binding) {
        if (fx_sdk_open(&vcl.client, api, FX_Z63_MENU_BINDING,
                        FX_Z63_MENU_VERSION) == FX_OK) {
            vcl.menu_phase = VCL_MENU_OPEN;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (menu_row_due(api, 0u)) {
        FxZ63Menu2Row row;
        vcl_menu_fill_log(&row, vcl.menu_value);
        if (fx_sdk_z63_menu2_register(&vcl.client, api, vcl.menu_binding,
                                      &row) == FX_OK) {
            vcl.menu_phase = VCL_MENU_REGISTER;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (menu_row_due(api, 1u)) {
        FxZ63Menu2Row row;
        vcl_menu_fill_va(&row, vcl.menu_va_value);
        row.visible = vcl.legacy_gate_on ? 1u : 0u;
        if (fx_sdk_z63_menu2_register(&vcl.client, api, vcl.menu_binding,
                                      &row) == FX_OK) {
            vcl.menu_phase = VCL_MENU_REGISTER_VA;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (menu_row_due(api, 2u + VCL_SUB_COUNT)) {
        FxZ63Menu2Row row;
        vcl_menu_fill_lut_page(&row);
        if (fx_sdk_z63_menu2_register(&vcl.client, api, vcl.menu_binding,
                                      &row) == FX_OK) {
            vcl.menu_phase = VCL_MENU_REGISTER_LUT;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (menu_row_due(api, 3u + VCL_SUB_COUNT)) {
        FxZ63Menu2Row row;
        vcl_menu_fill_gate(&row, vcl.legacy_gate_on);
        if (fx_sdk_z63_menu2_register(&vcl.client, api, vcl.menu_binding,
                                      &row) == FX_OK) {
            vcl.menu_phase = VCL_MENU_REGISTER_GATE;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    for (uint32_t i = 0u; i < VCL_SUB_COUNT; ++i) {
        if (menu_row_due(api, 2u + i)) {
            FxZ63Menu2Row row;
            vcl_menu_fill_sub(&row, i, menu_sub_current_value(i));
            if (fx_sdk_z63_menu2_register(&vcl.client, api, vcl.menu_binding,
                                          &row) == FX_OK) {
                vcl.menu_sub_active = i;
                vcl.menu_phase = VCL_MENU_REGISTER_SUB;
                vcl.step = VCL_STEP_MENU_WAIT;
            } else {
                vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
            }
            return;
        }
    }
    if (!vcl.gate_binding) {
        if (fx_sdk_open(&vcl.client, api, FX_Z63_GATE_BINDING,
                        FX_Z63_GATE_VERSION) == FX_OK) {
            vcl.menu_phase = VCL_MENU_GATE_OPEN;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (!vcl.gate_code) {
        if (fx_sdk_z63_gate_lookup(&vcl.client, api, vcl.gate_binding,
                                   "video_color_lut") == FX_OK) {
            vcl.menu_phase = VCL_MENU_LOOKUP;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (!vcl.gate_value_ready) {
        if (fx_sdk_z63_gate_get(&vcl.client, api, vcl.gate_binding,
                                vcl.gate_code) == FX_OK) {
            vcl.menu_phase = VCL_MENU_GET;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    if (vcl.gate_set_pending) {
        vcl.gate_target = vcl.gate_target <= 1u ? vcl.gate_target : 1u;
        if (fx_sdk_z63_gate_set(&vcl.client, api, vcl.gate_binding,
                                VCL_FEATURE_CODE, vcl.gate_target) == FX_OK) {
            vcl.menu_phase = VCL_MENU_SET_GATE;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
    vcl.menu_setup_done = 1u;
    if (!vcl.m3_disabled && vcl.m3_reg_mask != 0x1fu && vcl.menu_sub_handles[0] &&
        api->time_ms >= vcl.m3_retry_at) {
        static const uint32_t k_opt[2] = {FX_Z63_M3_TONE_HV_SLOG3, FX_Z63_M3_TONE_HV_LOG3G10};
        static const char *const k_id[2] = {"videocol.slog3", "videocol.log3g10"};
        static const char *const k_bg[2] = {"SLG3", "3G10"};
        static const uint16_t *const k_nm[2] = {u"S-Log3", u"Log3G10"};
        static const uint32_t k_att[3] = {FX_Z63_M3_ROW_H265_NLOG, FX_Z63_M3_TONE_HV_SLOG3, FX_Z63_M3_TONE_HV_LOG3G10};
        uint32_t i = 0u;
        while (i < 5u && (vcl.m3_reg_mask & (1u << i))) ++i;
        if (i < 2u) {
            FxZ63Menu3Mutex mx;
            uint8_t *p = (uint8_t *)&mx;
            for (uint32_t b = 0u; b < sizeof(mx); ++b) p[b] = 0u;
            mx.size = (uint32_t)sizeof(mx);
            mx.version = FX_Z63_MENU3_VERSION;
            mx.group = 2u;
            mx.page_id = FX_Z63_M3_PAGE_VIDEO_TONE;
            mx.group_key = 1u;
            mx.option_id = k_opt[i];
            mx.flags = FX_Z63_M3_FLAG_KEEP_GATE;
            mx.order = (int32_t)(20u + i);
            for (uint32_t k = 0u; k_id[i][k] && k + 1u < FX_Z63_MENU3_ID_BYTES; ++k) mx.id[k] = k_id[i][k];
            for (uint32_t k = 0u; k_bg[i][k] && k + 1u < FX_Z63_MENU3_BADGE_BYTES; ++k) mx.badge[k] = k_bg[i][k];
            for (uint32_t k = 0u; k_nm[i][k] && k + 1u < FX_Z63_MENU3_TITLE_UTF16; ++k)
                mx.title_zh[k] = mx.title_en[k] = k_nm[i][k];
            mx.cond[0].kind = FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ;
            mx.cond[0].value = 3u; /* H.265 10-bit only per video_color_svc.c */
            if (vcl.gate_code) {
                mx.cond[1].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
                mx.cond[1].target = vcl.gate_code;
            }
            if (fx_sdk_platform(&vcl.client, api, FX_BIND_CALL, vcl.menu_binding,
                                FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), 0u,
                                &mx, (uint32_t)sizeof(mx)) == FX_OK) {
                vcl.m3_active = i;
                vcl.menu_phase = VCL_MENU_M3_OP;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
            vcl.m3_retry_at = api->time_ms + 2000u;
        } else if (i < 5u) {
            FxZ63Menu3Subpage sp;
            uint8_t *p = (uint8_t *)&sp;
            for (uint32_t b = 0u; b < sizeof(sp); ++b) p[b] = 0u;
            sp.size = (uint32_t)sizeof(sp);
            sp.version = FX_Z63_MENU3_VERSION;
            sp.group = 2u;
            sp.page_id = FX_Z63_M3_PAGE_VIDEO_TONE;
            sp.stock_row_id = k_att[i - 2u];
            sp.target_kind = FX_Z63_M3_TARGET_OWN_PAGE;
            sp.target_handle = vcl.menu_sub_handles[0];
            if (vcl.gate_code) {
                sp.cond[0].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
                sp.cond[0].target = vcl.gate_code;
            }
            if (fx_sdk_platform(&vcl.client, api, FX_BIND_CALL, vcl.menu_binding,
                                FX_Z63_M3_CMD(FX_Z63_MENU3_ATTACH_SUBPAGE), 0u,
                                &sp, (uint32_t)sizeof(sp)) == FX_OK) {
                vcl.m3_active = i;
                vcl.menu_phase = VCL_MENU_M3_OP;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
            vcl.m3_retry_at = api->time_ms + 2000u;
        }
    }
    /* A row that is not there gets its value when it is registered. */
    if (!vcl.menu_registered)
        vcl.menu_update_pending = 0u;
    if (!vcl.menu_va_registered)
        vcl.menu_va_update_pending = 0u;
    if (!vcl.menu_lut_registered)
        vcl.menu_lut_update_pending = 0u;
    if (!vcl.menu_gate_registered)
        vcl.menu_gate_update_pending = 0u;
    if (!vcl.m3_disabled && vcl.m3_handles[0] && vcl.m3_handles[1] &&
        api->time_ms >= vcl.m3_retry_at) {
        if (!vcl.m3_events_drained) {
            if (fx_sdk_platform(&vcl.client, api, FX_BIND_CALL, vcl.menu_binding,
                                FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                0, 0u) == FX_OK) {
                vcl.menu_phase = VCL_MENU_M3_EVENT;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
            vcl.m3_retry_at = api->time_ms + 1000u;
        } else {
            uint32_t want_log = vcl.legacy_gate_on ? vcl.requested_type : VCL_LOG_NLOG;
            if (!vcl.m3_sync_valid || vcl.m3_synced_log != want_log) {
                uint32_t h = vcl.m3_handles[vcl.m3_sync_step ? 1u : 0u];
                int32_t v = vcl.m3_sync_step ? (want_log == VCL_LOG_LOG3G10 ? 1 : 0)
                                             : (want_log == VCL_LOG_SLOG3 ? 1 : 0);
                FxZ63Menu3SetValue sv = {h, v};
                if (fx_sdk_platform(&vcl.client, api, FX_BIND_CALL, vcl.menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                    &sv, (uint32_t)sizeof(sv)) == FX_OK) {
                    vcl.menu_phase = VCL_MENU_M3_SET_VAL;
                    vcl.step = VCL_STEP_MENU_WAIT;
                    return;
                }
                vcl.m3_retry_at = api->time_ms + 1000u;
            }
        }
    }
    if (vcl.menu_lut_update_pending && vcl.menu_lut_handle &&
        (vcl.m3_disabled || vcl.m3_reg_mask == 0x1fu)) {
        uint32_t want_vis = (!vcl.m3_disabled && vcl.m3_reg_mask == 0x1fu) ? 0u : (vcl.legacy_gate_on ? 1u : 0u);
        FxZ63Menu2Update change;
        for (uint32_t b = 0u; b < sizeof(change); ++b) ((uint8_t *)&change)[b] = 0u;
        change.handle = vcl.menu_lut_handle;
        change.visible = want_vis;
        change.enabled = 1u;
        if (fx_sdk_z63_menu2_update(&vcl.client, api, vcl.menu_binding, &change) == FX_OK) {
            vcl.menu_phase = VCL_MENU_UPDATE_LUT;
            vcl.step = VCL_STEP_MENU_WAIT;
            return;
        }
        vcl.menu_retry_at = api->time_ms + 500u;
        return;
    }
    vcl.menu_sub_upd_mask &= vcl.menu_sub_reg_mask;
    vcl.menu_file_list_dirty &= vcl.menu_sub_reg_mask;
    if (vcl.menu_gate_update_pending && vcl.menu_gate_handle) {
        FxZ63Menu2Update change;
        vcl_menu_update_gate(&change, vcl.menu_gate_handle, vcl.legacy_gate_on);
        if (fx_sdk_z63_menu2_update(&vcl.client, api, vcl.menu_binding,
                                    &change) == FX_OK) {
            vcl.menu_phase = VCL_MENU_UPDATE_GATE;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + 500u;
        }
        return;
    }
    if (vcl.menu_update_pending) {
        if (!submit_menu_update(api))
            vcl.menu_retry_at = api->time_ms + 500u;
        return;
    }
    if (vcl.menu_va_update_pending && vcl.menu_va_handle) {
        FxZ63Menu2Update change;
        vcl_menu_update_va(&change, vcl.menu_va_handle, vcl.menu_va_value);
        change.visible = vcl.legacy_gate_on ? 1u : 0u;
        if (fx_sdk_z63_menu2_update(&vcl.client, api, vcl.menu_binding,
                                    &change) == FX_OK) {
            vcl.menu_phase = VCL_MENU_UPDATE_VA;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + 500u;
        }
        return;
    }
    if (!vcl.candidate && vcl.menu_file_list_dirty) {
        FxZ63Menu2ListChunk chunk;
        VclList list;
        uint32_t which = (vcl.menu_file_list_dirty & (1u << VCL_SUB_LOOK)) ?
            VCL_SUB_LOOK : VCL_SUB_FILE;
        vcl.menu_sub_active = which;
        menu_file_list(&list, which);
        /* Drain both native lists independently, just before their last chunk.
         * Never drain a normal selection-only upload on the same directory. */
        if ((vcl.menu_file_drain & (1u << which)) &&
            vcl.menu_file_list_offset + FX_Z63_MENU2_LIST_CHUNK >= list.total) {
            if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                                       vcl.menu_sub_handles[which]) == FX_OK) {
                vcl.menu_phase = VCL_MENU_EVENT_SUB;
                vcl.step = VCL_STEP_MENU_WAIT;
            } else {
                vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
            }
            return;
        }
        vcl_menu_fill_file_chunk(&chunk, vcl.menu_sub_handles[which], vcl.scan.display,
                                 &list, vcl.menu_file_list_offset, which, vcl.requested_type);
        if (fx_sdk_z63_menu2_list_set(&vcl.client, api, vcl.menu_binding,
                                      &chunk) == FX_OK) {
            vcl.menu_phase = VCL_MENU_LIST_UPLOAD;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_file_drain |= 1u << which;
            vcl.menu_retry_at = api->time_ms + 500u;
        }
        return;
    }
    for (uint32_t i = 0u; i < VCL_SUB_COUNT; ++i) {
        if ((vcl.menu_sub_upd_mask & (1u << i)) && vcl.menu_sub_handles[i]) {
            FxZ63Menu2Update change;
            vcl_menu_update_sub(&change, i, vcl.menu_sub_handles[i],
                                menu_sub_current_value(i));
            if (fx_sdk_z63_menu2_update(&vcl.client, api, vcl.menu_binding,
                                        &change) == FX_OK) {
                vcl.menu_sub_active = i;
                vcl.menu_phase = VCL_MENU_UPDATE_SUB;
                vcl.step = VCL_STEP_MENU_WAIT;
            } else {
                vcl.menu_retry_at = api->time_ms + 500u;
            }
            return;
        }
    }
    if (vcl.menu_persist_pending) {
        if (!submit_menu_persist(api))
            vcl.menu_retry_at = api->time_ms + 500u;
        return;
    }
    {
        /* Interleave native Log picks with the existing round-robin controls. */
        uint32_t slot = vcl.menu_sub_poll_idx;
        if (vcl.m3_handles[0] || vcl.m3_handles[1]) {
            vcl.menu_sub_poll_idx = (slot + 1u) % (2u * (3u + VCL_SUB_COUNT));
            slot = (slot & 1u) ? 1u + slot / 2u : 0u;
        } else {
            slot %= 4u + VCL_SUB_COUNT;
            vcl.menu_sub_poll_idx = (slot + 1u) % (4u + VCL_SUB_COUNT);
        }
        if (slot == 1u && vcl.menu_va_handle) {
            if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                                       vcl.menu_va_handle) == FX_OK) {
                ++vcl.diag_m2_polls;
                vcl.menu_phase = VCL_MENU_EVENT_VA;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
        } else if (slot == 2u + VCL_SUB_COUNT) {
            /* The switch can also change outside this plugin (Fenestra menu,
             * DevTool); read it once per round of event polls. */
            if (fx_sdk_z63_gate_get(&vcl.client, api, vcl.gate_binding,
                                    vcl.gate_code) == FX_OK) {
                vcl.menu_phase = VCL_MENU_GET;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
        } else if (slot == 3u + VCL_SUB_COUNT && vcl.menu_gate_handle) {
            if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                                       vcl.menu_gate_handle) == FX_OK) {
                ++vcl.diag_m2_polls;
                vcl.menu_phase = VCL_MENU_EVENT_GATE;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
        } else if (slot >= 2u && slot < 2u + VCL_SUB_COUNT && vcl.menu_sub_handles[slot - 2u]) {
            uint32_t which = slot - 2u;
            if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                                       vcl.menu_sub_handles[which]) == FX_OK) {
                ++vcl.diag_m2_polls;
                vcl.menu_sub_active = which;
                vcl.menu_phase = VCL_MENU_EVENT_SUB;
                vcl.step = VCL_STEP_MENU_WAIT;
                return;
            }
        }
    }
    /* The native Log options remain live even if attaching their LUT page failed. */
    if (vcl.m3_handles[0] || vcl.m3_handles[1]) {
        if (fx_sdk_platform(&vcl.client, api, FX_BIND_CALL, vcl.menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                            0, 0u) == FX_OK) {
            vcl.menu_phase = VCL_MENU_M3_EVENT;
            vcl.step = VCL_STEP_MENU_WAIT;
            return;
        }
    }
    if (!vcl.menu_registered)
        return;
    if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                               vcl.menu_handle) == FX_OK) {
        ++vcl.diag_m2_polls;
        vcl.menu_phase = VCL_MENU_EVENT;
        vcl.step = VCL_STEP_MENU_WAIT;
    } else {
        vcl.menu_retry_at = api->time_ms + 500u;
    }
}

static void remember_folder(const FxFileDirectoryEntry *entry)
{
    char name[FX_Z63_MENU2_LIST_LABEL_UTF16] = {0};
    uint32_t n = 0;
    if (vcl.folders.count == VCL_GROUPS || !entry->name[0] || entry->name[0] == '.' ||
        (entry->attributes & 0x0eu)) return;
    while (entry->name[n]) {
        uint16_t c = entry->name[n];
        if (n + 1u >= sizeof(name) || c < 32u || c > 126u || c == '/' || c == '\\' ||
            c == ':' || c == '"' || c == '*' || c == '?' || c == '<' || c == '>' || c == '|') return;
        name[n++] = (char)c;
    }
    if (name[n - 1u] == ' ' || name[n - 1u] == '.') return;
    uint32_t pos = 0;
    while (pos < vcl.folders.count) {
        const char *other = vcl.folders.names[pos];
        uint32_t j = 0u;
        while (name[j] && name[j] == other[j]) ++j;
        if (name[j] == other[j]) return;
        if (name[j] < other[j]) break;
        ++pos;
    }
    for (uint32_t i = vcl.folders.count; i > pos; --i)
        copy_bytes(vcl.folders.names[i], vcl.folders.names[i-1u], sizeof(name));
    copy_bytes(vcl.folders.names[pos], name, sizeof(name));
    ++vcl.folders.count;
}

static void scan_entry(const FxFileDirectoryEntry *entry)
{
    if ((entry->attributes & 0x10u) && !vcl.scan_folder && vcl.ui_scan_log < VCL_LOG_COUNT) {
        remember_folder(entry);
        return;
    }
    char name[VCL_LUT3D_FILE_NAME_MAX] = {0};
    uint32_t n = 0u;
    if (vcl.scan_folder) {
        const char *dir = vcl.folders.names[vcl.scan_folder-1u];
        while (dir[n]) {
            char c = dir[n];
            name[n++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        }
        name[n++] = '\\';
    }
    char leaf[VCL_LUT3D_FILE_NAME_MAX];
    if (entry->bytes > VCL_LUT3D_FILE_MAX ||
        !vcl_lut_cfg_scan_name(entry->name, 256u, entry->attributes, leaf) ||
        text_length(ui_log_dir(vcl.ui_scan_log)) + 1u + n + text_length(leaf) >= sizeof(vcl.file_name)) return;
    text_copy(name+n, sizeof(name)-n, leaf);
    if (!n && ui_name_equal(name, restore_name(vcl.ui_scan_log))) vcl.scan_default = 1u;
    else (void)vcl_lut_scan_add_entry(&scratch.scan, name, n ? vcl.scan_folder-1u : VCL_GROUPS,
                                      n, entry->name);
}

static void finish_scan(const FxServiceModule *api, FxResult result)
{
    uint32_t lt = vcl.ui_scan_log;
    vcl.ui_dir_handle = 0u;
    vcl.step = VCL_STEP_IDLE;
    if (vcl.queued_log < VCL_LOG_COUNT && vcl.queued_log != lt) return;
    if (result == FX_OK && vcl.scan_folder < vcl.folders.count) {
        ++vcl.scan_folder;
        vcl.step = VCL_STEP_DIR_OPEN;
        return;
    }
    vcl.ui_dirty = vcl.diag_dirty = 1u;
    vcl.scan_error = result;
    if (result != FX_OK) {
        /* An uncertain CLOSE retires a Port slot. Only one fresh scan in that case. */
        if ((retryable_io(result) && vcl.scan_retries < VCL_IO_RETRIES) ||
            (result == FX_CLOSE && !vcl.scan_retries))
            vcl.scan_retry_at = api->time_ms + (VCL_MENU_RETRY_MS << vcl.scan_retries++);
        return;
    }
    /* Selections waiting for a config retry also carry old row indices. */
    if (vcl.ui_scan_done)
        vcl.ui_select_file_pending = vcl.ui_select_lut_pending = 0u;
    vcl.menu_file_drain = VCL_FILE_LISTS;
    copy_bytes(&vcl.scan, &scratch.scan, sizeof(vcl.scan));
    vcl.scan_retries = vcl.ui_page = 0u;
    vcl.ui_scan_done = 1u;
    if (!vcl.scan_default)
        vcl.auto_mask &= ~(1u << lt);
    else {
        vcl.auto_mask |= 1u << lt;
        if (vcl.legacy_gate_on && vcl.cfg_read && vcl.cfg_valid &&
            preview_enabled() && !vcl.cfg_state.names[lt][0] && !vcl.lut_ready &&
            !vcl.lut_load_done && vcl_log_tone_key(vcl.file_type)) {
            vcl.cycle_requested = 1u;
            if (lt == VCL_LOG_NLOG) vcl.resume = 1u;
        }
    }
    ui_refresh_selection();
    vcl.menu_file_list_dirty = VCL_FILE_LISTS;
    vcl.menu_file_list_offset = 0u;
}

static void handle_ui_reply(const FxServiceModule *api,
                            FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    uint32_t phase = vcl.ui_phase;
    vcl.ui_phase = VCL_UI_PHASE_NONE;
    vcl.step = VCL_STEP_IDLE;
    switch (phase) {
    case VCL_UI_PHASE_POLL:
        if (result == FX_OK) {
            FxZ63VideoColorCommand command;
            if (fx_sdk_z63_video_color_ui_take_command(reply, &command) ==
                    FX_OK && command.op != 0u) {
                ++vcl.diag_ui_cmd;
                vcl.diag_last_cmd = (2u << 28) | ((command.op & 0xfffu) << 16) |
                                    (command.arg0 & 0xffffu);
                vcl.diag_dirty = 1u;
                vcl.ui_poll_due = 1u; /* drain any remaining queued UI cmds */
                handle_ui_command(api, &command);
            } else {
                vcl.ui_poll_due = 0u;
            }
        } else {
            vcl.ui_poll_due = 0u;
        }
        break;
    case VCL_UI_PHASE_PUBLISH:
        vcl.ui_dirty = result != FX_OK;
        break;
    case VCL_UI_PHASE_CFG_WRITE:
        save_result(api, result);
        break;
    case VCL_UI_PHASE_DIAG:
        vcl.diag_dirty = 0u;
        vcl.diag_last_ms = api->time_ms;
        if (result != FX_OK)
            vcl.diag_rej = 4u; /* diag_fail */
        vcl.step = vcl.diag_saved_step;
        vcl.diag_saved_step = VCL_STEP_IDLE;
        break;
    case VCL_UI_PHASE_QUERY_FORMAT: {
        FxZ63VideoToneState state;
        if (fx_sdk_z63_video_tone_take_state(reply, &state) == FX_OK) {
            uint32_t prev = vcl.file_type;
            vcl.file_type = state.value;
            vcl.tone_generation = state.generation;
            vcl.tone_key = vcl_log_tone_key(vcl.file_type);
            vcl.ui_format_ready = 1u;
            vcl.fmt_tried = 0u;
            if (prev != 0u && prev != state.value &&
                vcl.legacy_gate_on && vcl.armed) {
                if (!unsaved_cfg()) vcl.cfg_valid = vcl.cfg_read = 0u;
                vcl.cycle_requested = 1u;
            }
            note_diag(VCL_STEP_IDLE, 0, 0);
        } else {
            vcl.fmt_tried = 1u;
            vcl.fmt_retry_at = api->time_ms + 500u;
            note_diag(VCL_STEP_GET_FILE_TYPE, (int32_t)result, 1);
        }
        vcl.ui_dirty = 1u;
        break;
    }
    default:
        break;
    }
}

static void handle_reply(const FxServiceModule *api, FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (vcl.step == VCL_STEP_MENU_WAIT) {
        handle_menu_reply(api, reply);
        return;
    }
    if (vcl.step == VCL_STEP_UI_WAIT) {
        handle_ui_reply(api, reply);
        return;
    }
    switch (vcl.step) {
    case VCL_STEP_DIR_OPEN:
        if (result == FX_OK && reply->value[0]) {
            vcl.ui_dir_handle = reply->value[0];
            if (reply->bytes) vcl.scan_error = FX_INTEGRITY;
            vcl.step = vcl.scan_error ? VCL_STEP_DIR_CLOSE : VCL_STEP_DIR_NEXT;
        } else {
            if (result == FX_OK) result = FX_INTEGRITY;
            note_diag(VCL_STEP_DIR_OPEN, (int32_t)result, 0);
            finish_scan(api, vcl.scan_folder && result == FX_EMPTY ? FX_OK : result);
        }
        break;
    case VCL_STEP_DIR_NEXT:
        if (vcl.queued_log < VCL_LOG_COUNT && vcl.queued_log != vcl.ui_scan_log) {
            vcl.step = VCL_STEP_DIR_CLOSE;
            break;
        }
        if (result == FX_OK && reply->bytes == sizeof(FxFileDirectoryEntry)) {
            if (++vcl.ui_dir_entries <= VCL_LUT_DIR_LIMIT) {
                FxFileDirectoryEntry entry;
                copy_bytes(&entry, reply->data, sizeof(entry));
                scan_entry(&entry);
                break;
            }
            result = FX_BOUNDS;
        }
        if (!((result == FX_EMPTY || result == FX_OK) && !reply->bytes)) {
            if (result == FX_OK || result == FX_EMPTY) result = FX_INTEGRITY;
            vcl.scan_error = result;
            note_diag(VCL_STEP_DIR_NEXT, (int32_t)result, 0);
        }
        vcl.step = VCL_STEP_DIR_CLOSE;
        break;
    case VCL_STEP_DIR_CLOSE:
        if (result == FX_OK && reply->bytes) result = FX_INTEGRITY;
        if (result != FX_OK) note_diag(VCL_STEP_DIR_CLOSE, (int32_t)result, 0);
        finish_scan(api, result == FX_OK ? vcl.scan_error : result);
        break;
    case VCL_STEP_ALIAS_OPEN:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_handle = reply->value[0];
            vcl.step = VCL_STEP_ALIAS_READ;
        } else {
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    case VCL_STEP_ALIAS_READ:
        if (result != FX_OK || reply->bytes > VCL_LUT_READ_CHUNK ||
            reply->bytes > VCL_ALIAS_MAX_BYTES - vcl.alias_bytes) {
            vcl.alias_bytes = 0u;
            vcl.step = VCL_STEP_ALIAS_CLOSE;
        } else if (reply->bytes == 0u) {
            vcl.step = VCL_STEP_ALIAS_CLOSE;
        } else {
            copy_bytes(scratch.bytes + vcl.alias_bytes, reply->data, reply->bytes);
            vcl.alias_bytes += reply->bytes;
        }
        break;
    case VCL_STEP_ALIAS_CLOSE:
        vcl.file_handle = 0u;
        if (result == FX_OK && vcl_alias_load(scratch.bytes, vcl.alias_bytes))
            vcl.ui_scan_done = 0u;
        vcl.step = VCL_STEP_IDLE;
        break;
    case VCL_STEP_OPEN_COLOR:
        if (result == FX_OK && reply->value[0]) {
            vcl.color_binding = reply->value[0];
            vcl.setup_retry_at = 0u;
            note_diag(VCL_STEP_OPEN_TONE, 0, 0);
            vcl.step = VCL_STEP_OPEN_TONE;
        } else {
            note_diag(VCL_STEP_OPEN_COLOR, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_OPEN_TONE:
        if (result == FX_OK && reply->value[0]) {
            vcl.tone_binding = reply->value[0];
            vcl.setup_retry_at = 0u;
            note_diag(VCL_STEP_OPEN_PHOTO, 0, 0);
            vcl.step = VCL_STEP_OPEN_PHOTO;
        } else {
            note_diag(VCL_STEP_OPEN_TONE, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_OPEN_PHOTO:
        if (result == FX_OK && reply->value[0]) {
            vcl.photo_binding = reply->value[0];
            vcl.setup_retry_at = 0u;
            note_diag(VCL_STEP_OPEN_DISPLAY, 0, 0);
            vcl.step = VCL_STEP_OPEN_DISPLAY;
        } else {
            note_diag(VCL_STEP_OPEN_PHOTO, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_OPEN_DISPLAY:
        if (result == FX_OK && reply->value[0]) {
            vcl.display_binding = reply->value[0];
            vcl.setup_retry_at = 0u;
            note_diag(VCL_STEP_OPEN_CONFIG, 0, 0);
            vcl.step = VCL_STEP_OPEN_CONFIG;
        } else {
            note_diag(VCL_STEP_OPEN_DISPLAY, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_OPEN_CONFIG:
        if (result == FX_OK && reply->value[0]) {
            vcl.config_binding = reply->value[0];
            vcl.setup_retry_at = 0u;
            note_diag(VCL_STEP_OPEN_FILE, 0, 0);
            vcl.step = VCL_STEP_OPEN_FILE;
        } else {
            note_diag(VCL_STEP_OPEN_CONFIG, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_OPEN_FILE:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_binding = reply->value[0];
            vcl.ready = 1u;
            vcl.setup_retry_at = 0u;
            vcl.ui_dirty = 1u;
            note_diag(VCL_STEP_COLOR_STATUS, 0, 0);
            vcl.step = VCL_STEP_COLOR_STATUS;
        } else {
            note_diag(VCL_STEP_OPEN_FILE, (int32_t)result, 1);
            vcl.setup_retry_at = api->time_ms + 250u;
        }
        break;
    case VCL_STEP_COLOR_STATUS: {
        FxZ63VideoColorStatus status;
        if (fx_sdk_z63_video_color_take_status(reply, &status) == FX_OK) {
            vcl.color_generation = status.generation;
        } else {
            vcl.color_generation = 0u;
        }
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_STEP_GET_FILE_TYPE: {
        FxZ63VideoToneState state;
        if (fx_sdk_z63_video_tone_take_state(reply, &state) != FX_OK) {
            if (!drop_resume())
                fail_to_stock(VCL_LOG_ERR_TONE, 0);
            break;
        }
        vcl.file_type = state.value;
        vcl.tone_generation = state.generation;
        vcl.tone_key = vcl_log_tone_key(vcl.file_type);
        if (!vcl.tone_key && drop_resume())
            break;
        if (!vcl.tone_key) {
            fail_to_stock(VCL_LOG_ERR_FORMAT, 0);
            break;
        }
        vcl.step = VCL_STEP_GET_TONE;
        break;
    }
    case VCL_STEP_GET_TONE: {
        FxZ63VideoToneState state;
        if (fx_sdk_z63_video_tone_take_state(reply, &state) != FX_OK) {
            if (!drop_resume())
                fail_to_stock(VCL_LOG_ERR_TONE, 0);
            break;
        }
        vcl.tone = state.value;
        vcl.tone_generation = state.generation;
        /* Applying a LUT turns N-Log on. Not without being asked. */
        if (vcl.tone != VCL_LOG_TONE_NLOG && drop_resume())
            break;
        /* A saved custom curve never switches the native carrier or codec. */
        if (vcl.resume && saved_log()) {
            if (vcl.file_type != VCL_LOG_FILE_H265_10) {
                (void)drop_resume();
                break;
            }
            (void)accept_log_choice(saved_log());
            vcl.save_log = 0u;
        }
        vcl.resume = 0u;
        vcl.step = VCL_STEP_GET_VA;
        break;
    }
    case VCL_STEP_GET_VA: {
        FxZ63VideoToneState state;
        if (fx_sdk_z63_video_tone_take_state(reply, &state) == FX_OK &&
            state.value <= VCL_VA_ON) {
            vcl.va_mode = state.value;
            vcl.va_read_ok = 1u;
        } else {
            vcl.va_mode = VCL_VA_OFF;
            vcl.va_read_ok = 0u;
        }
        if (vcl.legacy_gate_on && !vcl.cfg_read) {
            vcl.step = VCL_STEP_CFG_OPEN;
        } else if (vcl.cycle_requested) {
            begin_lut_or_compile();
        } else {
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    }
    case VCL_STEP_CFG_OPEN:
        /* Only an explicit missing file or a decoded record permits saving. */
        vcl.cfg_write_blocked = result != FX_EMPTY;
        vcl.cfg_migrate = 0u;
        if (result == FX_OK && reply->value[0]) {
            vcl.file_handle = reply->value[0];
            vcl.file_kind = VCL_FILE_CFG;
            vcl.step = VCL_STEP_CFG_READ;
        } else {
            vcl.cfg_valid = 0u;
            vcl.cfg_read = 1u;
            cfg_read_result(api, result == FX_OK ? FX_INTEGRITY : result);
            if (result == FX_EMPTY) ui_ensure_cfg();
            ui_apply_pending_cfg();
            cfg_done();
        }
        break;
    case VCL_STEP_CFG_READ: {
        cfg_read_result(api, result);
        vcl.cfg_read = 1u;
        if (vcl.ui_save_wanted && vcl.cfg_valid) {
            /* Keep unsaved in-RAM user selection instead of overwriting it
             * with stale LUT.CFG on disk, then add the change that asked for
             * the save; otherwise the old values would be written back. */
            ui_apply_pending_cfg();
            vcl.cfg_legacy = 0u;
            vcl.cfg_migrate = 0u;
            if (vcl.file_handle) {
                vcl.step = VCL_STEP_CFG_CLOSE;
            } else if (vcl.cycle_requested) {
                begin_lut_or_compile();
            } else {
                vcl.step = VCL_STEP_IDLE;
            }
            break;
        }
        vcl.cfg_valid = 0u;
        int legacy = 0;
        if (result == FX_OK && reply->bytes &&
            vcl_lut_cfg_decode(reply->data, reply->bytes,
                               vcl.requested_type, &vcl.cfg_state,
                               &legacy) == 1 &&
            /* An old file names one LUT for the Log chosen at the time. Do not
             * file it under another Log just to fill the menu. */
            !(legacy == 1 && vcl.cfg_only && !vcl.ui_save_wanted)) {
            vcl.cfg_write_blocked = 0u;
            vcl.cfg_valid = 1u;
            vcl.cfg_legacy = legacy ? (uint32_t)legacy : 0u;
            vcl.cfg_migrate = legacy && vcl.config_binding ? 1u : 0u;
        } else {
            vcl.cfg_legacy = 0u;
            vcl.cfg_migrate = 0u;
        }
        ui_apply_pending_cfg();
        if (vcl.file_handle) {
            vcl.step = VCL_STEP_CFG_CLOSE;
        } else if (vcl.cycle_requested) {
            begin_lut_or_compile();
        } else {
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    }
    case VCL_STEP_CFG_CLOSE:
        if (result == FX_BUSY || result == FX_INTERRUPTED)
            break;
        if (result != FX_OK) {
            vcl.cfg_write_blocked = 1u;
            vcl.cfg_migrate = 0u;
        }
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        vcl.cfg_read = 1u;
        if (vcl.cfg_migrate) {
            request_save();
            vcl.cfg_migrate = 0u;
        }
        cfg_done();
        break;
    case VCL_STEP_LUT_OPEN:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_handle = reply->value[0];
            vcl.file_kind = VCL_FILE_LUT;
            vcl.lut_failed = 0u;
            vcl.lut_bytes_read = 0u;
            vcl.lut_bulk_in_flight = 0u;
            vcl.grid_log = vcl.requested_type;
            vcl_lut3d_parse_begin(&vcl.parser, &grid);
            vcl.step = VCL_STEP_LUT_READ;
        } else {
            vcl.lut_ready = 0u;
            vcl.lut_load_done = 1u;
            vcl.ui_lut_error = VCL_LUT3D_ERR_IO;
            note_diag(VCL_STEP_LUT_OPEN, (int32_t)result, 0);
            vcl.ui_dirty = 1u;
            if (vcl.lut_bg_loading) {
                vcl.lut_bg_loading = 0u;
                vcl.step = VCL_STEP_IDLE;
            } else {
                vcl.step = VCL_STEP_COMPILE;
            }
        }
        break;
    case VCL_STEP_LUT_READ:
        if (vcl.lut_bulk_in_flight) {
            vcl.lut_bulk_in_flight = 0u;
            if ((result == FX_CAPABILITY || result == FX_ARGUMENT) &&
                vcl.lut_bytes_read == 0u) {
                vcl.lut_bulk_ok = 0u;
                vcl.step = VCL_STEP_LUT_READ;
                break;
            }
            if (result == FX_OK && reply->value[0] == 0u) {
                vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                             VCL_STEP_COMPILE;
            } else if (result == FX_OK &&
                       reply->value[0] <= (uint64_t)sizeof(scratch.bytes)) {
                uint32_t got = (uint32_t)reply->value[0];
                vcl.lut_bytes_read += got;
                if (vcl_lut3d_parse_feed(&vcl.parser, scratch.bytes,
                                         got) == 0) {
                    vcl.step = VCL_STEP_LUT_READ;
                } else {
                    vcl.lut_failed = 1u;
                    if (vcl.ui_lut_error == 0)
                        vcl.ui_lut_error = VCL_LUT3D_ERR_FORMAT;
                    note_diag(VCL_STEP_LUT_READ, vcl.ui_lut_error, 0);
                    vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                                 VCL_STEP_COMPILE;
                }
            } else {
                vcl.lut_failed = 1u;
                if (vcl.ui_lut_error == 0)
                    vcl.ui_lut_error = VCL_LUT3D_ERR_IO;
                note_diag(VCL_STEP_LUT_READ, (int32_t)result, 0);
                vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                             VCL_STEP_COMPILE;
            }
            break;
        }
        if (result == FX_OK && reply->bytes == 0u) {
            vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                         VCL_STEP_COMPILE;
        } else if (result == FX_OK && reply->bytes <= VCL_LUT_READ_CHUNK) {
            vcl.lut_bytes_read += reply->bytes;
            if (vcl_lut3d_parse_feed(&vcl.parser, reply->data,
                                     reply->bytes) == 0) {
                vcl.step = VCL_STEP_LUT_READ;
            } else {
                vcl.lut_failed = 1u;
                if (vcl.ui_lut_error == 0)
                    vcl.ui_lut_error = VCL_LUT3D_ERR_FORMAT;
                note_diag(VCL_STEP_LUT_READ, vcl.ui_lut_error, 0);
                vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                             VCL_STEP_COMPILE;
            }
        } else {
            vcl.lut_failed = 1u;
            if (vcl.ui_lut_error == 0)
                vcl.ui_lut_error = VCL_LUT3D_ERR_IO;
            note_diag(VCL_STEP_LUT_READ, (int32_t)result, 0);
            vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                         VCL_STEP_COMPILE;
        }
        break;
    case VCL_STEP_LUT_CLOSE:
        if (result == FX_BUSY || result == FX_INTERRUPTED)
            break;
        if (result != FX_OK) {
            vcl.lut_failed = 1u;
            vcl.ui_lut_error = VCL_LUT3D_ERR_IO;
        }
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        vcl.lut_ready = 0u;
        vcl.lut_bulk_in_flight = 0u;
        vcl.lut_load_done = 1u;
        if (!vcl.lut_failed) {
            uint32_t size = 0u;
            if (vcl_lut3d_parse_finish(&vcl.parser, &size) == 0 &&
                size != 0u) {
                char cname[VCL_CFG_NAME_MAX];
                vcl.lut_ready = 1u;
                if (cfg_name_for_type(cname)) {
                    text_copy(vcl.plans[vcl.requested_type].name, VCL_CFG_NAME_MAX, cname);
                }
                if (vcl.ui_lut_error == VCL_LUT3D_ERR_IO ||
                    vcl.ui_lut_error == VCL_LUT3D_ERR_FORMAT)
                    vcl.ui_lut_error = 0;
            } else {
                vcl_lut3d_clear(&grid);
                if (vcl.ui_lut_error == 0)
                    vcl.ui_lut_error = VCL_LUT3D_ERR_FORMAT;
                note_diag(VCL_STEP_LUT_CLOSE, vcl.ui_lut_error, 0);
            }
        } else {
            vcl_lut3d_clear(&grid);
        }
        vcl.ui_dirty = 1u;
        vcl.diag_dirty = 1u;
        if (vcl.lut_bg_loading) {
            vcl.lut_bg_loading = 0u;
            if (vcl.lut_ready && vcl.legacy_gate_on) {
                vcl.cycle_requested = 1u;
                vcl.step = VCL_STEP_COMPILE;
            } else {
                vcl.step = VCL_STEP_IDLE;
            }
        } else {
            vcl.step = VCL_STEP_COMPILE;
        }
        break;
    case VCL_STEP_STAGE_CURVE:
        if (result == FX_OK) {
            vcl.step = vcl.has_va ? VCL_STEP_STAGE_VA : VCL_STEP_COMMIT;
        } else {
            vcl.curve_attempted = 1u;
            fail_to_stock(VCL_LOG_ERR_COMMIT, 0);
        }
        break;
    case VCL_STEP_STAGE_VA:
        if (result == FX_OK) {
            vcl.step = VCL_STEP_COMMIT;
        } else {
            vcl.va_attempted = 1u;
            fail_to_stock(VCL_LOG_ERR_INSTALL, VCL_LUT3D_ERR_INSTALL);
        }
        break;
    case VCL_STEP_APPLY_RESTORE:
        if (result == FX_OK || result == FX_STATE) {
            if (result == FX_OK && reply->value[0] != 0u &&
                reply->value[0] != UINT32_MAX)
                vcl.color_generation = (uint32_t)reply->value[0];
            vcl.dirty_curve = 0u;
            vcl.dirty_tone = 0u;
            vcl.dirty_va = 0u;
            vcl.cleanup_retry = 0u;
            vcl.curve_active = 0u;
            if (vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va)
                vcl.step = VCL_STEP_APPLY_RESTORE;
            else
                vcl.step = vcl.has_curve ? VCL_STEP_STAGE_CURVE :
                           vcl.has_va ? VCL_STEP_STAGE_VA : VCL_STEP_COMMIT;
        } else if ((result == FX_BUSY || result == FX_INTERRUPTED) &&
                   vcl.cleanup_retry < 3u) {
            ++vcl.cleanup_retry;
            if (submit_step(api, VCL_STEP_APPLY_RESTORE) != FX_OK)
                fail_to_stock(VCL_LOG_ERR_RESTORE, 0);
        } else {
            vcl.cleanup_retry = 0u;
            fail_to_stock(VCL_LOG_ERR_RESTORE, 0);
        }
        break;
    case VCL_STEP_COMMIT:
        if (result == FX_OK) {
            vcl.dirty_curve = 1u;
            vcl.dirty_tone = 1u;
            if (vcl.va_stage)
                vcl.dirty_va = 1u;
            if (!reply->value[0] || reply->value[0] > UINT32_MAX ||
                reply->value[1] != vcl.commit_type) {
                fail_to_stock(VCL_LOG_ERR_COMMIT, 0);
                break;
            }
            vcl.color_generation = (uint32_t)reply->value[0];
            if (!preview_enabled()) {
                /* Withdrawing the table alone falls back to Nikon View Assist. */
                vcl.va_owned = 0u;
                if (vcl.va_mode != VCL_VA_OFF) {
                    if (!vcl.va_saved_valid) {
                        vcl.va_saved = vcl.va_mode;
                        vcl.va_saved_valid = 1u;
                    }
                    vcl.va_target = VCL_VA_OFF;
                    vcl.ui_phase = 3u;
                    vcl.step = VCL_STEP_SET_VA;
                } else {
                    vcl.step = VCL_STEP_STATUS_AFTER;
                }
            } else if (vcl.has_va && vcl.va_read_ok && vcl.va_mode == VCL_VA_ON &&
                       (vcl.va_active || !vcl.va_saved_valid)) {
                vcl.va_owned = 1u;
                vcl.step = VCL_STEP_STATUS_AFTER;
            } else if (vcl.va_active) {
                if (!vcl.va_saved_valid) {
                    vcl.va_saved = vcl.va_mode;
                    vcl.va_saved_valid = 1u;
                }
                vcl.va_target = VCL_VA_ON;
                vcl.ui_phase = 3u;
                vcl.step = VCL_STEP_SET_VA;
            } else if (vcl.va_saved_valid &&
                       (!vcl.va_read_ok || vcl.va_mode != vcl.va_saved)) {
                vcl.va_target = vcl.va_saved;
                vcl.ui_phase = 4u;
                vcl.step = VCL_STEP_SET_VA;
            } else {
                vcl.va_owned = 0u;
                vcl.step = VCL_STEP_STATUS_AFTER;
            }
        } else if (result == FX_BUSY) {
            /* The camera is recording. Nothing was written: keep the choice
             * and run the whole cycle again when the clip is over. */
            vcl.apply_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
            vcl.step = VCL_STEP_IDLE;
        } else {
            vcl.curve_attempted = 1u;
            fail_to_stock(VCL_LOG_ERR_COMMIT, 0);
        }
        break;
    case VCL_STEP_SET_VA: {
        FxZ63VideoToneState state;
        int ok = fx_sdk_z63_video_tone_take_state(reply, &state) == FX_OK &&
                 state.value == vcl.va_target;
        if (!ok) {
            fail_to_stock(VCL_LOG_ERR_TONE, 0);
            break;
        }
        vcl.va_mode = vcl.va_target;
        vcl.va_read_ok = 1u;
        if (vcl.ui_phase == 3u)
            vcl.va_owned = vcl.va_target == VCL_VA_ON;
        else {
            vcl.va_owned = 0u;
            vcl.va_saved_valid = 0u;
        }
        vcl.ui_dirty = 1u;
        vcl.step = VCL_STEP_STATUS_AFTER;
        break;
    }
    case VCL_STEP_STATUS_AFTER: {
        FxZ63VideoColorStatus status;
        if (fx_sdk_z63_video_color_take_status(reply, &status) != FX_OK ||
            !(status.flags & FX_Z63_VIDEO_COLOR_STATUS_COMMITTED) ||
            status.generation != vcl.color_generation) {
            fail_to_stock(VCL_LOG_ERR_COMMIT, 0);
            break;
        }
        /* A matching committed generation acknowledges this preview. File,
         * parsing and save errors belong to their own operations. */
        if (vcl.has_va && vcl.va_active && vcl.lut_ready &&
            vcl.commit_type == vcl.requested_type &&
            vcl.ui_lut_error == VCL_LUT3D_ERR_INSTALL)
            vcl.ui_lut_error = 0;
        vcl.curve_active = vcl.has_curve;
        vcl.ui_format_ready = 1u;
        if ((vcl.requested_type == VCL_LOG_SLOG3 ||
             vcl.requested_type == VCL_LOG_LOG3G10) &&
            vcl_log_tone_key(vcl.file_type) != 0u) {
            vcl.step = VCL_STEP_DISPLAY_CONFIG;
        } else {
            vcl.step = VCL_STEP_PUBLISH_PHOTO;
        }
        break;
    }
    case VCL_STEP_DISPLAY_CONFIG:
        if (result == FX_OK) {
            vcl.step = VCL_STEP_DISPLAY_COMMIT;
        } else {
            vcl.log_error = VCL_LOG_ERR_INSTALL;
            vcl.step = VCL_STEP_PUBLISH_PHOTO;
        }
        break;
    case VCL_STEP_DISPLAY_COMMIT:
        if (result != FX_OK)
            vcl.log_error = VCL_LOG_ERR_INSTALL;
        vcl.step = VCL_STEP_PUBLISH_PHOTO;
        break;
    case VCL_STEP_PUBLISH_PHOTO:
        if (result == FX_OK || result == FX_STATE) {
            if (vcl.cfg_valid && ((vcl.cfg_state.flags >> 3) & 1u) &&
                !((result == FX_OK)))
                fail_to_stock(VCL_LOG_ERR_INSTALL, VCL_LUT3D_ERR_INSTALL);
            else {
                if (vcl.log_error != VCL_LOG_ERR_INSTALL)
                    vcl.log_error = VCL_LOG_ERR_NONE;
                finish_apply();
            }
        } else if (vcl.cfg_valid && ((vcl.cfg_state.flags >> 3) & 1u)) {
            fail_to_stock(VCL_LOG_ERR_INSTALL, VCL_LUT3D_ERR_INSTALL);
        } else {
            vcl.log_error = VCL_LOG_ERR_INSTALL;
            finish_apply();
        }
        vcl.ui_dirty = 1u;
        break;
    case VCL_STEP_CLEAN_FILE:
        if (result != FX_STALE && cleanup_should_retry(api, result, VCL_LOG_ERR_RESTORE))
            break;
        if (!vcl.file_handle)
            vcl.ui_dir_handle = 0u;
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        vcl.step = vcl.ui_dir_handle ? VCL_STEP_CLEAN_FILE : VCL_STEP_CLEAN_RESTORE;
        break;
    case VCL_STEP_CLEAN_RESTORE:
        if (cleanup_should_retry(api, result, VCL_LOG_ERR_RESTORE))
            break;
        if (result == FX_OK && reply->value[0] != 0u &&
            reply->value[0] != UINT32_MAX)
            vcl.color_generation = (uint32_t)reply->value[0];
        vcl.dirty_curve = 0u;
        vcl.curve_attempted = 0u;
        vcl.dirty_va = 0u;
        vcl.va_attempted = 0u;
        vcl.step = VCL_STEP_CLEAN_PHOTO;
        break;
    case VCL_STEP_CLEAN_PHOTO:
        if (cleanup_should_retry(api, result, VCL_LOG_ERR_RESTORE))
            break;
        if (!vcl.stopping && !vcl.gate_off_after_cleanup &&
            vcl.legacy_gate_on && vcl.requested_type != VCL_LOG_NLOG) {
            /* Keep the active Log display badge across S-Log3 <-> Log3G10
             * switches instead of flashing back to stock N-Log. */
            vcl.step = VCL_STEP_CLEAN_DONE;
        } else {
            vcl.step = VCL_STEP_CLEAN_DISPLAY;
        }
        break;
    case VCL_STEP_CLEAN_DISPLAY:
        if (cleanup_should_retry(api, result, VCL_LOG_ERR_RESTORE))
            break;
        if (vcl.va_saved_valid &&
            (!vcl.va_read_ok || vcl.va_mode != vcl.va_saved)) {
            vcl.va_target = vcl.va_saved;
            vcl.step = VCL_STEP_CLEAN_VA;
        } else {
            vcl.step = VCL_STEP_CLEAN_DONE;
        }
        break;
    case VCL_STEP_CLEAN_VA: {
        FxZ63VideoToneState state;
        if (result == FX_OK &&
            (fx_sdk_z63_video_tone_take_state(reply, &state) != FX_OK ||
             state.value != vcl.va_target))
            result = FX_INTEGRITY;
        if (cleanup_should_retry(api, result == FX_STATE ? FX_INTEGRITY : result,
                                 VCL_LOG_ERR_TONE))
            break;
        vcl.va_mode = vcl.va_target;
        vcl.va_read_ok = result == FX_OK;
        vcl.va_owned = 0u;
        vcl.va_saved_valid = 0u;
        vcl.va_attempted = 0u;
        vcl.step = VCL_STEP_CLEAN_DONE;
        break;
    }
    case VCL_STEP_GET_STOCK_FILE_TYPE: {
        FxZ63VideoToneState state;
        int ok = fx_sdk_z63_video_tone_take_state(reply, &state) == FX_OK;
        if (ok) {
            vcl.file_type = state.value;
            vcl.tone_key = vcl_log_tone_key(vcl.file_type);
        } else {
            vcl.log_error = VCL_LOG_ERR_TONE;
        }
        if (ok && vcl.tone_key && vcl.stock_tone_pending &&
            vcl.stock_tone_target <= 2u)
            vcl.step = VCL_STEP_SET_STOCK_TONE;
        else {
            vcl.stock_tone_pending = 0u;
            vcl.stock_tone_target = UINT32_MAX;
            vcl.step = VCL_STEP_CLEAN_DONE;
        }
        break;
    }
    case VCL_STEP_SET_STOCK_TONE: {
        FxZ63VideoToneState state;
        int ok = fx_sdk_z63_video_tone_take_state(reply, &state) == FX_OK &&
                 state.value == vcl.stock_tone_target;
        if (!ok && cleanup_should_retry(api,
                                        result == FX_OK ? FX_ARGUMENT : result,
                                        VCL_LOG_ERR_TONE))
            break;
        vcl.stock_tone_pending = 0u;
        vcl.stock_tone_target = UINT32_MAX;
        vcl.step = VCL_STEP_CLEAN_DONE;
        break;
    }
    default:
        break;
    }
}

static int submit_cleanup_requests(const FxServiceModule *api)
{
    if (api->time_ms < vcl.cleanup_retry_at)
        return 0;
    for (uint32_t guard = 0u; guard < 8u; ++guard) {
        switch (vcl.step) {
        case VCL_STEP_CLEAN_FILE:
            if (!vcl.file_handle && !vcl.ui_dir_handle) {
                vcl.step = VCL_STEP_CLEAN_RESTORE;
                continue;
            }
            /* fall through */
        case VCL_STEP_CLEAN_RESTORE:
        case VCL_STEP_CLEAN_PHOTO:
        case VCL_STEP_CLEAN_DISPLAY:
        case VCL_STEP_CLEAN_VA:
        case VCL_STEP_GET_STOCK_FILE_TYPE:
        case VCL_STEP_SET_STOCK_TONE:
            return submit_step(api, vcl.step) == FX_OK;
        default:
            return 0;
        }
    }
    return 0;
}

static void finish_cleanup(void)
{
    vcl.dirty_tone = 0u;
    vcl.dirty_curve = 0u;
    vcl.dirty_va = 0u;
    vcl.tone_attempted = 0u;
    vcl.curve_attempted = 0u;
    vcl.va_attempted = 0u;
    vcl.force_restore = 0u;
    vcl.cleaning = 0u;
    vcl.curve_active = 0u;
    /* A custom Log reapply deliberately skips CLEAN_DISPLAY and CLEAN_VA.
     * Keep the original camera setting until the override is withdrawn. */
    if (vcl.stopping || !vcl.legacy_gate_on || !vcl.cycle_requested ||
        vcl.requested_type == VCL_LOG_NLOG || vcl.gate_off_after_cleanup) {
        vcl.va_owned = 0u;
        vcl.va_saved_valid = 0u;
    }
    vcl.applied_type = VCL_LOG_NLOG;
    vcl.lut_ready = 0u;
    vcl.lut_load_pending = 0u;
    vcl.lut_bg_loading = 0u;
    vcl.lut_load_done = 0u;
    vcl.lut_bytes_read = 0u;
    vcl.lut_bulk_in_flight = 0u;
    vcl.cfg_only = 0u;
    if (!unsaved_cfg() && (!vcl.cycle_requested || !vcl.legacy_gate_on ||
        !vcl.cfg_valid || vcl.cfg_legacy || vcl.cfg_write_blocked || vcl.gate_off_after_cleanup)) {
        vcl.cfg_valid = 0u;
        vcl.cfg_read = 0u;
        vcl.cfg_legacy = 0u;
        vcl.cfg_migrate = 0u;
    }
    if (vcl.stopping || !vcl.legacy_gate_on || !vcl.cycle_requested ||
        vcl.gate_off_after_cleanup) {
        invalidate_luts();
    }
    if (vcl.stopping) {
        vcl.stopped = 1u;
        vcl.step = VCL_STEP_STOPPED;
        vcl.cycle_requested = 0u;
        return;
    }
    if (vcl.gate_off_after_cleanup && vcl.legacy_gate_on) {
        vcl.gate_set_pending = 1u;
        vcl.gate_target = 0u;
    }
    vcl.gate_off_after_cleanup = 0u;
    if (vcl.cycle_requested && vcl.legacy_gate_on) {
        vcl.step = vcl.ready ? VCL_STEP_GET_FILE_TYPE :
                               VCL_STEP_OPEN_COLOR;
    } else {
        vcl.cycle_requested = 0u;
        vcl.step = vcl.ready ? VCL_STEP_IDLE : VCL_STEP_OPEN_COLOR;
    }
}

static int run_cleanup(const FxServiceModule *api)
{
    if (vcl.step == VCL_STEP_CLEAN_DONE) {
        if (vcl.stock_tone_pending) {
            vcl.step = VCL_STEP_GET_STOCK_FILE_TYPE;
            return submit_cleanup_requests(api);
        }
        finish_cleanup();
        return 0;
    }
    return submit_cleanup_requests(api);
}

static uint32_t next_unopened_step(void)
{
    if (!vcl.color_binding) return VCL_STEP_OPEN_COLOR;
    if (!vcl.tone_binding) return VCL_STEP_OPEN_TONE;
    if (!vcl.photo_binding) return VCL_STEP_OPEN_PHOTO;
    if (!vcl.display_binding) return VCL_STEP_OPEN_DISPLAY;
    if (!vcl.config_binding) return VCL_STEP_OPEN_CONFIG;
    if (!vcl.file_binding) return VCL_STEP_OPEN_FILE;
    return VCL_STEP_IDLE;
}

static int run_setup(const FxServiceModule *api)
{
    uint32_t s = next_unopened_step();
    if (s == VCL_STEP_IDLE) {
        vcl.ready = 1u;
        vcl.step = VCL_STEP_COLOR_STATUS;
        return submit_step(api, vcl.step) == FX_OK;
    }
    vcl.step = s;
    return submit_step(api, vcl.step) == FX_OK;
}

static int run_apply(const FxServiceModule *api)
{
    for (uint32_t guard = 0u; guard < 8u; ++guard) {
        switch (vcl.step) {
        case VCL_STEP_IDLE:
            vcl.step = VCL_STEP_GET_FILE_TYPE;
            continue;
        case VCL_STEP_COMPILE:
            if (vcl.candidate && !vcl.lut_ready) {
                resolve_candidate(0);
                note_diag(VCL_STEP_LUT_CLOSE, vcl.ui_lut_error, 0);
                vcl.lut_load_done = 0u;
                vcl.lut_failed = 0u;
                begin_lut_or_compile();
                continue;
            }
            if (!compile_curve_plan()) {
                if (vcl.plan_stock) {
                    /* Nothing to install yet. A LUT that is only previewed is
                     * read now; the next cycle then has something to show. */
                    vcl.curve_active = 0u;
                    vcl.ui_dirty = 1u;
                    finish_apply();
                } else {
                    fail_to_stock(vcl.log_error ? vcl.log_error :
                                                        VCL_LOG_ERR_INSTALL,
                                   vcl.ui_lut_error);
                }
                return 0;
            }
            if (vcl.dirty_curve || vcl.dirty_tone || vcl.dirty_va)
                vcl.step = VCL_STEP_APPLY_RESTORE;
            else
                vcl.step = vcl.has_curve ? VCL_STEP_STAGE_CURVE :
                           vcl.has_va ? VCL_STEP_STAGE_VA : VCL_STEP_COMMIT;
            continue;
        default:
            return submit_step(api, vcl.step) == FX_OK;
        }
    }
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;

    if (vcl.owner != api->owner || vcl.generation != api->generation)
        reset_runtime(api);
    ++vcl.diag_loops;

    int first_stop = api->event == FX_EVENT_STOP && !vcl.stopping;
    if (first_stop) {
        vcl.stopping = 1u;
        vcl.armed = 0u;
        vcl.cleanup_needed = 1u;
        vcl.cleanup_retry_at = 0u;
        vcl.stock_tone_pending = 0u;
        if (vcl.step == VCL_STEP_STAGE_CURVE || vcl.step == VCL_STEP_STAGE_VA ||
            vcl.step == VCL_STEP_COMMIT || vcl.step == VCL_STEP_APPLY_RESTORE)
            vcl.force_restore = 1u;
    } else if (!vcl.stopping && api->event == FX_EVENT_ACTION &&
               api->event_value < VCL_LOG_COUNT) {
        vcl.queued_log = api->event_value;
    }
    if (vcl.stopped)
        return 0;

    if (vcl.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&vcl.client, api, &reply);
        if (taken == FX_BUSY && !first_stop)
            return 0;
        if (first_stop && !vcl.cleaning) {
            /* The worker may discard the last reply before sending STOP.
             * Retain newly opened handles, but never chain another read,
             * menu choice or apply request during shutdown. */
            vcl.client.pending = 0u;
            if (taken == FX_OK && reply.result == FX_OK) {
                if (vcl.step == VCL_STEP_ALIAS_OPEN || vcl.step == VCL_STEP_CFG_OPEN || vcl.step == VCL_STEP_LUT_OPEN)
                    vcl.file_handle = reply.value[0];
                else if (vcl.step == VCL_STEP_ALIAS_CLOSE || vcl.step == VCL_STEP_CFG_CLOSE || vcl.step == VCL_STEP_LUT_CLOSE)
                    vcl.file_handle = 0u;
                else if (vcl.step == VCL_STEP_DIR_OPEN)
                    vcl.ui_dir_handle = reply.value[0];
                else if (vcl.step == VCL_STEP_DIR_CLOSE)
                    vcl.ui_dir_handle = 0u;
            }
            start_cleanup();
            (void)run_cleanup(api);
            return 0;
        }
        if (taken != FX_OK) {
            vcl.client.pending = 0u;
            if ((vcl.step >= VCL_STEP_DIR_OPEN && vcl.step <= VCL_STEP_DIR_CLOSE) ||
                (vcl.step >= VCL_STEP_CFG_OPEN && vcl.step <= VCL_STEP_CFG_CLOSE) ||
                (vcl.step == VCL_STEP_UI_WAIT && vcl.ui_phase == VCL_UI_PHASE_CFG_WRITE)) {
                zero_bytes(&reply, sizeof(reply));
                reply.result = taken;
                handle_reply(api, &reply);
            } else if (vcl.step == VCL_STEP_UI_WAIT) {
                uint32_t restore = vcl.ui_phase == VCL_UI_PHASE_DIAG ?
                    vcl.diag_saved_step : VCL_STEP_IDLE;
                if (vcl.ui_phase == VCL_UI_PHASE_DIAG)
                    vcl.diag_saved_step = VCL_STEP_IDLE;
                vcl.ui_phase = VCL_UI_PHASE_NONE;
                vcl.step = restore;
            } else if (vcl.step == VCL_STEP_MENU_WAIT) {
                if (vcl.menu_phase == VCL_MENU_LIST_UPLOAD) {
                    vcl.menu_file_drain |= 1u << vcl.menu_sub_active;
                    vcl.menu_file_list_offset = 0u;
                }
                vcl.menu_phase = VCL_MENU_IDLE;
                vcl.step = VCL_STEP_IDLE;
                vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
            }
            return 0;
        }
        handle_reply(api, &reply);
        if (vcl.stopping)
            vcl.cleanup_needed = 1u;
        if (vcl.cleanup_needed && !is_cleanup_step(vcl.step) &&
            vcl.step != VCL_STEP_MENU_WAIT && !vcl.stopped)
            start_cleanup();
        else if (vcl.cleanup_needed && vcl.cleaning)
            vcl.cleanup_needed = 0u;
        if (vcl.stopped || vcl.client.pending)
            return 0;
        /* Chain the next active IPC step in the same entry call so
         * fx_worker_pace_reply() sees sequence == prev+1 and continues
         * without a 100 ms idle sleep between every single step. */
        if (reply.result != (uint32_t)FX_OK &&
            !vcl.cleanup_needed && !vcl.cleaning &&
            !vcl.cycle_requested && !vcl.lut_bg_loading &&
            !vcl.ui_scan_wanted && !vcl.gate_set_pending &&
            !vcl.menu_update_pending && !vcl.menu_va_update_pending &&
            !vcl.menu_persist_pending && !vcl.ui_save_wanted &&
            !vcl.menu_file_list_dirty && !vcl.menu_sub_upd_mask &&
            !vcl.ui_dirty && !vcl.ui_poll_due && vcl.queued_log == VCL_LOG_COUNT &&
            vcl.step == VCL_STEP_IDLE)
            return 0;
        if (!vcl.ready && api->time_ms < vcl.setup_retry_at)
            return 0;
        /* Fall through to submit next step immediately. */
    }

    if (vcl.stopping || vcl.cleanup_needed) {
        if (!vcl.cleaning)
            start_cleanup();
        else
            vcl.cleanup_needed = 0u;
        (void)run_cleanup(api);
        return 0;
    }
    if (vcl.cleaning) {
        (void)run_cleanup(api);
        return 0;
    }
    /* Keep a file read and its commit bound to one Log until the transaction ends. */
    if (vcl.queued_log < VCL_LOG_COUNT && vcl.step == VCL_STEP_IDLE) {
        (void)accept_log_choice(vcl.queued_log);
        vcl.queued_log = VCL_LOG_COUNT;
    }
    /* Declare menu rows FIRST so S-Log3/Log3G10 and View Assist appear even
     * if one of the 6 runtime services is delayed or failing. Not in the middle
     * of an apply cycle, which would start over. */
    if ((menu_row_due(api, 0u) || menu_row_due(api, 1u) ||
         menu_row_due(api, 2u + VCL_SUB_COUNT) ||
         menu_row_due(api, 3u + VCL_SUB_COUNT)) &&
        (!vcl.ready || vcl.step == VCL_STEP_IDLE) &&
        api->time_ms >= vcl.menu_retry_at) {
        run_menu_tail(api);
        if (vcl.client.pending)
            return 0;
    }
    if (vcl.color_binding && !vcl.cycle_requested &&
        (!vcl.ready || vcl.step == VCL_STEP_IDLE) &&
        (vcl.diag_dirty ||
         (vcl.ready && api->time_ms >= vcl.diag_last_ms + 1000u))) {
        uint32_t saved_step = vcl.step;
        if (submit_ui_phase(api, VCL_UI_PHASE_DIAG) == FX_OK) {
            vcl.diag_saved_step = saved_step;
            vcl.ui_phase = VCL_UI_PHASE_DIAG;
            vcl.step = VCL_STEP_UI_WAIT;
            return 0;
        }
    }
    if (!vcl.ready) {
        if (api->time_ms >= vcl.setup_retry_at) {
            (void)run_setup(api);
            return 0;
        }
        run_menu_tail(api);
        return 0;
    }
    if (vcl.step == VCL_STEP_COLOR_STATUS) {
        (void)submit_step(api, VCL_STEP_COLOR_STATUS);
        return 0;
    }
    if (!vcl.gate_value_ready) {
        run_menu_tail(api);
        return 0;
    }
    if (vcl.client.pending)
        return 0;
    if (vcl.gate_set_pending) {
        run_menu_tail(api);
        return 0;
    }
    if (vcl.cleaning || vcl.stopping || vcl.cleanup_needed) {
        if (!vcl.cleaning)
            start_cleanup();
        else
            vcl.cleanup_needed = 0u;
        (void)run_cleanup(api);
        return 0;
    }
    /* One optional manifest per module generation, before any LUT transaction. */
    if (vcl.step == VCL_STEP_IDLE && vcl.legacy_gate_on && !vcl.alias_tried) {
        vcl.alias_tried = 1u;
        vcl.step = VCL_STEP_ALIAS_OPEN;
    }
    if (vcl.step >= VCL_STEP_ALIAS_OPEN && vcl.step <= VCL_STEP_ALIAS_CLOSE) {
        if (submit_step(api, vcl.step) != FX_OK && vcl.step == VCL_STEP_ALIAS_OPEN)
            vcl.step = VCL_STEP_IDLE;
        return 0;
    }
    if (vcl.resume_wait && vcl.legacy_gate_on && !vcl.cycle_requested &&
        vcl.step == VCL_STEP_IDLE && api->time_ms >= vcl.resume_at) {
        vcl.resume_at = api->time_ms + 2000u;
        if ((saved_log() || nlog_lut_wanted()) &&
            !vcl.dirty_curve && !vcl.dirty_va) {
            vcl.resume_wait = 0u;
            vcl.resume = 1u;
            vcl.cycle_requested = 1u;
        }
    }
    if (vcl.cycle_requested && vcl.legacy_gate_on &&
        (vcl.step != VCL_STEP_IDLE || (api->time_ms >= vcl.apply_retry_at &&
                                      api->time_ms >= vcl.cfg_retry_at)) &&
        !(vcl.step >= VCL_STEP_DIR_OPEN && vcl.step <= VCL_STEP_DIR_CLOSE)) {
        (void)run_apply(api);
        return 0;
    }
    if (vcl.lut_bg_loading &&
        vcl.step >= VCL_STEP_LUT_OPEN && vcl.step <= VCL_STEP_LUT_CLOSE) {
        if (submit_step(api, vcl.step) != FX_OK) {
            vcl.lut_bg_loading = 0u;
            vcl.lut_load_done = 1u;
            vcl.step = VCL_STEP_IDLE;
            vcl.ui_dirty = 1u;
        }
        return 0;
    }
    if (vcl.step >= VCL_STEP_DIR_OPEN && vcl.step <= VCL_STEP_DIR_CLOSE) {
        FxResult result = submit_step(api, vcl.step);
        if (result != FX_OK) {
            if (vcl.step == VCL_STEP_DIR_NEXT) {
                vcl.scan_error = result;
                vcl.step = VCL_STEP_DIR_CLOSE;
            } else {
                finish_scan(api, result);
            }
        }
        return 0;
    }
    if (vcl.menu_persist_pending || vcl.menu_update_pending ||
        vcl.menu_va_update_pending || vcl.menu_gate_update_pending) {
        run_menu_tail(api);
        return 0;
    }
    /* An apply cycle stops before LUT.CFG when the video format has no Log
     * mode (N-RAW, 8-bit). The menu must still show and keep the choices. */
    if (vcl.legacy_gate_on && !vcl.cfg_valid && !vcl.cfg_read &&
        vcl.step == VCL_STEP_IDLE && api->time_ms >= vcl.cfg_retry_at) {
        vcl.cfg_only = 1u;
        vcl.step = VCL_STEP_CFG_OPEN;
    }
    if (vcl.cfg_only) {
        if (submit_step(api, vcl.step) != FX_OK) {
            vcl.cfg_only = 0u;
            vcl.step = VCL_STEP_IDLE;
        }
        return 0;
    }
    /* Not before LUT.CFG was read: defaults would replace the user's file. */
    if (!vcl.candidate && vcl.ui_save_wanted && vcl.legacy_gate_on &&
        (vcl.cfg_valid || vcl.cfg_read) &&
        api->time_ms >= vcl.ui_save_retry_at) {
        FxResult result = vcl.cfg_write_blocked ? FX_STATE : submit_cfg_write(api);
        if (result == FX_OK) {
            vcl.ui_phase = VCL_UI_PHASE_CFG_WRITE;
            vcl.step = VCL_STEP_UI_WAIT;
        } else {
            save_result(api, result);
        }
        return 0;
    }
    if (!vcl.ui_format_ready && api->time_ms >= vcl.fmt_retry_at &&
        !vcl.fmt_tried) {
        if (submit_ui_phase(api, VCL_UI_PHASE_QUERY_FORMAT) == FX_OK) {
            vcl.ui_phase = VCL_UI_PHASE_QUERY_FORMAT;
            vcl.step = VCL_STEP_UI_WAIT;
            return 0;
        }
    }
    if (vcl.ui_dirty) {
        if (submit_ui_phase(api, VCL_UI_PHASE_PUBLISH) == FX_OK) {
            vcl.ui_phase = VCL_UI_PHASE_PUBLISH;
            vcl.step = VCL_STEP_UI_WAIT;
        }
        return 0;
    }
    /* Publish the applied curve and save it before walking a potentially long folder. */
    if (vcl.step == VCL_STEP_IDLE &&
        ((vcl.legacy_gate_on && vcl.ui_scan_wanted) ||
         (vcl.scan_retry_at && api->time_ms >= vcl.scan_retry_at) ||
         (vcl.ui_format_ready && !vcl.ui_scan_done && !vcl.scan_error && !vcl.menu_file_list_dirty))) {
        start_scan();
        FxResult result = submit_step(api, VCL_STEP_DIR_OPEN);
        if (result != FX_OK) finish_scan(api, result);
        return 0;
    }
    if ((vcl.menu_file_list_dirty || vcl.menu_sub_upd_mask) &&
        api->time_ms >= vcl.menu_retry_at) {
        run_menu_tail(api);
        if (vcl.client.pending)
            return 0;
    }
    if (vcl.ui_poll_due) {
        vcl.ui_poll_due = 0u;
        if (submit_ui_phase(api, VCL_UI_PHASE_POLL) == FX_OK) {
            vcl.ui_phase = VCL_UI_PHASE_POLL;
            vcl.step = VCL_STEP_UI_WAIT;
            return 0;
        }
    }
    if (api->time_ms >= vcl.gate_poll_at) {
        vcl.gate_poll_at = api->time_ms + VCL_MENU_POLL_MS;
        run_menu_tail(api);
        if (vcl.client.pending)
            return 0;
    }
    if (!vcl.ui_format_ready && api->time_ms >= vcl.fmt_retry_at) {
        if (submit_ui_phase(api, VCL_UI_PHASE_QUERY_FORMAT) == FX_OK) {
            vcl.ui_phase = VCL_UI_PHASE_QUERY_FORMAT;
            vcl.step = VCL_STEP_UI_WAIT;
            return 0;
        }
    }
    if (submit_ui_phase(api, VCL_UI_PHASE_POLL) == FX_OK) {
        vcl.ui_phase = VCL_UI_PHASE_POLL;
        vcl.step = VCL_STEP_UI_WAIT;
    }
    return 0;
}
