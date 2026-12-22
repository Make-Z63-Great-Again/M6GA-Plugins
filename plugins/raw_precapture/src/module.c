/*
 * raw_precapture portable module entry.
 *
 * All decisions remain in raw_pc_policy.c / raw_pc_ring.c. This adapter only
 * opens z63.gate and z63.raw.precapture through copied FxModuleServices
 * exchanges. The status ABI exposes scalar policy and ring counters, never a
 * firmware, frame, strip or buffer address.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "raw_pc_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "rawprec.gate",
    .gate_id = "raw_precapture",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 5,
    .title_zh = u"RAW 预拍摄",
    .title_en = u"RAW Pre-Capture",
    .help_zh = u"高速连拍前缓存 RAW 照片",
    .help_en = u"Buffer RAW frames before burst",
};

/* Z6III C2.01 catalog identity for Z63_FEATURE_RAW_PRECAPTURE. */
#define FX_Z63_RAW_PRECAPTURE_ID 16u

_Static_assert(FX_Z63_GATE_VERSION == 1u, "raw_precapture gate ABI");
_Static_assert(FX_Z63_RAW_PRECAPTURE_VERSION == 1u,
               "raw_precapture status ABI");
_Static_assert(sizeof(FxZ63RawPrecaptureStatus) == 52u,
               "raw_precapture status size");

enum {
    PC_OP_OPEN_GATE = 1,
    PC_OP_GATE_GET,
    PC_OP_OPEN_RAW,
    PC_OP_RAW_SNAPSHOT,
    PC_OP_RAW_CONFIGURE,
    PC_OP_RAW_STATUS,
    PC_OP_GATE_DISABLE,
    PC_OP_STOP_GATE,
    PC_OP_STOP_PERSIST,
    PC_OP_STOPPED,
};

typedef struct {
    FxSdkClient client;
    raw_pc_ring_t ring;
    FxZ63RawPrecaptureInputs inputs;
    FxZ63RawPrecapturePlan plan;
    uint32_t owner;
    uint32_t generation;
    uint32_t op;
    uint32_t ready;
    uint32_t gate_on;
    uint32_t needs_persist;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t first_pass_done;
    uint64_t gate_binding;
    uint64_t raw_binding;
} RawPcRuntime;

static RawPcRuntime pc;

static void decode_bytes(void *out, const uint8_t *bytes, uint32_t size)
{
    uint8_t *dst = (uint8_t *)out;
    for (uint32_t i = 0u; i < size; ++i)
        dst[i] = bytes[i];
}

static void build_plan(RawPcRuntime *runtime)
{
    FxZ63RawPrecapturePlan *plan;
    FxZ63RawPrecaptureInputs *in;
    raw_pc_quality_shadow_t shadow;
    uint32_t selected_mode = RAW_PC_FRAME_MODE_JPEG;
    uint32_t display;
    int control;
    int selected;

    if (!runtime)
        return;
    in = &runtime->inputs;
    plan = &runtime->plan;
    *plan = (FxZ63RawPrecapturePlan){0};
    control = runtime->gate_on && in->control_on;
    plan->valid = 1u;
    plan->control_on = control ? 1u : 0u;
    plan->hdr_mode = in->hdr_mode;
    plan->raw_lossless = in->raw_lossless;
    plan->release = in->release;
    plan->quality = in->quality;
    plan->compression = in->compression;
    plan->jpeg_tier = in->jpeg_tier;
    plan->star = in->star;
    plan->hsfc_result = raw_pc_hsfc(
        raw_pc_stock_hsfc(in->hdr_mode, in->raw_lossless, in->release),
        control, in->release, in->compression);
    shadow = (raw_pc_quality_shadow_t){
        in->quality, in->compression, in->jpeg_tier, in->star
    };
    plan->combo_enabled = raw_pc_combo_enabled(in->release, &shadow,
                                                control) ? 1u : 0u;
    selected = raw_pc_selection(in->release, in->quality, in->compression,
                                &selected_mode);
    plan->selected = selected ? 1u : 0u;
    plan->selected_mode = selected ? selected_mode : RAW_PC_FRAME_MODE_JPEG;
    display = raw_pc_display_quality(in->release, in->quality,
                                     in->compression, in->jpeg_tier,
                                     control);
    plan->display_valid = display != RAW_PC_DISPLAY_NONE ? 1u : 0u;
    plan->display_quality = display;
    plan->status_hsfc = plan->hsfc_result;
    plan->status_frame_mode = raw_pc_combo(
        plan->hsfc_result, plan->selected_mode);
}

