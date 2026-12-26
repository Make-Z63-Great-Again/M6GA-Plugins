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
    .place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x02Eu),
    .order = 5,
    .title_zh = u"RAW 预拍摄",
    .title_en = u"RAW Pre-Capture",
    .help_zh = u"半按快门提前缓存 RAW，留住按下前瞬间。",
    .help_en = u"Buffer RAW pre-capture.",
};

_Static_assert(FX_Z63_GATE_VERSION == 1u, "raw_precapture gate ABI");
_Static_assert(FX_Z63_RAW_PRECAPTURE_VERSION == 1u,
               "raw_precapture status ABI");
_Static_assert(sizeof(FxZ63RawPrecaptureStatus) == 52u,
               "raw_precapture status size");

enum {
    PC_OP_IDLE,
    PC_OP_OPEN_RAW,
    PC_OP_RAW_SNAPSHOT,
    PC_OP_RAW_CONFIGURE,
    PC_OP_RAW_STATUS,
    PC_OP_CLEAR,
};

typedef struct {
    FxSdkClient client;
    raw_pc_ring_t ring;
    FxZ63RawPrecaptureInputs inputs;
    FxZ63RawPrecapturePlan plan;
    uint32_t owner;
    uint32_t generation;
    uint32_t op;
    uint32_t gate_on;
    uint32_t active;
    uint32_t stopped;
    uint64_t retry_at;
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
    control = runtime->gate_on && in->control_on == 1u;
    plan->valid = control ? 1u : 0u;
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
    selected = control && raw_pc_selection(in->release, in->quality, in->compression,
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

    if (allowed && selected && status->release == runtime->inputs.release &&
        status->quality == runtime->inputs.quality &&
        status->compression == runtime->inputs.compression) {
        /* STATUS lacks the JPEG tier. Only compare against a matching snapshot. */
        display = raw_pc_display_quality(status->release, status->quality,
            status->compression, runtime->inputs.jpeg_tier, allowed);
        if (display != runtime->plan.display_quality)
            return 0;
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

static void finish_reply(const FxServiceModule *api, const FxServiceReply *reply)
{
    uint32_t op = pc.op;
    pc.op = PC_OP_IDLE;
    if (op == PC_OP_OPEN_RAW && mm2_open_ok(reply)) {
        pc.raw_binding = reply->value[0];
        return;
    }
    if (reply->result == FX_OK) {
        if (op == PC_OP_RAW_SNAPSHOT && reply->bytes == sizeof(pc.inputs)) {
            decode_bytes(&pc.inputs, reply->data, sizeof(pc.inputs));
            build_plan(&pc);
            pc.op = PC_OP_RAW_CONFIGURE;
            return;
        }
        if (op == PC_OP_CLEAR || op == PC_OP_RAW_CONFIGURE) {
            pc.active = pc.plan.valid;
            if (pc.active) pc.op = PC_OP_RAW_STATUS;
            return;
        }
        if (op == PC_OP_RAW_STATUS && reply->bytes == sizeof(FxZ63RawPrecaptureStatus)) {
            FxZ63RawPrecaptureStatus status;
            decode_bytes(&status, reply->data, sizeof(status));
            if (!evaluate_status(&pc, &status)) reset_observation(&pc);
            return;
        }
    }
    if (reply->result == FX_STALE) pc.raw_binding = 0u;
    reset_observation(&pc);
    pc.retry_at = api->time_ms + 500u;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes < sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    if (pc.owner != api->owner || pc.generation != api->generation) {
        pc = (RawPcRuntime){.owner = api->owner, .generation = api->generation};
    }
    if (api->event == FX_EVENT_STOP) pc.stopped = 1u;
    if (pc.stopped) return 0; /* Port clears its plan on detach. Never change the saved gate. */
    if (pc.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&pc.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken == FX_OK) finish_reply(api, &reply);
        else {
            pc.client.pending = 0u;
            pc.op = PC_OP_IDLE;
            pc.retry_at = api->time_ms + 500u;
        }
        return 0;
    }
    if (mm2_step(&m2, &pc.client, api, &k_m2_spec)) return 0;
    if (api->time_ms < pc.retry_at) return 0;
    pc.gate_on = m2.value_ready && m2.gate_value && m2.row_registered;
    if (!pc.gate_on) {
        reset_observation(&pc);
        pc.op = PC_OP_IDLE;
        if (!pc.active || !pc.raw_binding) return 0;
        /* Port retains valid until explicitly cleared or the binding closes. */
        pc.plan = (FxZ63RawPrecapturePlan){0};
        pc.op = PC_OP_CLEAR;
    } else if (!pc.raw_binding) {
        pc.op = PC_OP_OPEN_RAW;
    } else if (pc.op == PC_OP_IDLE) {
        pc.op = PC_OP_RAW_SNAPSHOT;
    }
    switch (pc.op) {
    case PC_OP_OPEN_RAW:
        (void)fx_sdk_open(&pc.client, api, FX_Z63_RAW_PRECAPTURE_BINDING,
                          FX_Z63_RAW_PRECAPTURE_VERSION);
        break;
    case PC_OP_RAW_SNAPSHOT:
        (void)fx_sdk_z63_raw_precapture_snapshot(&pc.client, api, pc.raw_binding);
        break;
    case PC_OP_CLEAR:
    case PC_OP_RAW_CONFIGURE:
        (void)fx_sdk_z63_raw_precapture_configure(&pc.client, api, pc.raw_binding, &pc.plan);
        break;
    case PC_OP_RAW_STATUS:
        (void)fx_sdk_z63_raw_precapture_status(&pc.client, api, pc.raw_binding);
        break;
    }
    return 0;
}
