#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "nefx_merge_core.h"
#include "pixel_shift_run.h"
#include "pixel_shift_native.h"
#include "pixel_shift_nef.h"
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
    .help_zh = u"回放照片时按 i，在润饰中合成 DNG。",
    .help_en = u"In playback, use i > Retouch.",
};

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

/* The WLM owns frame selection, validation, decoding and DNG output.
 * Each service continuation uses the module's one exchange slot. */
_Static_assert(FX_Z63_PIXEL_SHIFT_VERSION == 2u, "pixel_shift service ABI");
_Static_assert(PXS_NEF_CHUNK <= FX_SERVICE_BYTES, "NEF input window fits a reply");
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

#define PX_RETRY_MS 1000u

enum {
    PX_OP_OPEN_GATE = 1,
    PX_OP_GATE_GET,
    PX_OP_OPEN_PIXEL,
    PX_OP_SCAN_BEGIN,
    PX_OP_SCAN_NEXT,
    PX_OP_STATUS,
    PX_OP_ACTION_SELECT,
    PX_OP_READ,
    PX_OP_STEP,
    PX_OP_TRANSFER,
    PX_OP_ABORT,
    PX_OP_GATE_CANCEL,
    PX_OP_ACTIVE,
    PX_OP_CLOSE_PIXEL,
    PX_OP_STOP_CANCEL,
    PX_OP_STOP_SCAN,
    PX_OP_STOP_SELECT,
    PX_OP_STOP_CLOSE_PIXEL,
    PX_OP_STOP_CLOSE_GATE,
    PX_OP_STOP_CLOSE_MENU,
    PX_OP_STOPPED
};

typedef struct {
    FxSdkClient client;
    uint32_t owner, generation;
    uint32_t op, ready, stopping, stopped;
    uint32_t gate_closing, cancel_done;
    uint32_t gate_on, scanning, status_valid;
    uint32_t revision, native_pending, io_ready, confirmed, transfer, cancelled;
    uint64_t gate_binding, pixel_binding;

    uint32_t frame_count, raw_count, group_size, selected_mask;
    uint32_t can_continue, continue_scan;
    uint32_t preferred_raw, last_completion_sequence;
    uint32_t busy, merge_state, last_result;
    uint32_t progress_staged, progress_total, run_active;
    uint32_t requested_action, requested_index;
    pxs_frame frames[PXS_MAX_FRAMES];
    pxs_nef_probe probe;
    pxs_nef_burst burst;
    uint32_t probe_index;

    uint32_t action_after, pending_group, pending_mask;
    uint32_t stop_select_done;
    uint64_t retry_at, gate_check_at;
} PxRuntime;

static PxRuntime px;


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
           status->busy == (status->merge_state == PXS_MERGE_RUNNING) &&
           (!status->busy || (status->runner_present && !status->scan_active)) &&
           (status->merge_state != PXS_MERGE_DONE ||
            (status->runner_present && status->last_result == FX_OK && status->progress_total &&
             status->progress_staged == status->progress_total)) &&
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
    if (status->merge_state == PXS_MERGE_IDLE && px.merge_state >= PXS_MERGE_DONE &&
        px.last_completion_sequence == status->completion_sequence) {
        px.status_valid = 1u;
        return 1;
    }
    px.last_result = status->last_result;
    px.progress_staged = status->progress_staged;
    px.progress_total = status->progress_total;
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
    return 1;
}

static void settle(void)
{
    px.op = PX_OP_GATE_GET;
}

static void discard_frames(void)
{
    px.scanning = px.continue_scan = px.can_continue = 0u;
    px.raw_count = px.frame_count = px.selected_mask = 0u;
    ++px.revision;
}

static void fail_to_stock(const FxServiceModule *api)
{
    /* A failed scan invalidates the selection. Only another click can retry. */
    if (px.scanning) discard_frames();
    px.status_valid = px.run_active = px.busy = px.requested_action = px.confirmed = 0u;
    px.retry_at = api->time_ms + PX_RETRY_MS;
    px.op = PX_OP_ACTIVE;
}