static int is_stop_op(uint32_t op)
{
    return op == PC_OP_STOP_GATE || op == PC_OP_STOP_PERSIST ||
           op == PC_OP_STOPPED;
}

static void reset_observation(RawPcRuntime *runtime)
{
    raw_pc_ring_init(&runtime->ring);
}

static int sync_ring(RawPcRuntime *runtime,
                     const FxZ63RawPrecaptureStatus *status)
{
    uint32_t i;

    if (!runtime || !status ||
        status->ring_used > (uint32_t)RAW_PC_RING_SLOTS)
        return 0;
    /* STATUS carries only occupancy; mirror it with opaque ordinal tokens. */
    for (i = 0u; i < (uint32_t)RAW_PC_RING_SLOTS; ++i) {
        uintptr_t token = (uintptr_t)(i + 1u);
        if (i < status->ring_used) {
            uint64_t tag = ((uint64_t)status->admitted << 32) |
                           (uint64_t)(i + 1u);
            raw_pc_ring_result_t pinned =
                raw_pc_ring_pin(&runtime->ring, token, tag);
            if (pinned != RAW_PC_RING_OK &&
                pinned != RAW_PC_RING_DUPLICATE)
                return 0;
        } else {
            (void)raw_pc_ring_unpin(&runtime->ring, token);
        }
    }
    if (runtime->ring.used != status->ring_used)
        return 0;
    if (status->ring_used != 0u &&
        !raw_pc_ring_holds(&runtime->ring, (uintptr_t)1u))
        return 0;
    return 1;
}

static int evaluate_status(RawPcRuntime *runtime,
                           const FxZ63RawPrecaptureStatus *status)
{
    uint32_t selected_mode = RAW_PC_FRAME_MODE_JPEG;
    uint32_t effective_hsfc;
    uint32_t expected_mode;
    uint32_t display = RAW_PC_DISPLAY_NONE;
    uint32_t keys[1] = {RAW_PC_KEY_EFF_QUALITY};
    int32_t values[1];
    int allowed;
    int selected;

    if (!runtime || !status)
        return 0;
    allowed = runtime->gate_on && status->allowed == 1u;
    selected = raw_pc_selection(status->release, status->quality,
                                status->compression, &selected_mode);
    if (selected &&
        !(raw_pc_release_in_hsfc(status->release) &&
          raw_pc_he_release(status->release, status->compression)))
        return 0;
    if (!selected)
        selected_mode = RAW_PC_FRAME_MODE_JPEG;
    effective_hsfc = raw_pc_hsfc(status->hsfc, allowed, status->release,
                                 status->compression);
    expected_mode = raw_pc_combo(effective_hsfc, selected_mode);
    if (allowed && (status->hsfc != effective_hsfc ||
                    status->frame_mode != expected_mode))
        return 0;
    if (allowed &&
        raw_pc_exit_restore_needed(status->release, status->frame_mode))
        return 0;
    if (!sync_ring(runtime, status))
        return 0;

    if (allowed && status->quality == RAW_PC_TYPE_RAW) {
        /* RAW ignores jpeg_tier; STATUS carries no tier field. */
        display = raw_pc_display_quality(
            status->release, status->quality, status->compression, 0u,
            allowed);
        if (raw_pc_quality_read(RAW_PC_KEY_EFF_QUALITY, status->quality,
                                display) !=
            (display == RAW_PC_DISPLAY_NONE ? status->quality : display))
            return 0;
        values[0] = (int32_t)status->quality;
        if (raw_pc_quality_batch(0, keys, values, 1u, display) != 0)
            return 0;
        if (display != RAW_PC_DISPLAY_NONE &&
            values[0] != (int32_t)display)
            return 0;
    }
    return 1;
}

