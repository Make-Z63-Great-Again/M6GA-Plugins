#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "nefx_merge_core.h"
#include "pixel_shift_file.h"
#include "pixel_shift_menu.h"
#include "pixel_shift_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "pxshift.gate",
    .gate_id = "pixel_shift_merge",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 40,
    .title_zh = u"像素位移合成",
    .title_en = u"Pixel shift",
    .help_zh = u"机内合并多张像素位移照片",
    .help_en = u"In-camera pixel shift merge",
};

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

/*
 * Pixel-shift WLM runtime.
 *
 * Group, mask, validation, policy and menu state live here. The v2 Port
 * binding provides only bounded privileged operations: paced directory
 * scan, selected scan-index handoff, one merge step per call, and a
 * monotonic completion sequence.
 * Services: camera.photo.pixel_shift v2, z63.gate v1, z63.menu v1.
 */

_Static_assert(FX_Z63_GATE_VERSION == 1u, "pixel_shift gate ABI");
_Static_assert(FX_Z63_MENU2_VERSION == 2u, "pixel_shift menu v2 ABI");

static void px_m2_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static void px_m2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

__attribute__((unused)) static FxResult px_m2_register(FxSdkClient *c, const FxServiceModule *api, uint64_t b) {
    static const uint16_t k_title_zh[] = u"像素位移合成";
    static const uint16_t k_title_en[] = u"Pixel shift";
    static const uint16_t k_opt[] = u"待机";
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    px_m2_copy_id(row.id, "pxshift.state");
    row.place = FX_Z63_MENU_PLACE_CAT_PHOTO;
    row.control = FX_Z63_MENU2_CONTROL_STATUS;
    row.order = 20;
    px_m2_copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_title_zh);
    px_m2_copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_title_en);
    px_m2_copy_u16(row.options[0], FX_Z63_MENU2_OPTION_UTF16, k_opt);
    row.option_count = 1u;
    row.visible = 1u;
    row.enabled = 1u;
    return fx_sdk_z63_menu2_register(c, api, b, &row);
}

static FxResult px_m2_update(FxSdkClient *c, const FxServiceModule *api, uint64_t b,
                             uint32_t handle, uint32_t visible, uint32_t active) {
    static const uint16_t k_idle[] = u"待机";
    static const uint16_t k_run[] = u"运行中";
    FxZ63Menu2Update upd = {0};
    upd.handle = handle;
    upd.visible = visible ? 1u : 0u;
    upd.enabled = 1u;
    px_m2_copy_u16(upd.options[0], FX_Z63_MENU2_OPTION_UTF16, active ? k_run : k_idle);
    return fx_sdk_z63_menu2_update(c, api, b, &upd);
}
_Static_assert(FX_Z63_PIXEL_SHIFT_VERSION == 2u, "pixel_shift service ABI");
_Static_assert(FX_Z63_PIXEL_SHIFT_MAX_FRAMES == PXS_MAX_FRAMES,
               "pixel_shift frame limit");
_Static_assert(FX_Z63_PIXEL_SHIFT_PATH_BYTES == PXS_PATH_BYTES,
               "pixel_shift path limit");
_Static_assert((uint32_t)PXS_MERGE_IDLE == FX_Z63_PIXEL_SHIFT_IDLE &&
               (uint32_t)PXS_MERGE_RUNNING == FX_Z63_PIXEL_SHIFT_RUNNING &&
               (uint32_t)PXS_MERGE_DONE == FX_Z63_PIXEL_SHIFT_DONE &&
               (uint32_t)PXS_MERGE_FAILED == FX_Z63_PIXEL_SHIFT_FAILED &&
               (uint32_t)PXS_MERGE_CANCELLED == FX_Z63_PIXEL_SHIFT_CANCELLED,
               "pixel_shift merge state ABI");
_Static_assert(sizeof(FxZ63PixelShiftStatus) == 36u,
               "pixel_shift status ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanEntry) == 160u,
               "pixel_shift scan entry ABI");

enum {
    PX_OP_OPEN_GATE = 1,
    PX_OP_GATE_GET,
    PX_OP_OPEN_MENU,
    PX_OP_MENU_REGISTER,
    PX_OP_MENU_SHOW,
    PX_OP_OPEN_PIXEL,
    PX_OP_SCAN_BEGIN,
    PX_OP_SCAN_NEXT,
    PX_OP_STATUS,
    PX_OP_ACTION_SELECT,
    PX_OP_RUN_REPLY,
    PX_OP_STEP,
    PX_OP_DISPATCH,
    PX_OP_ACTIVE,
    PX_OP_CLOSE_PIXEL,
    PX_OP_FAIL_CLOSED,
    PX_OP_STOP_CANCEL,
    PX_OP_STOP_SCAN,
    PX_OP_STOP_SELECT,
    PX_OP_STOP_GATE,
    PX_OP_STOP_PERSIST,
    PX_OP_STOP_DISPATCH,
    PX_OP_STOP_HIDE,
    PX_OP_STOP_UNREGISTER,
    PX_OP_STOP_CLOSE_PIXEL,
    PX_OP_STOP_CLOSE_GATE,
    PX_OP_STOP_CLOSE_MENU,
    PX_OP_STOPPED
};