static void clear_probe(void)
{
    memset(&px.probe, 0, sizeof(px.probe));
    memset(&px.burst, 0, sizeof(px.burst));
    px.probe_index = 0;
}

static void clear_local_state(void)
{
    clear_probe();
    px.can_continue = px.continue_scan = 0u;
    px.confirmed = px.cancelled = px.io_ready = px.transfer = 0u;
    px.gate_on = px.scanning = 0u;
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
        selection->scan_index[selection->count++] = px.frames[i].scan_index;
    }
    return 1;
}

static int finish_scan(void)
{
    /* Keep the service index with the path; the card is not in name order. */
    if (!pxs_sort_frames(px.frames, px.raw_count)) return 0;
    px.scanning = 0u;
    px.frame_count = px.raw_count;
    px.selected_mask = 0u;
    {
        uint32_t preferred_group = pxs_preferred_group(px.preferred_raw);
        if (preferred_group)
            px.group_size = preferred_group;
    }
    ++px.revision;
    px.merge_state = PXS_MERGE_IDLE;
    px.last_result = 0u;
    px.busy = 0u;
    px.run_active = 0u;
    px.progress_staged = 0u;
    px.progress_total = 0u;
    return 1;
}

static void finish_action_select(const FxServiceModule *api, FxResult result)
{
    if (result == FX_OK) {
        px.group_size = px.pending_group;
        px.selected_mask = px.pending_mask;
        px.merge_state = PXS_MERGE_IDLE;
        px.last_result = FX_OK;
        settle();
        return;
    }
    fail_to_stock(api);
}

static void reject_input(const FxServiceModule *api, FxResult result)
{
    clear_probe();
    px.last_result = (uint32_t)result;
    px.merge_state = PXS_MERGE_FAILED;
    px.confirmed = 0u;
    if (result == FX_INTERRUPTED || result == FX_IO || result == FX_CLOSE || result == FX_STATE) {
        discard_frames();
        fail_to_stock(api);
        return;
    }
    settle();
}

static void probe_next_frame(const FxServiceModule *api)
{
    while (px.probe_index < px.frame_count && !(px.selected_mask & (UINT32_C(1) << px.probe_index)))
        ++px.probe_index;
    if (px.probe_index == px.frame_count ||
        pxs_nef_start(&px.probe, px.frames[px.probe_index].bytes) != PXS_NEF_MORE) {
        reject_input(api, FX_INTEGRITY);
        return;
    }
    px.op = PX_OP_READ;
}

static void finish_read(const FxServiceModule *api, const FxServiceReply *reply)
{
    if (px.stopping) return;
    if (reply->result != FX_OK) {
        /* The original scan-only v2 service rejected unknown operations. */
        reject_input(api, reply->result == FX_ARGUMENT ? FX_CAPABILITY : (FxResult)reply->result);
        return;
    }
    int rc = pxs_nef_feed(&px.probe, reply->data, reply->bytes);
    if (rc == PXS_NEF_MORE) return;
    if (rc == PXS_NEF_READY) {
        rc = pxs_nef_add(&px.burst, &px.probe.frame, px.group_size);
        if (rc != PXS_NEF_INVALID)
            pxs_run_frame(px.frames[px.probe_index].scan_index, &px.probe.frame);
    }
    if (rc == PXS_NEF_MORE) {
        ++px.probe_index;
        probe_next_frame(api);
        return;
    }
    if (rc != PXS_NEF_READY) {
        reject_input(api, FX_INTEGRITY);
        return;
    }
    /* A generic module action can request a preflight, never a card write. */
    const FxResult plan = pxs_run_begin(&px.burst);
    if (plan != FX_OK || !px.confirmed || !px.io_ready) {
        reject_input(api, plan == FX_OK ? FX_CAPABILITY : plan);
        return;
    }
    clear_probe();
    px.confirmed = 0u;
    px.transfer = px.run_active = px.busy = 1u;
    px.progress_staged = 0u;
    px.progress_total = 100u;
    px.merge_state = PXS_MERGE_RUNNING;
    px.op = PX_OP_TRANSFER;
}

