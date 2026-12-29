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
    .photo_id = "rawprec.photo",
    .gate_id = "raw_precapture",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .photo_place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x02Eu),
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
    PC_OP_CLOSE,
    PC_OP_FINISH,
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
    uint32_t no_standby;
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
    FxZ63RawPrecapturePlan *plan = &runtime->plan;
    const FxZ63RawPrecaptureInputs *in = &runtime->inputs;
    raw_pc_quality_shadow_t shadow;
    uint32_t selected_mode = RAW_PC_FRAME_MODE_JPEG;
    uint32_t display;

    *plan = (FxZ63RawPrecapturePlan){0};
    shadow = (raw_pc_quality_shadow_t){
        in->quality, in->compression, in->jpeg_tier, in->star
    };
    if (!runtime->gate_on || in->control_on != 1u ||
        !raw_pc_stock_hsfc(in->hdr_mode, in->raw_lossless, in->release))
        return;
    /* A confirmed C120 release lets the first frame use a subsequent native
     * quality change. JPEG itself must never count as a RAW selection. */
    if (in->release == RAW_PC_C120 && in->quality == RAW_PC_TYPE_JPEG) {
        if (runtime->no_standby || !raw_pc_he_release(in->release, in->compression) ||
            in->jpeg_tier > RAW_PC_JPEG_TIER_MAX || in->star > RAW_PC_STAR_MAX)
            return;
    } else if (!raw_pc_combo_enabled(in->release, &shadow, 1) ||
               !raw_pc_selection(in->release, in->quality, in->compression, &selected_mode))
        return;
    plan->valid = plan->control_on = 1u;
    plan->hdr_mode = in->hdr_mode;
    plan->raw_lossless = in->raw_lossless;
    plan->release = in->release;
    plan->quality = in->quality;
    plan->compression = in->compression;
    plan->jpeg_tier = in->jpeg_tier;
    plan->star = in->star;
    plan->hsfc_result = raw_pc_hsfc(1u, 1, in->release, in->compression);
    plan->combo_enabled = plan->selected = selected_mode != RAW_PC_FRAME_MODE_JPEG;
    plan->selected_mode = selected_mode;
    display = raw_pc_display_quality(in->release, in->quality,
                                     in->compression, in->jpeg_tier, 1);
    plan->display_valid = display != RAW_PC_DISPLAY_NONE ? 1u : 0u;
    plan->display_quality = display;
    plan->status_hsfc = plan->hsfc_result;
    plan->status_frame_mode = plan->selected_mode;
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
    const FxZ63RawPrecapturePlan *plan = &runtime->plan;
    return runtime->gate_on && plan->valid && status->allowed == 1u &&
        status->release == plan->release && status->quality == plan->quality &&
        status->compression == plan->compression && status->hsfc == plan->status_hsfc &&
        status->frame_mode == plan->status_frame_mode && sync_ring(runtime, status);
}

static void clear_plan(void)
{
    reset_observation(&pc);
    pc.plan = (FxZ63RawPrecapturePlan){0};
    pc.op = PC_OP_CLEAR;
}