typedef struct {
    FxSdkClient client;
    uint32_t owner, generation;
    uint32_t op, ready, setup_done, stopping, stopped;
    uint32_t gate_on, need_scan, scanned, status_valid;
    uint32_t menu_handle, menu_visible;
    uint32_t menu_value, menu_value_valid, dispatch_value;
    uint64_t gate_binding, pixel_binding, menu_binding;

    uint32_t frame_count, raw_count, group_size, selected_mask;
    uint32_t preferred_raw, last_completion_sequence, runner_present;
    uint32_t busy, merge_state, last_result;
    uint32_t progress_staged, progress_total, run_active;
    uint32_t merge_unsupported, requested_action, requested_index;
    pxs_frame raw_frames[PXS_MAX_FRAMES];
    pxs_frame frames[PXS_MAX_FRAMES];
    uint32_t order[PXS_MAX_FRAMES];

    uint32_t pending_kind, pending_index, pending_group, pending_mask;
    uint32_t stop_select_done;
} PxRuntime;

static PxRuntime px;
static uint32_t policy_checked;

static int text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int is_stop_op(uint32_t op)
{
    return op >= PX_OP_STOP_CANCEL && op <= PX_OP_STOPPED;
}

static int dummy_open(void *ctx, const char *path)
{
    (void)ctx;
    (void)path;
    return -1;
}

static int dummy_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length)
{
    (void)ctx;
    (void)fd;
    (void)bytes;
    (void)length;
    return -1;
}

static int dummy_close(void *ctx, int fd)
{
    (void)ctx;
    (void)fd;
    return -1;
}

static int dummy_exists(void *ctx, const char *path)
{
    (void)ctx;
    (void)path;
    return 0;
}

static int dummy_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    (void)from;
    (void)to;
    return -1;
}

static int dummy_remove(void *ctx, const char *path)
{
    (void)ctx;
    (void)path;
    return -1;
}

static int policy_self_check(void)
{
    uint32_t next_group = 0u;
    uint32_t next_mask = 0u;
    uint32_t count = 0u;
    uint32_t pixels = 0u;
    char output[64];
    char final_copy[PXS_PATH_BYTES];
    char temp_path[PXS_PATH_BYTES + 8u];
    pxs_frame frames[2];
    const char *paths[2] = {"B.NEF", "A.NEF"};
    const uint64_t bytes[2] = {2u, 1u};
    const pxs_nefx_metadata meta = {
        2u, 2u, 4u, 16u, 1u, 0u, 0u, 0u, 0u, 8u
    };
    uint8_t header[PXS_NEFX_HEADER_BYTES];
    pxs_sink_state sink = {0u, 1u, 1, 16u, 0u};
    nefx_job job;
    nefx_output planned;
    uint32_t action = 0u;
    uint32_t index = 0u;
    const FxPixelNefxFileOps ops = {
        0, dummy_open, dummy_write, dummy_close,
        dummy_exists, dummy_rename, dummy_remove
    };
    FxPixelNefxFileSink file_sink;
    nefx_sink bound;

    if (!pxs_allowed(1, 1) || !pxs_editable(1, 1, 0) ||
        pxs_editable(1, 1, 1))
        return 0;
    if (!pxs_supported_group(4u) || pxs_supported_group(5u) ||
        pxs_effective_group(0u) != PXS_GROUP_DEFAULT ||
        pxs_next_group(4u) != 8u || pxs_preferred_group(3u) != 32u ||
        pxs_preferred_group(4u) != 0u)
        return 0;
    if (pxs_selected_count(0x5u) != 2u ||
        !pxs_cycle_group(4u, 1, &next_group, &next_mask) ||
        next_group != 8u || next_mask != 0u)
        return 0;
    uint32_t mask = 0u;
    if (!pxs_toggle_frame(0u, 3u, 32u, 1, &mask) || mask != 8u ||
        !pxs_clear_frames(1, &mask) || mask != 0u)
        return 0;
    if (!pxs_group_valid(1, 4u, 0xfu, 8u, &next_group) ||
        next_group != 4u ||
        !pxs_merge_request_valid(1, 4u, 0xfu, 8u, 4u, &next_group) ||
        pxs_run_preflight(1, 4u, 0xfu, 8u, 0, 1, &next_group) !=
            PXS_RUN_OK ||
        pxs_run_preflight(1, 4u, 0xfu, 8u, 0, 0, &next_group) !=
            PXS_RUN_CAPABILITY)
        return 0;
    if (pxs_merge_state(1, 0) != PXS_MERGE_DONE ||
        pxs_merge_state(0, 1) != PXS_MERGE_CANCELLED ||
        pxs_run_state(0) != PXS_MERGE_FAILED ||
        pxs_on_complete_state(1u, 0, PXS_MERGE_DONE) != PXS_MERGE_FAILED ||
        pxs_reset_state(0, PXS_MERGE_FAILED) != PXS_MERGE_IDLE ||
        !pxs_progress_total(640u, 480u, &pixels) || pixels != 307200u)
        return 0;
    if (!pxs_is_nef_name("DSC_0001.nef") ||
        !pxs_frame_path_valid("A:\\DCIM\\DSC_0001.NEF") ||
        !pxs_output_path("A:\\DCIM\\DSC_0001.NEF", output,
                         (uint32_t)sizeof(output)) || output[0] != 'A' ||
        !pxs_set_frames(frames, paths, bytes, 2u, &count) || count != 2u ||
        !pxs_sort_frames(frames, count) || frames[0].path[0] != 'A' ||
        !pxs_nefx_header_encode(&meta, header) || header[0] != 'F' ||
        !pxs_sink_prepare_paths("A:\\DCIM\\X_MERGED.NEFX", 4u, final_copy,
                                (uint32_t)sizeof(final_copy), temp_path,
                                (uint32_t)sizeof(temp_path)))
        return 0;
    if (!pxs_sink_can_begin(1, 1, sink.state))
        return 0;
    sink.state = 1u;
    pixels = 0u;
    if (!pxs_sink_stage_length(&sink, 1, 1, 4u, &pixels) || pixels != 8u)
        return 0;
    sink.written = 16u;
    if (!pxs_sink_can_commit(&sink, 1, 0) ||
        !pxs_sink_abort_removes_temp(1u))
        return 0;

    memset(&job, 0, sizeof(job));
    job.width = 4u;
    job.height = 4u;
    job.frame_count = 4u;
    job.sample_bits = 14u;
    job.cfa = NEFX_RGGB;
    job.layout = NEFX_LAYOUT_RGB;
    job.shift[1].dx = 1;
    job.shift[2].dy = 1;
    job.shift[3].dx = 1;
    job.shift[3].dy = 1;
    if (nefx_merge_plan(&job, &planned) != NEFX_OK ||
        planned.width != 3u || planned.height != 3u)
        return 0;
    if (!fx_pixel_nefx_file_sink_prepare(
            &file_sink, &ops, "A:\\DCIM\\X_MERGED.NEFX", 4u))
        return 0;
    fx_pixel_nefx_file_sink_bind(&file_sink, &bound);
    if (!bound.begin || !bound.stage || !bound.commit || !bound.abort)
        return 0;
    if (!pxm_decode_action(16u, &action, &index) ||
        action != PXM_ACTION_TOGGLE || index != 0u ||
        pxm_stock() != pxm_pack(PXS_GROUP_DEFAULT, 0u, 0u,
                                PXS_MERGE_IDLE, 0u, 0u, 0u))
        return 0;
    return 1;
}