static void abort_run(FxResult error)
{
    clear_probe();
    px.last_result = (uint32_t)error;
    px.merge_state = px.cancelled ? PXS_MERGE_CANCELLED : PXS_MERGE_FAILED;
    px.confirmed = px.transfer = px.cancelled = px.busy = px.run_active = 0u;
    px.op = PX_OP_ABORT;
}

static void execute_action(const FxServiceModule *api)
{
    uint32_t action = px.requested_action;
    uint32_t index = px.requested_index;
    px.requested_action = 0u;
    px.requested_index = UINT32_MAX;
    if (!action || !px.gate_on || px.scanning || px.busy || px.run_active) {
        settle();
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
            settle();
            return;
        }
        px.scanning = 1u;
        px.status_valid = 0u;
        px.selected_mask = 0u;
        px.merge_state = PXS_MERGE_IDLE;
        px.last_result = 0u;
        px.op = PX_OP_SCAN_BEGIN;
        return;
    } else if (action == PXM_ACTION_MERGE) {
        if (!pxs_group_valid(1, px.group_size, px.selected_mask, px.frame_count, NULL)) {
            settle();
            return;
        }
        if (!(api->capabilities & FX_SDK_FILES)) {
            reject_input(api, FX_CAPABILITY);
            return;
        }
        clear_probe();
        px.progress_staged = 0u;
        px.last_result = FX_OK;
        px.merge_state = PXS_MERGE_IDLE;
        probe_next_frame(api);
        return;
    }
    if (!submit) {
        settle();
        return;
    }
    FxZ63PixelShiftSelection selection;
    if (!build_selection(next_mask, &selection)) {
        settle();
        return;
    }
    px.pending_group = next_group;
    px.pending_mask = next_mask;
    if (fx_sdk_z63_pixel_shift_select(&px.client, api, px.pixel_binding,
                                      &selection) == FX_OK) {
        px.op = PX_OP_ACTION_SELECT;
        return;
    }
    settle();
}

static void finish_scan_reply(const FxServiceModule *api,
                              const FxServiceReply *reply)
{
    if (reply->result != (uint32_t)FX_OK) {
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
            (!entry.bytes_low && !entry.bytes_high) || !pxs_is_nef_name(entry.path))
            goto invalid;
        for (uint32_t i = 0u; i < px.raw_count; ++i)
            if (text_eq(px.frames[i].path, entry.path)) goto invalid;
        memcpy(px.frames[entry.index].path, entry.path,
               sizeof(px.frames[entry.index].path));
        px.frames[entry.index].scan_index = entry.index;
        px.frames[entry.index].bytes =
            (uint64_t)entry.bytes_low | (uint64_t)entry.bytes_high << 32;
        px.raw_count = entry.count;
    } else if (entry.count != px.raw_count) {
        goto invalid;
    }
    if (entry.done) {
        px.can_continue = entry.count == PXS_MAX_FRAMES && reply->value[1] == FX_Z63_PIXEL_SHIFT_IO;
        if (!finish_scan())
            goto invalid;
        px.op = PX_OP_STATUS;
    } else {
        px.op = PX_OP_SCAN_NEXT;
    }
    return;
invalid:
    fail_to_stock(api);
}