static FxResult submit_gate_set(const FxServiceModule *api, uint32_t on)
{
    return fx_sdk_z63_gate_set(&pc.client, api, pc.gate_binding,
                               FX_Z63_RAW_PRECAPTURE_ID, on);
}

static int submit_stop(const FxServiceModule *api)
{
    (void)api;
    /* Shutdown must never disable the user's saved GATE.CFG switch. */
    pc.gate_on = 0u;
    pc.needs_persist = 0u;
    reset_observation(&pc);
    pc.op = PC_OP_STOPPED;
    pc.stopped = 1u;
    return 0;
}

static void finish_reply(const FxServiceReply *reply)
{
    uint32_t op = pc.op;
    FxResult result = (FxResult)reply->result;

    if (op == PC_OP_OPEN_GATE) {
        if (result == FX_OK && reply->value[0] != 0u) {
            pc.gate_binding = reply->value[0];
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_GATE_GET) {
        if (result == FX_OK) {
            uint32_t on = reply->value[0] == 1u ? 1u : 0u;
            pc.ready = 1u;
            if (on != pc.gate_on)
                reset_observation(&pc);
            pc.gate_on = on;
            if (on) {
                pc.needs_persist = 0u;
                pc.op = pc.raw_binding ? PC_OP_RAW_SNAPSHOT : PC_OP_OPEN_RAW;
            } else {
                reset_observation(&pc);
                pc.op = PC_OP_GATE_GET;
            }
        } else {
            pc.ready = 0u;
            pc.gate_on = 0u;
            reset_observation(&pc);
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_OPEN_RAW) {
        if (result == FX_OK && reply->value[0] != 0u) {
            pc.raw_binding = reply->value[0];
            pc.op = PC_OP_RAW_SNAPSHOT;
        } else if (result == FX_INTERRUPTED) {
            pc.ready = 0u;
            pc.op = PC_OP_GATE_GET;
        } else {
            /* Stay passive without modifying the user's saved GATE.CFG. */
            reset_observation(&pc);
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_RAW_SNAPSHOT) {
        if (result == FX_OK &&
            reply->bytes == (uint32_t)sizeof(FxZ63RawPrecaptureInputs)) {
            decode_bytes(&pc.inputs, reply->data, (uint32_t)sizeof(pc.inputs));
            build_plan(&pc);
            pc.op = PC_OP_RAW_CONFIGURE;
        } else if (result == FX_INTERRUPTED) {
            pc.ready = 0u;
            pc.op = PC_OP_GATE_GET;
        } else {
            reset_observation(&pc);
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_RAW_CONFIGURE) {
        if (result == FX_OK) {
            pc.op = PC_OP_RAW_STATUS;
        } else if (result == FX_INTERRUPTED) {
            pc.ready = 0u;
            pc.op = PC_OP_GATE_GET;
        } else {
            reset_observation(&pc);
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_RAW_STATUS) {
        if (result == FX_OK &&
            reply->bytes == (uint32_t)sizeof(FxZ63RawPrecaptureStatus)) {
            FxZ63RawPrecaptureStatus status;
            decode_bytes(&status, reply->data, (uint32_t)sizeof(status));
            if (!evaluate_status(&pc, &status))
                reset_observation(&pc);
            /* Never auto-disable GATE.CFG on transient hsfc/frame_mode mismatch. */
            pc.op = PC_OP_GATE_GET;
        } else if (result == FX_INTERRUPTED) {
            pc.ready = 0u;
            pc.op = PC_OP_GATE_GET;
        } else {
            reset_observation(&pc);
            pc.op = PC_OP_GATE_GET;
        }
        return;
    }
    if (op == PC_OP_GATE_DISABLE) {
        pc.gate_on = 0u;
        if (result == FX_OK)
            pc.needs_persist = 1u;
        reset_observation(&pc);
        pc.op = PC_OP_GATE_GET;
        return;
    }
    if (op == PC_OP_STOP_GATE) {
        pc.gate_on = 0u;
        pc.needs_persist = result == FX_OK ? 1u : 0u;
        reset_observation(&pc);
        pc.op = (result == FX_OK && pc.gate_binding && pc.ready)
                    ? PC_OP_STOP_PERSIST
                    : PC_OP_STOPPED;
        return;
    }
    if (op == PC_OP_STOP_PERSIST) {
        pc.gate_on = 0u;
        pc.needs_persist = 0u;
        reset_observation(&pc);
        pc.op = PC_OP_STOPPED;
        return;
    }
    if (op == PC_OP_STOPPED) {
        reset_observation(&pc);
        pc.stopped = 1u;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;

    if (pc.owner != api->owner || pc.generation != api->generation) {
        pc = (RawPcRuntime){0};
        pc.owner = api->owner;
        pc.generation = api->generation;
        pc.op = PC_OP_OPEN_GATE;
        reset_observation(&pc);
    }
    if (api->event == FX_EVENT_STOP && !pc.stopping)
        pc.stopping = 1u;
    if (pc.stopped)
        return 0;

    if (mm2_waiting(&m2, api))
        return 0;
    if (pc.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&pc.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            pc.client.pending = 0u;
            return 0;
        }
        const uint32_t finished = pc.op;
        finish_reply(&reply);
        if (finished != PC_OP_OPEN_GATE && pc.op == PC_OP_GATE_GET)
            pc.first_pass_done = 1u;
        if (pc.op == PC_OP_STOPPED)
            pc.stopped = 1u;
        if (pc.stopping && !is_stop_op(pc.op))
            pc.op = PC_OP_STOP_GATE;
        return 0;
    }
    if (pc.stopping) {
        if (!is_stop_op(pc.op))
            pc.op = PC_OP_STOP_GATE;
        return submit_stop(api);
    }

    switch (pc.op) {
    case PC_OP_OPEN_GATE:
        (void)fx_sdk_open(&pc.client, api, FX_Z63_GATE_BINDING,
                          FX_Z63_GATE_VERSION);
        break;
    case PC_OP_GATE_GET:
        /* The menu row waits for the first complete pass, so pre-capture comes
         * up first on boot. It must also run while the feature is off:
         * otherwise the row could never switch it back on. */
        if (pc.first_pass_done &&
            mm2_step(&m2, &pc.client, api, &k_m2_spec))
            return 0;
        (void)fx_sdk_z63_gate_get(&pc.client, api, pc.gate_binding,
                                  FX_Z63_RAW_PRECAPTURE_ID);
        break;
    case PC_OP_OPEN_RAW:
        (void)fx_sdk_open(&pc.client, api, FX_Z63_RAW_PRECAPTURE_BINDING,
                          FX_Z63_RAW_PRECAPTURE_VERSION);
        break;
    case PC_OP_RAW_SNAPSHOT:
        (void)fx_sdk_z63_raw_precapture_snapshot(
            &pc.client, api, pc.raw_binding);
        break;
    case PC_OP_RAW_CONFIGURE:
        (void)fx_sdk_z63_raw_precapture_configure(
            &pc.client, api, pc.raw_binding, &pc.plan);
        break;
    case PC_OP_RAW_STATUS:
        (void)fx_sdk_z63_raw_precapture_status(
            &pc.client, api, pc.raw_binding);
        break;
    case PC_OP_GATE_DISABLE:
        (void)submit_gate_set(api, 0u);
        break;
    default:
        pc.op = PC_OP_OPEN_GATE;
        break;
    }
    return 0;
}