static int decode_status(const FxServiceReply *reply,
                         FxZ63PixelShiftStatus *out)
{
    if (!reply || !out ||
        reply->bytes != (uint32_t)sizeof(FxZ63PixelShiftStatus))
        return 0;
    out->busy = read_le32(reply->data + 0u);
    out->merge_state = read_le32(reply->data + 4u);
    out->last_result = read_le32(reply->data + 8u);
    out->progress_staged = read_le32(reply->data + 12u);
    out->progress_total = read_le32(reply->data + 16u);
    out->completion_sequence = read_le32(reply->data + 20u);
    out->runner_present = read_le32(reply->data + 24u);
    out->scan_active = read_le32(reply->data + 28u);
    out->reserved = read_le32(reply->data + 32u);
    return 1;
}

static int status_fields_valid(const FxZ63PixelShiftStatus *status)
{
    return status->busy <= 1u &&
           status->merge_state <= PXS_MERGE_CANCELLED &&
           status->progress_staged <= status->progress_total &&
           status->runner_present <= 1u &&
           status->scan_active <= 1u &&
           status->reserved == 0u;
}

static uint32_t derived_merge_state(const FxZ63PixelShiftStatus *status)
{
    if (status->busy)
        return PXS_MERGE_RUNNING;
    if (status->merge_state == FX_Z63_PIXEL_SHIFT_CANCELLED)
        return pxs_merge_state(0, 1);
    if (status->merge_state == FX_Z63_PIXEL_SHIFT_DONE)
        return pxs_merge_state(1, 0);
    if (status->merge_state == FX_Z63_PIXEL_SHIFT_FAILED)
        return pxs_run_state(0);
    return pxs_reset_state(0, px.merge_state);
}

static int apply_status(const FxZ63PixelShiftStatus *status)
{
    if (!status_fields_valid(status))
        return 0;
    px.busy = status->busy;
    px.last_result = status->last_result;
    px.progress_staged = status->progress_staged;
    px.progress_total = status->progress_total;
    px.runner_present = status->runner_present;
    if (status->runner_present)
        px.merge_unsupported = 0u;
    int notified = status->completion_sequence != px.last_completion_sequence;
    px.last_completion_sequence = status->completion_sequence;
    if (status->busy || notified)
        px.merge_state = derived_merge_state(status);
    else if (status->merge_state == FX_Z63_PIXEL_SHIFT_IDLE)
        px.merge_state = pxs_reset_state(0, px.merge_state);
    else
        px.merge_state = status->merge_state;
    px.status_valid = 1u;
    px.run_active = px.busy &&
                    px.merge_state == PXS_MERGE_RUNNING ? 1u : 0u;
    if (!px.busy && notified)
        px.merge_unsupported = 0u;
    return 1;
}

static uint32_t current_menu_value(void)
{
    if (!px.gate_on || !px.scanned || !px.status_valid || px.busy)
        return px.gate_on && px.busy && px.scanned
            ? pxm_pack(pxs_effective_group(px.group_size),
                       pxs_selected_count(px.selected_mask),
                       px.frame_count, px.merge_state, 1u, 1u,
                       px.merge_unsupported)
            : pxm_stock();
    return pxm_pack(pxs_effective_group(px.group_size),
                    pxs_selected_count(px.selected_mask),
                    px.frame_count, px.merge_state,
                    pxs_allowed(1, px.gate_on != 0u) ? 1u : 0u,
                    px.busy ? 1u : 0u, px.merge_unsupported);
}

static int submit_dispatch(const FxServiceModule *api, uint32_t value)
{
    if (!px.menu_handle || !px.menu_visible || !px.menu_binding)
        return 0;
    if (px_m2_update(&px.client, api, px.menu_binding,
                     px.menu_handle, px.menu_visible,
                     px.run_active ? 1u : 0u) != FX_OK)
        return 0;
    px.dispatch_value = value;
    px.op = PX_OP_DISPATCH;
    return 1;
}