static void begin_stop(void)
{
    clear_probe();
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
        /* The menu row is declared by mm2_step(); this only follows the
         * switch and never changes it. */
        if (result != FX_OK || reply->value[0] > 1u)
            px.retry_at = api->time_ms + PX_RETRY_MS;
        px.ready = 1u;
        if (result != FX_OK || reply->value[0] != 1u) {
            if (px.stopping) break;
            if (px.pixel_binding) {
                px.gate_closing = 1u;
                px.cancel_done = 0u;
                px.op = PX_OP_GATE_CANCEL;
                break;
            }
            clear_local_state();
            settle();
            break;
        }
        px.gate_on = 1u;
        px.gate_check_at = api->time_ms + 250u;
        if (!px.pixel_binding && !px.stopping) {
            if (fx_sdk_open(&px.client, api, FX_Z63_PIXEL_SHIFT_BINDING,
                            FX_Z63_PIXEL_SHIFT_VERSION) == FX_OK)
                px.op = PX_OP_OPEN_PIXEL;
            else
                fail_to_stock(api);
            break;
        }
        if (px.scanning)
            px.op = PX_OP_SCAN_NEXT;
        else if (px.probe.phase)
            px.op = PX_OP_READ;
        else if (px.run_active)
            px.op = PX_OP_STEP;
        else
            px.op = PX_OP_STATUS;
        break;
    case PX_OP_OPEN_PIXEL:
        if (result == FX_OK && reply->value[0]) {
            px.pixel_binding = reply->value[0];
            /* Publish an empty selection until the user chooses Scan. */
            px.raw_count = px.frame_count = px.selected_mask = 0u;
            px.status_valid = 0u;
            px.op = PX_OP_STATUS;
        } else {
            fail_to_stock(api);
        }
        break;
    case PX_OP_CLOSE_PIXEL:
        px.pixel_binding = 0u;
        px.gate_closing = 0u;
        px.cancel_done = 0u;
        settle();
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
            px.preferred_raw = px.continue_scan ? UINT32_MAX : begin.preferred_raw;
            px.continue_scan = 0u;
            px.raw_count = 0u;
            px.frame_count = 0u;
            px.selected_mask = 0u;
            px.op = PX_OP_SCAN_NEXT;
        } else {
            px.continue_scan = 0u;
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
        px.io_ready = status.runner_present && reply->value[0] == FX_Z63_PIXEL_SHIFT_IO &&
                      (api->capabilities & (FX_SDK_MEMORY | FX_SDK_FILES)) == (FX_SDK_MEMORY | FX_SDK_FILES);
        if (px.busy || status.scan_active) px.confirmed = px.requested_action = 0u;
        /* An idle poll sent before the click cannot authorize a selection. */
        if (px.requested_action && reply->sequence > px.action_after) {
            execute_action(api);
            break;
        }
        if (px.run_active) {
            px.op = PX_OP_STEP;
            break;
        }
        settle();
        break;
    }
    case PX_OP_ACTION_SELECT:
        finish_action_select(api, result);
        break;
    case PX_OP_READ:
        finish_read(api, reply);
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
        if (px.run_active) {
            px.op = PX_OP_STEP;
        } else settle();
        break;
    }
    case PX_OP_TRANSFER: {
        if (px.stopping) break;
        int done;
        result = pxs_run_take(reply, &px.progress_staged, &done);
        if (result != FX_OK) abort_run(result);
        else if (done) {
            px.busy = px.run_active = px.transfer = 0u;
            px.merge_state = PXS_MERGE_DONE;
            px.last_result = FX_OK;
            settle();
        }
        break;
    }
    case PX_OP_ABORT:
        /* CANCEL invalidates the service scan. Re-scan explicitly for the
         * next job, retaining the error until the user acts. */
        px.selected_mask = 0u;
        px.frame_count = px.raw_count = 0u;
        ++px.revision;
        settle();
        break;
    case PX_OP_GATE_CANCEL:
        if (result == FX_OK) {
            px.cancel_done = 1u;
            clear_local_state();
            px.op = PX_OP_CLOSE_PIXEL;
        } else {
            px.last_result = result;
            px.merge_state = PXS_MERGE_FAILED;
            px.retry_at = api->time_ms + PX_RETRY_MS;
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
        px.op = PX_OP_STOP_CLOSE_PIXEL;
        break;
    case PX_OP_STOP_CLOSE_PIXEL:
        px.pixel_binding = 0u;
        px.gate_closing = 0u;
        px.cancel_done = 0u;
        px.op = PX_OP_STOP_CLOSE_GATE;
        break;
    case PX_OP_STOP_CLOSE_GATE:
        px.gate_binding = 0u;
        px.op = PX_OP_STOPPED;
        break;
    case PX_OP_STOPPED:
        px.stopped = 1u;
        break;
    default:
        px.op = PX_OP_ACTIVE;
        break;
    }
    /* Recheck between completed steps. After a successful gate poll, let
     * one step run even if other service calls already took 250 ms. */
    if ((op == PX_OP_SCAN_NEXT || op == PX_OP_STEP || op == PX_OP_READ) && px.op == op &&
        api->time_ms >= px.gate_check_at)
        px.op = PX_OP_GATE_GET;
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
            /* A closed gate or cleared local flags still leave service jobs and
             * directory handles owned by our binding. Always cancel and close
             * them before releasing the binding. */
            if (!px.cancel_done && px.pixel_binding && px.ready) {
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
            if (px.pixel_binding && px.ready) {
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
            /* The switch is the user's setting: it stays as it is and is not
             * saved as off. */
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
            px.gate_closing = 0u;
            px.cancel_done = 0u;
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

static void queue_action(uint32_t value, int confirmed)
{
    if (px.stopping || px.stopped || px.gate_closing || !px.gate_on ||
        px.scanning || !px.status_valid) return;
    if (px.transfer || px.probe.phase || px.run_active) {
        if (value == PXN_CANCEL && (px.transfer || px.probe.phase)) px.cancelled = 1u;
        return;
    }
    uint32_t action, index;
    if (px.requested_action) return;
    px.continue_scan = confirmed && value == PXN_CONTINUE && px.can_continue;
    if (pxm_decode_action(px.continue_scan ? 4u : value, &action, &index)) {
        px.action_after = px.client.sequence;
        px.requested_action = action;
        px.requested_index = index;
        px.confirmed = confirmed && action == PXM_ACTION_MERGE;
    }
}

static int native_menu(const FxServiceModule *api)
{
    uint32_t value = 0u;
    /* Block old clicks as soon as a scan is requested, including the wait
     * for a fresh status before starting it and after the last entry. */
    PxnView view = {
        .frames = px.frames, .count = px.frame_count, .group = px.group_size, .mask = px.selected_mask,
        .active = px.gate_on && !px.stopping && !px.gate_closing,
        .busy = px.busy || px.probe.phase,
        .progress = px.progress_staged, .result = px.last_result, .state = px.merge_state,
        .revision = px.revision, .can_continue = px.can_continue, .read_only = !px.io_ready,
        .scanning = px.requested_action == PXM_ACTION_RESCAN || px.scanning || !px.status_valid,
        .retrying = api->time_ms < px.retry_at,
        /* Abort clears busy before the service has closed the output. */
        .stop_ready = px.pixel_binding && px.status_valid && !px.gate_closing &&
                      !px.requested_action && !px.confirmed &&
                      !px.cancelled && !px.transfer && !px.run_active &&
                      (px.op == PX_OP_GATE_GET || px.op == PX_OP_STATUS)
    };
    px.native_pending = (uint32_t)pxn_step(&px.client, api, m2.menu_binding, &view, &value);
    if (value) queue_action(value, 1);
    return px.native_pending != 0u;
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
    if (px.owner != api->owner || px.generation != api->generation) {
        memset(&px, 0, sizeof(px));
        px.owner = api->owner;
        px.generation = api->generation;
        px.op = PX_OP_OPEN_GATE;
        px.group_size = PXS_GROUP_DEFAULT;
        px.requested_index = UINT32_MAX;
    }
    if (api->event == FX_EVENT_STOP) {
        if (!px.stopped && !px.stopping) begin_stop();
    } else if (api->event == FX_EVENT_ACTION) queue_action(api->event_value, 0);
    if (px.stopped) {
        /* Drain STOP and earlier notifications only after the last close. */
        if (api->event == FX_EVENT_STOP) {
            FxServiceReply reply;
            if (!px.client.pending || fx_sdk_take(&px.client, api, &reply) == FX_OK)
                (void)fx_sdk_submit(&px.client, api, FX_S_EVENT, 0, 0, 0u);
        }
        return 0;
    }
    if (mm2_waiting(&m2, api) || pxn_waiting(api))
        return 0;
    if (px.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&px.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            px.client.pending = 0u;
            if (px.transfer) abort_run(taken);
            else fail_to_stock(api);
        } else finish_reply(api, &reply);
        /* Continue a fresh request in this invocation for bulk work. The
         * normal SDK scheduler yields after a bounded request burst. */
        if (px.client.pending || (px.op != PX_OP_TRANSFER && px.op != PX_OP_ABORT)) return 0;
    }
    if (px.native_pending && native_menu(api)) return 0;
    if (px.stopping) {
        /* mm2_waiting already waited for any toggle reply. The stopped
         * toggle will never consume it, so let the list unregister now. */
        if (native_menu(api)) return 0;
        return stop_step(api);
    }
    uint32_t was_on = m2.gate_value;
    int menu_pending = mm2_step(&m2, &px.client, api, &k_m2_spec);
    /* A switch click can complete between a gate check and its queued scan/status. */
    if (was_on && !m2.gate_value && px.gate_on) {
        px.requested_action = 0u;
        px.retry_at = 0u;
        px.gate_closing = px.pixel_binding ? 1u : 0u;
        px.cancel_done = 0u;
        if (px.pixel_binding) px.op = PX_OP_GATE_CANCEL;
        else {
            clear_local_state();
            px.op = PX_OP_GATE_GET;
        }
    }
    if (menu_pending) return 0;
    if (native_menu(api)) return 0;
    if (px.cancelled) abort_run(FX_INTERRUPTED);
    if (api->time_ms < px.retry_at)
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
    case PX_OP_OPEN_PIXEL:
        (void)fx_sdk_open(&px.client, api, FX_Z63_PIXEL_SHIFT_BINDING,
                          FX_Z63_PIXEL_SHIFT_VERSION);
        break;
    case PX_OP_SCAN_BEGIN:
        if (px.continue_scan)
            (void)fx_sdk_platform(&px.client, api, FX_BIND_CALL, px.pixel_binding,
                                  FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE, 0, NULL, 0);
        else (void)fx_sdk_z63_pixel_shift_scan_begin(&px.client, api, px.pixel_binding);
        break;
    case PX_OP_SCAN_NEXT:
        (void)fx_sdk_z63_pixel_shift_scan_next(
            &px.client, api, px.pixel_binding, 16u);
        break;
    case PX_OP_TRANSFER: {
        FxResult rc = pxs_run_send(&px.client, api, px.pixel_binding);
        if (rc != FX_OK) abort_run(rc);
        break;
    }
    case PX_OP_ABORT:
        if (fx_sdk_z63_pixel_shift_cancel(&px.client, api, px.pixel_binding) != FX_OK)
            px.retry_at = api->time_ms + PX_RETRY_MS;
        break;
    case PX_OP_GATE_CANCEL:
        if (fx_sdk_z63_pixel_shift_cancel(&px.client, api, px.pixel_binding) != FX_OK)
            px.retry_at = api->time_ms + PX_RETRY_MS;
        break;
    case PX_OP_READ:
        if (fx_sdk_z63_pixel_shift_read(&px.client, api, px.pixel_binding,
                px.frames[px.probe_index].scan_index, px.probe.offset, px.probe.bytes) != FX_OK)
            reject_input(api, FX_STATE);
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
    default:
        px.op = PX_OP_ACTIVE;
        break;
    }
    return 0;
}