static void finish_reply(const FxServiceModule *api, const FxServiceReply *reply)
{
    uint32_t op = pc.op;
    pc.op = PC_OP_IDLE;
    if (op == PC_OP_FINISH) {
        /* Extension owners on beta.3 return FX_STATE and retire after two quiet steps. */
        if (reply->result != FX_BUSY) pc.stopped = 2u;
        return;
    }
    if (op == PC_OP_OPEN_RAW && mm2_open_ok(reply)) {
        pc.raw_binding = reply->value[0];
        return;
    }
    if (reply->result == FX_OK) {
        if (op == PC_OP_RAW_SNAPSHOT && reply->bytes == sizeof(pc.inputs)) {
            decode_bytes(&pc.inputs, reply->data, sizeof(pc.inputs));
            const int standby = pc.active && !pc.plan.selected;
            build_plan(&pc);
            /* Do not submit stale JPEG requests across a picker change. */
            if (standby && reply->value[0] == 1u && pc.plan.valid && !pc.plan.selected) return;
            if (pc.plan.valid) pc.op = PC_OP_RAW_CONFIGURE;
            else if (pc.active) clear_plan();
            return;
        }
        if (op == PC_OP_CLOSE) {
            pc.raw_binding = 0u;
            pc.active = 0u;
            return;
        }
        if (op == PC_OP_CLEAR || op == PC_OP_RAW_CONFIGURE) {
            pc.active = pc.plan.valid;
            if (pc.active && pc.plan.selected) pc.op = PC_OP_RAW_STATUS;
            return;
        }
        if (op == PC_OP_RAW_STATUS && reply->bytes == sizeof(FxZ63RawPrecaptureStatus)) {
            FxZ63RawPrecaptureStatus status;
            decode_bytes(&status, reply->data, sizeof(status));
            if (evaluate_status(&pc, &status)) return;
        }
    }
    /* Older v1 ports reject standby. Keep the ordinary RAW path available. */
    if (op == PC_OP_RAW_CONFIGURE && !pc.plan.selected && reply->result == FX_ARGUMENT)
        pc.no_standby = 1u;
    if (reply->result == FX_STALE) {
        pc.raw_binding = 0u;
        pc.active = 0u;
    }
    if (pc.raw_binding && (op == PC_OP_CLEAR || op == PC_OP_CLOSE)) pc.op = PC_OP_CLOSE;
    else if (pc.raw_binding && (pc.active || op == PC_OP_RAW_CONFIGURE)) clear_plan();
    else reset_observation(&pc);
    pc.retry_at = api->time_ms + 500u;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes < sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required) return FX_CAPABILITY;
    if (pc.owner != api->owner || pc.generation != api->generation) {
        pc = (RawPcRuntime){.owner = api->owner, .generation = api->generation};
    }
    if (api->event == FX_EVENT_STOP && !pc.stopped) {
        pc.stopped = 1u;
        /* The first grace step can discard the previous reply. Detach is
         * still authoritative even when CONFIGURE was not acknowledged. */
        if (!api->exchange->reply.sequence) pc.client.pending = 0u;
    }
    if (pc.stopped && m2.owner == api->owner && m2.generation == api->generation &&
        m2.client.pending) {
        /* Drain without dispatching another menu action during teardown. */
        if (api->exchange->reply.sequence && mm2_waiting(&m2, api)) return 0;
        FxServiceReply discarded;
        (void)fx_sdk_take(&m2.client, api, &discarded);
        m2.client.pending = 0u;
    }
    if (pc.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&pc.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            pc.client.pending = 0u;
            reply = (FxServiceReply){.result = FX_INTEGRITY};
        }
        finish_reply(api, &reply);
        if (!pc.stopped && pc.op != PC_OP_CLEAR) return 0;
    }
    if (!pc.stopped && mm2_step(&m2, &pc.client, api, &k_m2_spec)) return 0;
    pc.gate_on = !pc.stopped && m2.value_ready && m2.gate_value && m2.menu_handle[MM2_SWITCH];
    if (!pc.gate_on) {
        if (!pc.raw_binding) {
            if (pc.stopped == 1u && fx_sdk_lifecycle(&pc.client, api, FX_LIFE_FINISH, 0u) == FX_OK)
                pc.op = PC_OP_FINISH;
            return 0;
        }
        if (pc.active && !pc.stopped && pc.op != PC_OP_CLOSE) clear_plan();
        else pc.op = PC_OP_CLOSE; /* Detach also cancels the plan without changing the gate. */
    } else if (pc.op != PC_OP_CLEAR && pc.op != PC_OP_CLOSE && api->time_ms < pc.retry_at) {
        return 0;
    } else if (!pc.raw_binding) {
        pc.op = PC_OP_OPEN_RAW;
    } else if (pc.op == PC_OP_IDLE) {
        pc.op = PC_OP_RAW_SNAPSHOT;
    }
    switch (pc.op) {
    case PC_OP_CLOSE:
        (void)fx_sdk_platform(&pc.client, api, FX_BIND_CLOSE, pc.raw_binding, 0u, 0u, 0, 0u);
        break;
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