static int maybe_dispatch(const FxServiceModule *api)
{
    if (px.stopping)
        return 0;
    uint32_t desired = current_menu_value();
    if (!px.menu_handle || !px.menu_visible ||
        (px.menu_value_valid && px.menu_value == desired))
        return 0;
    return submit_dispatch(api, desired);
}

static void settle(const FxServiceModule *api)
{
    if (!maybe_dispatch(api))
        px.op = PX_OP_GATE_GET;
}

static void fail_to_stock(const FxServiceModule *api)
{
    px.status_valid = 0u;
    px.run_active = 0u;
    px.busy = 0u;
    px.merge_unsupported = 0u;
    px.requested_action = 0u;
    if (!maybe_dispatch(api))
        px.op = PX_OP_ACTIVE;
}

static void clear_local_state(void)
{
    px.gate_on = 0u;
    px.need_scan = 0u;
    px.scanned = 0u;
    px.status_valid = 0u;
    px.frame_count = 0u;
    px.raw_count = 0u;
    px.group_size = PXS_GROUP_DEFAULT;
    px.selected_mask = 0u;
    px.busy = 0u;
    px.merge_state = PXS_MERGE_IDLE;
    px.last_result = 0u;
    px.progress_staged = 0u;
    px.progress_total = 0u;
    px.run_active = 0u;
    px.merge_unsupported = 0u;
    px.runner_present = 0u;
    px.requested_action = 0u;
}

static int build_selection(uint32_t mask, FxZ63PixelShiftSelection *selection)
{
    if (!selection)
        return 0;
    memset(selection, 0, sizeof(*selection));
    for (uint32_t i = 0u; i < px.frame_count; ++i) {
        if ((mask & (UINT32_C(1) << i)) == 0u)
            continue;
        if (selection->count >= PXS_MAX_FRAMES)
            return 0;
        selection->scan_index[selection->count++] = px.order[i];
    }
    return 1;
}

static int finish_scan(void)
{
    const char *paths[PXS_MAX_FRAMES];
    uint64_t bytes[PXS_MAX_FRAMES];
    for (uint32_t i = 0u; i < px.raw_count; ++i) {
        if (!pxs_frame_path_valid(px.raw_frames[i].path))
            return 0;
        paths[i] = px.raw_frames[i].path;
        bytes[i] = px.raw_frames[i].bytes;
        memcpy(px.frames[i].path, px.raw_frames[i].path,
               sizeof(px.frames[i].path));
        px.frames[i].bytes = px.raw_frames[i].bytes;
    }
    uint32_t frame_count = 0u;
    if (!pxs_set_frames(px.frames, paths, bytes, px.raw_count, &frame_count) ||
        frame_count != px.raw_count ||
        !pxs_sort_frames(px.frames, frame_count))
        return 0;
    for (uint32_t i = 0u; i < frame_count; ++i) {
        uint32_t found = UINT32_MAX;
        for (uint32_t j = 0u; j < px.raw_count; ++j) {
            if (text_eq(px.frames[i].path, px.raw_frames[j].path)) {
                found = j;
                break;
            }
        }
        if (found == UINT32_MAX)
            return 0;
        px.order[i] = found;
    }
    px.frame_count = frame_count;
    px.selected_mask = 0u;
    {
        uint32_t preferred_group = pxs_preferred_group(px.preferred_raw);
        if (preferred_group)
            px.group_size = preferred_group;
    }
    px.scanned = 1u;
    px.need_scan = 0u;
    px.merge_state = PXS_MERGE_IDLE;
    px.last_result = 0u;
    px.busy = 0u;
    px.run_active = 0u;
    px.merge_unsupported = 0u;
    px.progress_staged = 0u;
    px.progress_total = 0u;
    return 1;
}

static void finish_action_select(const FxServiceModule *api, FxResult result)
{
    if (result == FX_OK) {
        px.group_size = px.pending_group;
        px.selected_mask = px.pending_mask;
        px.pending_kind = PXM_ACTION_NONE;
        px.pending_index = UINT32_MAX;
        settle(api);
        return;
    }
    px.pending_kind = PXM_ACTION_NONE;
    px.pending_index = UINT32_MAX;
    fail_to_stock(api);
}

static void finish_run(const FxServiceModule *api, FxResult result,
                       const FxServiceReply *reply)
{
    if (result == FX_OK) {
        FxZ63PixelShiftStatus status;
        if (!decode_status(reply, &status) || !apply_status(&status)) {
            fail_to_stock(api);
            return;
        }
        px.merge_unsupported = 0u;
        if (px.run_active) {
            if (!maybe_dispatch(api))
                px.op = PX_OP_STEP;
        } else if (!maybe_dispatch(api)) {
            px.op = PX_OP_GATE_GET;
        }
        return;
    }
    px.run_active = 0u;
    px.busy = 0u;
    px.last_result = (uint32_t)result;
    px.merge_state = PXS_MERGE_FAILED;
    if (result == FX_CAPABILITY)
        px.merge_unsupported = PXM_MENU_MERGE_UNSUPPORTED;
    settle(api);
}

static void execute_action(const FxServiceModule *api)
{
    uint32_t action = px.requested_action;
    uint32_t index = px.requested_index;
    px.requested_action = 0u;
    px.requested_index = UINT32_MAX;
    if (!action || !px.gate_on || !px.scanned || px.busy || px.run_active) {
        settle(api);
        return;
    }
    int editable = pxs_editable(1, px.gate_on != 0u, px.busy != 0u);
    uint32_t next_group = px.group_size;
    uint32_t next_mask = px.selected_mask;
    int submit = 0;
    if (action == PXM_ACTION_CYCLE_SIZE) {
        submit = pxs_cycle_group(px.group_size, editable, &next_group,
                                 &next_mask);
    } else if (action == PXM_ACTION_CLEAR) {
        submit = pxs_clear_frames(editable, &next_mask);
        next_group = px.group_size;
    } else if (action == PXM_ACTION_TOGGLE) {
        submit = pxs_toggle_frame(px.selected_mask, index, px.frame_count,
                                  editable, &next_mask);
        next_group = px.group_size;
    } else if (action == PXM_ACTION_RESCAN) {
        if (!editable) {
            settle(api);
            return;
        }
        px.need_scan = 1u;
        px.scanned = 0u;
        px.status_valid = 0u;
        px.selected_mask = 0u;
        px.merge_state = PXS_MERGE_IDLE;
        px.last_result = 0u;
        px.merge_unsupported = 0u;
        if (!maybe_dispatch(api))
            px.op = PX_OP_SCAN_BEGIN;
        return;
    } else if (action == PXM_ACTION_MERGE) {
        uint32_t selected = 0u;
        pxs_run_result run = pxs_run_preflight(
            1, px.group_size, px.selected_mask, px.frame_count,
            px.busy != 0u, px.runner_present != 0u, &selected);
        (void)selected;
        if (run == PXS_RUN_STATE) {
            px.merge_unsupported = 0u;
            settle(api);
            return;
        }
        if (run == PXS_RUN_CAPABILITY) {
            px.merge_unsupported = PXM_MENU_MERGE_UNSUPPORTED;
            px.last_result = (uint32_t)FX_CAPABILITY;
            px.merge_state = PXS_MERGE_FAILED;
            settle(api);
            return;
        }
        if (fx_sdk_z63_pixel_shift_run(&px.client, api,
                                       px.pixel_binding) == FX_OK) {
            px.op = PX_OP_RUN_REPLY;
            return;
        }
        px.last_result = (uint32_t)FX_STATE;
        px.merge_state = PXS_MERGE_FAILED;
        settle(api);
        return;
    }
    if (!submit) {
        settle(api);
        return;
    }
    FxZ63PixelShiftSelection selection;
    if (!build_selection(next_mask, &selection)) {
        settle(api);
        return;
    }
    px.pending_kind = action == PXM_ACTION_TOGGLE
        ? PXM_ACTION_TOGGLE : action;
    px.pending_index = action == PXM_ACTION_TOGGLE ? index : UINT32_MAX;
    px.pending_group = next_group;
    px.pending_mask = next_mask;
    if (fx_sdk_z63_pixel_shift_select(&px.client, api, px.pixel_binding,
                                      &selection) == FX_OK) {
        px.op = PX_OP_ACTION_SELECT;
        return;
    }
    px.pending_kind = PXM_ACTION_NONE;
    settle(api);
}

static void finish_scan_reply(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    if (reply->result != (uint32_t)FX_OK) {
        px.need_scan = 1u;
        px.scanned = 0u;
        fail_to_stock(api);
        return;
    }
    FxZ63PixelShiftScanEntry entry;
    if (reply->bytes != (uint32_t)sizeof(entry))
        goto invalid;
    memcpy(&entry, reply->data, sizeof(entry));
    if (entry.has_entry > 1u || entry.done > 1u ||
        entry.count > PXS_MAX_FRAMES || entry.reserved0 || entry.reserved1)
        goto invalid;
    if (entry.has_entry) {
        if (entry.index != px.raw_count || entry.index >= PXS_MAX_FRAMES ||
            entry.count != px.raw_count + 1u ||
            !pxs_frame_path_valid(entry.path))
            goto invalid;
        memcpy(px.raw_frames[entry.index].path, entry.path,
               sizeof(px.raw_frames[entry.index].path));
        px.raw_frames[entry.index].bytes =
            (uint64_t)entry.bytes_low | (uint64_t)entry.bytes_high << 32;
        px.raw_count = entry.count;
    }
    if (entry.done) {
        if (!finish_scan())
            goto invalid;
        px.op = PX_OP_STATUS;
    } else {
        px.op = PX_OP_SCAN_NEXT;
    }
    return;
invalid:
    px.need_scan = 1u;
    px.scanned = 0u;
    fail_to_stock(api);
}

static void begin_stop(void)
{
    px.stopping = 1u;
    px.requested_action = 0u;
    px.stop_select_done = 0u;
}

static void finish_reply(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    uint32_t op = px.op;
    FxResult result = (FxResult)reply->result;

    switch (op) {
    case PX_OP_OPEN_GATE:
        if (result == FX_OK && reply->value[0]) {
            px.gate_binding = reply->value[0];
            px.op = PX_OP_GATE_GET;
        }
        break;
    case PX_OP_GATE_GET:
        if (!px.setup_done) {
            if (result == FX_OK) {
                px.ready = 1u;
                px.gate_on = reply->value[0] ? 1u : 0u;
                px.op = PX_OP_OPEN_MENU;
            }
            break;
        }
        if (result != FX_OK) {
            fail_to_stock(api);
            break;
        }
        if (!reply->value[0]) {
            clear_local_state();
            if (px.pixel_binding && !px.stopping) {
                if (fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                                    px.pixel_binding, 0u, 0u, 0, 0u) ==
                    FX_OK) {
                    px.op = PX_OP_CLOSE_PIXEL;
                    break;
                }
                px.pixel_binding = 0u;
            }
            settle(api);
            break;
        }
        px.gate_on = 1u;
        if (!px.pixel_binding && !px.stopping) {
            if (fx_sdk_open(&px.client, api, FX_Z63_PIXEL_SHIFT_BINDING,
                            FX_Z63_PIXEL_SHIFT_VERSION) == FX_OK)
                px.op = PX_OP_OPEN_PIXEL;
            else
                fail_to_stock(api);
            break;
        }
        if (px.need_scan)
            px.op = PX_OP_SCAN_BEGIN;
        else if (px.run_active)
            px.op = PX_OP_STEP;
        else
            px.op = PX_OP_STATUS;
        break;
    case PX_OP_OPEN_PIXEL:
        if (result == FX_OK && reply->value[0]) {
            px.pixel_binding = reply->value[0];
            px.scanned = 0u;
            px.raw_count = 0u;
            px.frame_count = 0u;
            px.need_scan = 1u;
            px.status_valid = 0u;
            px.op = PX_OP_SCAN_BEGIN;
        } else {
            fail_to_stock(api);
        }
        break;
    case PX_OP_CLOSE_PIXEL:
        px.pixel_binding = 0u;
        settle(api);
        break;
    case PX_OP_OPEN_MENU:
        if (result == FX_OK && reply->value[0]) {
            px.menu_binding = reply->value[0];
            px.op = PX_OP_MENU_REGISTER;
        }
        break;
    case PX_OP_MENU_REGISTER:
        if (result == FX_OK && reply->value[0]) {
            px.menu_handle = (uint32_t)reply->value[0];
            px.op = PX_OP_MENU_SHOW;
        } else if (result == FX_STATE) {
            px.menu_handle = 0u;
            px.setup_done = 1u;
            if (px.gate_on && px.gate_binding && !px.stopping &&
                fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                    PXM_FEATURE_ID, 0u) == FX_OK) {
                px.op = PX_OP_FAIL_CLOSED;
            } else {
                px.gate_on = 0u;
                px.op = PX_OP_ACTIVE;
            }
        }
        break;
    case PX_OP_MENU_SHOW:
        if (result == FX_OK) {
            px.menu_visible = 1u;
            px.setup_done = 1u;
            px.op = PX_OP_GATE_GET;
        } else if (result == FX_STALE) {
            px.menu_handle = 0u;
            px.menu_visible = 0u;
            px.op = PX_OP_MENU_REGISTER;
        } else {
            px.menu_visible = 0u;
            px.setup_done = 1u;
            if (px.gate_on && px.gate_binding && !px.stopping &&
                fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                    PXM_FEATURE_ID, 0u) == FX_OK) {
                px.op = PX_OP_FAIL_CLOSED;
            } else {
                px.gate_on = 0u;
                px.op = PX_OP_ACTIVE;
            }
        }
        break;
    case PX_OP_FAIL_CLOSED:
        px.gate_on = 0u;
        px.status_valid = 0u;
        px.op = PX_OP_ACTIVE;
        break;
    case PX_OP_SCAN_BEGIN:
        if (result == FX_OK &&
            reply->bytes == (uint32_t)sizeof(FxZ63PixelShiftScanBegin)) {
            FxZ63PixelShiftScanBegin begin;
            memcpy(&begin, reply->data, sizeof(begin));
            if (begin.reserved) {
                fail_to_stock(api);
                break;
            }
            px.preferred_raw = begin.preferred_raw;
            px.raw_count = 0u;
            px.frame_count = 0u;
            px.selected_mask = 0u;
            px.scanned = 0u;
            px.op = PX_OP_SCAN_NEXT;
        } else {
            fail_to_stock(api);
        }
        break;
    case PX_OP_SCAN_NEXT:
        finish_scan_reply(api, reply);
        break;
    case PX_OP_STATUS: {
        FxZ63PixelShiftStatus status;
        if (result != FX_OK || !decode_status(reply, &status) ||
            !apply_status(&status)) {
            fail_to_stock(api);
            break;
        }
        if (!px.scanned) {
            px.need_scan = 1u;
            px.op = PX_OP_SCAN_BEGIN;
            break;
        }
        if (px.requested_action && !px.busy) {
            execute_action(api);
            break;
        }
        if (px.run_active) {
            px.op = PX_OP_STEP;
            break;
        }
        settle(api);
        break;
    }
    case PX_OP_ACTION_SELECT:
        finish_action_select(api, result);
        break;
    case PX_OP_RUN_REPLY:
        finish_run(api, result, reply);
        break;
    case PX_OP_STEP: {
        FxZ63PixelShiftStatus status;
        if (result != FX_OK || !decode_status(reply, &status) ||
            !apply_status(&status)) {
            px.run_active = 0u;
            px.busy = 0u;
            px.merge_state = PXS_MERGE_FAILED;
            px.last_result = (uint32_t)result;
            fail_to_stock(api);
            break;
        }
        px.merge_unsupported = 0u;
        if (px.run_active) {
            px.op = PX_OP_STEP;
        } else if (!maybe_dispatch(api))
            px.op = PX_OP_GATE_GET;
        break;
    }
    case PX_OP_DISPATCH:
        if (result == FX_OK) {
            px.menu_value = px.dispatch_value;
            px.menu_value_valid = 1u;
            px.op = px.stopping ? PX_OP_STOP_HIDE
                  : px.run_active ? PX_OP_STEP
                  : px.need_scan ? PX_OP_SCAN_BEGIN : PX_OP_GATE_GET;
        } else if (result == FX_STALE) {
            px.menu_handle = 0u;
            px.menu_visible = 0u;
            px.menu_value_valid = 0u;
            px.op = px.stopping ? PX_OP_STOP_HIDE : PX_OP_MENU_REGISTER;
        } else {
            px.menu_value_valid = 0u;
            px.op = px.stopping ? PX_OP_STOP_HIDE : PX_OP_GATE_GET;
        }
        break;
    case PX_OP_ACTIVE:
        px.op = PX_OP_ACTIVE;
        break;
    case PX_OP_STOP_CANCEL:
        px.op = PX_OP_STOP_SCAN;
        break;
    case PX_OP_STOP_SCAN:
        px.op = PX_OP_STOP_SELECT;
        break;
    case PX_OP_STOP_SELECT:
        px.stop_select_done = 1u;
        px.op = PX_OP_STOP_GATE;
        break;
    case PX_OP_STOP_GATE:
        px.gate_on = 0u;
        px.op = (px.ready && px.gate_binding) ? PX_OP_STOP_PERSIST
                                              : PX_OP_STOP_DISPATCH;
        break;
    case PX_OP_STOP_PERSIST:
        px.op = PX_OP_STOP_DISPATCH;
        break;
    case PX_OP_STOP_DISPATCH:
        px.op = PX_OP_STOP_HIDE;
        break;
    case PX_OP_STOP_HIDE:
        px.menu_visible = 0u;
        px.op = PX_OP_STOP_UNREGISTER;
        break;
    case PX_OP_STOP_UNREGISTER:
        px.menu_handle = 0u;
        px.op = PX_OP_STOP_CLOSE_PIXEL;
        break;
    case PX_OP_STOP_CLOSE_PIXEL:
        px.pixel_binding = 0u;
        px.op = PX_OP_STOP_CLOSE_GATE;
        break;
    case PX_OP_STOP_CLOSE_GATE:
        px.gate_binding = 0u;
        px.op = PX_OP_STOP_CLOSE_MENU;
        break;
    case PX_OP_STOP_CLOSE_MENU:
        px.menu_binding = 0u;
        px.op = PX_OP_STOPPED;
        break;
    case PX_OP_STOPPED:
        px.stopped = 1u;
        break;
    default:
        px.op = PX_OP_ACTIVE;
        break;
    }
    if (px.stopping && !is_stop_op(px.op)) {
        begin_stop();
        px.op = PX_OP_STOP_CANCEL;
    }
}

static int stop_step(const FxServiceModule *api)
{
    for (;;) {
        switch (px.op) {
        case PX_OP_STOP_CANCEL:
            if (px.run_active && px.gate_on && px.pixel_binding &&
                px.ready) {
                if (fx_sdk_z63_pixel_shift_cancel(
                        &px.client, api, px.pixel_binding) == FX_OK)
                    return 0;
            }
            px.run_active = 0u;
            px.busy = 0u;
            px.merge_state = PXS_MERGE_IDLE;
            px.selected_mask = 0u;
            px.group_size = PXS_GROUP_DEFAULT;
            px.op = PX_OP_STOP_SCAN;
            break;
        case PX_OP_STOP_SCAN:
            if (px.gate_on && px.pixel_binding && px.ready) {
                if (fx_sdk_z63_pixel_shift_scan_end(
                        &px.client, api, px.pixel_binding) == FX_OK)
                    return 0;
            }
            px.op = PX_OP_STOP_SELECT;
            break;
        case PX_OP_STOP_SELECT:
            if (!px.stop_select_done && px.gate_on && px.pixel_binding &&
                px.ready) {
                FxZ63PixelShiftSelection empty;
                memset(&empty, 0, sizeof(empty));
                if (fx_sdk_z63_pixel_shift_select(
                        &px.client, api, px.pixel_binding, &empty) == FX_OK)
                    return 0;
            }
            px.stop_select_done = 1u;
            px.op = PX_OP_STOP_GATE;
            break;
        case PX_OP_STOP_GATE:
            if (px.gate_binding && px.gate_on) {
                if (fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                        PXM_FEATURE_ID, 0u) == FX_OK)
                    return 0;
                px.gate_on = 0u;
            }
            px.op = PX_OP_STOP_DISPATCH;
            break;
        case PX_OP_STOP_PERSIST:
            if (px.gate_binding && px.ready) {
                if (fx_sdk_z63_gate_persist(&px.client, api,
                                            px.gate_binding) == FX_OK)
                    return 0;
            }
            px.op = PX_OP_STOP_DISPATCH;
            break;
        case PX_OP_STOP_DISPATCH:
            if (px.menu_handle && px.menu_visible && px.menu_value_valid &&
                px.menu_value != pxm_stock() &&
                submit_dispatch(api, pxm_stock()))
                return 0;
            px.op = PX_OP_STOP_HIDE;
            break;
        case PX_OP_STOP_HIDE:
            if (px.menu_handle && px.menu_visible && px.menu_binding) {
                if (px_m2_update(&px.client, api, px.menu_binding,
                                 px.menu_handle, 0u, 0u) == FX_OK)
                    return 0;
                px.menu_visible = 0u;
            }
            px.op = PX_OP_STOP_UNREGISTER;
            break;
        case PX_OP_STOP_UNREGISTER:
            if (px.menu_handle && px.menu_binding) {
                if (fx_sdk_z63_menu2_unregister(
                        &px.client, api, px.menu_binding,
                        px.menu_handle) == FX_OK)
                    return 0;
                px.menu_handle = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_PIXEL;
            break;
        case PX_OP_STOP_CLOSE_PIXEL:
            if (px.pixel_binding) {
                if (fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                                    px.pixel_binding, 0u, 0u, 0, 0u) ==
                    FX_OK)
                    return 0;
                px.pixel_binding = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_GATE;
            break;
        case PX_OP_STOP_CLOSE_GATE:
            if (px.gate_binding) {
                if (fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                                    px.gate_binding, 0u, 0u, 0, 0u) ==
                    FX_OK)
                    return 0;
                px.gate_binding = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_MENU;
            break;
        case PX_OP_STOP_CLOSE_MENU:
            if (px.menu_binding) {
                if (fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                                    px.menu_binding, 0u, 0u, 0, 0u) ==
                    FX_OK)
                    return 0;
                px.menu_binding = 0u;
            }
            px.op = PX_OP_STOPPED;
            break;
        case PX_OP_STOPPED:
            px.stopped = 1u;
            return 0;
        default:
            px.op = PX_OP_STOP_CANCEL;
            break;
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api;

    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    if ((api->capabilities &
         (FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING)) !=
        (FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING))
        return (int)FX_CAPABILITY;
    if (!policy_checked) {
        if (!policy_self_check())
            return (int)FX_INTEGRITY;
        policy_checked = 1u;
    }
    if (px.owner != api->owner || px.generation != api->generation) {
        memset(&px, 0, sizeof(px));
        px.owner = api->owner;
        px.generation = api->generation;
        px.op = PX_OP_OPEN_GATE;
        px.menu_value = pxm_stock();
        px.menu_value_valid = 1u;
        px.group_size = PXS_GROUP_DEFAULT;
        px.requested_index = UINT32_MAX;
        px.pending_index = UINT32_MAX;
    }
    if (api->event == FX_EVENT_STOP) {
        if (!px.stopped)
            begin_stop();
    } else if (api->event == FX_EVENT_ACTION && !px.stopping &&
               !px.stopped && !px.run_active) {
        uint32_t action = PXM_ACTION_NONE;
        uint32_t index = UINT32_MAX;
        if (pxm_decode_action(api->event_value, &action, &index)) {
            px.requested_action = action;
            px.requested_index = index;
        }
    }
    if (px.stopped)
        return 0;
    if (mm2_waiting(&m2, api))
        return 0;
    if (px.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&px.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            px.client.pending = 0u;
            return 0;
        }
        finish_reply(api, &reply);
        return 0;
    }
    if (px.stopping)
        return stop_step(api);
    if (mm2_step(&m2, &px.client, api, &k_m2_spec))
        return 0;
    switch (px.op) {
    case PX_OP_OPEN_GATE:
        (void)fx_sdk_open(&px.client, api, FX_Z63_GATE_BINDING,
                          FX_Z63_GATE_VERSION);
        break;
    case PX_OP_GATE_GET:
        (void)fx_sdk_z63_gate_get(&px.client, api, px.gate_binding,
                                  PXM_FEATURE_ID);
        break;
    case PX_OP_OPEN_MENU:
        (void)fx_sdk_open(&px.client, api, FX_Z63_MENU_BINDING,
                          FX_Z63_MENU_VERSION);
        break;
    case PX_OP_MENU_REGISTER:
        /* Replaced by self-declared TOGGLE row driven via mm2_step(). */
        px.menu_handle = 0u;
        px.menu_visible = 0u;
        px.op = PX_OP_OPEN_PIXEL;
        break;
    case PX_OP_MENU_SHOW:
        (void)px_m2_update(&px.client, api, px.menu_binding,
                           px.menu_handle, 1u, px.run_active ? 1u : 0u);
        break;
    case PX_OP_OPEN_PIXEL:
        (void)fx_sdk_open(&px.client, api, FX_Z63_PIXEL_SHIFT_BINDING,
                          FX_Z63_PIXEL_SHIFT_VERSION);
        break;
    case PX_OP_SCAN_BEGIN:
        (void)fx_sdk_z63_pixel_shift_scan_begin(
            &px.client, api, px.pixel_binding);
        break;
    case PX_OP_SCAN_NEXT:
        (void)fx_sdk_z63_pixel_shift_scan_next(
            &px.client, api, px.pixel_binding, 16u);
        break;
    case PX_OP_STATUS:
        (void)fx_sdk_z63_pixel_shift_status(
            &px.client, api, px.pixel_binding);
        break;
    case PX_OP_STEP:
        (void)fx_sdk_z63_pixel_shift_step(
            &px.client, api, px.pixel_binding);
        break;
    case PX_OP_ACTIVE:
        if (fx_sdk_z63_gate_get(&px.client, api, px.gate_binding,
                                PXM_FEATURE_ID) == FX_OK)
            px.op = PX_OP_GATE_GET;
        break;
    case PX_OP_CLOSE_PIXEL:
        (void)fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                              px.pixel_binding, 0u, 0u, 0, 0u);
        break;
    case PX_OP_FAIL_CLOSED:
        (void)fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                  PXM_FEATURE_ID, 0u);
        break;
    default:
        px.op = PX_OP_ACTIVE;
        break;
    }
    return 0;
}
