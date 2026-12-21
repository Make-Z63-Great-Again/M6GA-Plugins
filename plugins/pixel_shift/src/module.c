#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "pixel_shift_policy.h"

/*
 * Runtime adapter for the extracted Pixel-shift selection policy.
 *
 * The Port owns frame listing, NEF decoding, merge execution, card I/O and
 * rollback. This module binds z63.gate, z63.menu and camera.photo.pixel_shift
 * through FxModuleServices and never holds firmware addresses, route
 * assembly, card paths or direct card I/O.
 */

#define PX_FEATURE_ID 25u

/* FX_EVENT_ACTION event_value encoding (documented in README.md). */
#define PX_ACTION_CYCLE_SIZE 1u
#define PX_ACTION_CLEAR 2u
#define PX_ACTION_MERGE 3u
#define PX_ACTION_TOGGLE_BASE 16u
#define PX_ACTION_TOGGLE_LIMIT (PX_ACTION_TOGGLE_BASE + PXS_MAX_FRAMES)

/* z63.menu DISPATCH value layout: low byte group size, then selected count,
 * frame count, merge state, allowed, busy and optional report flags. */
#define PX_MENU_MERGE_UNSUPPORTED (1u << 30)

_Static_assert(FX_Z63_GATE_VERSION == 1u, "pixel_shift gate ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "pixel_shift menu ABI");
_Static_assert(FX_Z63_PIXEL_SHIFT_VERSION == 1u, "pixel_shift service ABI");
_Static_assert(FX_Z63_PIXEL_SHIFT_MAX_FRAMES == PXS_MAX_FRAMES,
               "pixel_shift frame limit");
_Static_assert(sizeof(FxZ63PixelShiftStatus) == 36u,
               "pixel_shift status ABI");

enum {
    PX_OP_OPEN_GATE = 1,
    PX_OP_GATE_GET,
    PX_OP_OPEN_MENU,
    PX_OP_MENU_REGISTER,
    PX_OP_MENU_SHOW,
    PX_OP_ACTIVE,
    PX_OP_OPEN_PIXEL_ACTIVE,
    PX_OP_STATUS,
    PX_OP_ACTION,
    PX_OP_VERIFY,
    PX_OP_DISPATCH,
    PX_OP_CLOSE_PIXEL,
    PX_OP_FAIL_CLOSED,
    PX_OP_STOP_GROUP,
    PX_OP_STOP_CLEAR,
    PX_OP_STOP_GATE,
    PX_OP_STOP_PERSIST,
    PX_OP_STOP_DISPATCH,
    PX_OP_STOP_HIDE,
    PX_OP_STOP_UNREGISTER,
    PX_OP_STOP_CLOSE_PIXEL,
    PX_OP_STOP_CLOSE_GATE,
    PX_OP_STOP_CLOSE_MENU,
    PX_OP_STOPPED,
};

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t op;
    uint32_t ready;
    uint32_t setup_done;
    uint32_t stopping;
    uint32_t stopped;
    uint32_t gate_on;
    uint32_t menu_handle;
    uint32_t menu_visible;
    uint32_t menu_value;
    uint32_t menu_value_valid;
    uint64_t gate_binding;
    uint64_t pixel_binding;
    uint64_t menu_binding;
    FxZ63PixelShiftStatus status;
    uint32_t status_valid;
    uint32_t local_mask;
    uint32_t mask_known;
    uint32_t requested_action;
    uint32_t merge_unsupported;
    uint32_t act_kind;
    uint32_t act_next_group;
    uint32_t act_next_mask;
    uint32_t act_prev_selected;
    uint32_t act_known;
    uint32_t dispatch_value;
    uint32_t stop_cycles_left;
} PxRuntime;

static PxRuntime px;
static uint32_t policy_checked;

static int is_stop_op(uint32_t op)
{
    return op >= PX_OP_STOP_GROUP && op <= PX_OP_STOPPED;
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t pack_menu(uint32_t group, uint32_t selected, uint32_t frames,
                          uint32_t state, uint32_t allowed, uint32_t busy,
                          uint32_t extra)
{
    return (group & 0xffu) | ((selected & 0xffu) << 8) |
           ((frames & 0xffu) << 16) | ((state & 0xfu) << 24) |
           ((allowed & 1u) << 28) | ((busy & 1u) << 29) | extra;
}

static uint32_t stock_menu_value(void)
{
    return pack_menu(PXS_GROUP_DEFAULT, 0u, 0u, PXS_MERGE_IDLE, 0u, 0u, 0u);
}

/* Keep the extracted policy compiled and fail closed if it drifts from the
 * Port service contract. */
static int policy_self_check(void)
{
    uint32_t mask = 0u;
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

    if (!pxs_allowed(1, 1) || !pxs_editable(1, 1, 0) ||
        pxs_editable(1, 1, 1)) {
        return 0;
    }
    if (!pxs_supported_group(4u) || pxs_supported_group(5u) ||
        pxs_effective_group(0u) != PXS_GROUP_DEFAULT ||
        pxs_next_group(4u) != 8u || pxs_preferred_group(3u) != 32u ||
        pxs_preferred_group(4u) != 0u) {
        return 0;
    }
    if (pxs_selected_count(0x5u) != 2u ||
        !pxs_cycle_group(4u, 1, &next_group, &next_mask) ||
        next_group != 8u || next_mask != 0u) {
        return 0;
    }
    mask = 0u;
    if (!pxs_toggle_frame(0u, 3u, 32u, 1, &mask) || mask != 8u ||
        !pxs_clear_frames(1, &mask) || mask != 0u) {
        return 0;
    }
    if (!pxs_group_valid(1, 4u, 0xfu, 8u, &next_group) ||
        next_group != 4u ||
        !pxs_merge_request_valid(1, 4u, 0xfu, 8u, 4u, &next_group) ||
        pxs_run_preflight(1, 4u, 0xfu, 8u, 0, 1, &next_group) !=
            PXS_RUN_OK ||
        pxs_run_preflight(1, 4u, 0xfu, 8u, 0, 0, &next_group) !=
            PXS_RUN_CAPABILITY) {
        return 0;
    }
    if (pxs_merge_state(1, 0) != PXS_MERGE_DONE ||
        pxs_merge_state(0, 1) != PXS_MERGE_CANCELLED ||
        pxs_run_state(0) != PXS_MERGE_FAILED ||
        pxs_on_complete_state(1u, 0, PXS_MERGE_DONE) != PXS_MERGE_FAILED ||
        pxs_reset_state(0, PXS_MERGE_FAILED) != PXS_MERGE_IDLE ||
        !pxs_progress_total(640u, 480u, &pixels) || pixels != 307200u) {
        return 0;
    }
    if (!pxs_is_nef_name("DSC_0001.nef") ||
        !pxs_frame_path_valid("A:\\DCIM\\DSC_0001.NEF") ||
        !pxs_output_path("A:\\DCIM\\DSC_0001.NEF", output,
                         (uint32_t)sizeof(output)) || output[0] != 'A' ||
        !pxs_set_frames(frames, paths, bytes, 2u, &count) || count != 2u ||
        !pxs_sort_frames(frames, count) || frames[0].path[0] != 'A' ||
        !pxs_nefx_header_encode(&meta, header) || header[0] != 'F' ||
        !pxs_sink_prepare_paths("A:\\DCIM\\X_MERGED.NEFX", 4u, final_copy,
                                (uint32_t)sizeof(final_copy), temp_path,
                                (uint32_t)sizeof(temp_path))) {
        return 0;
    }
    if (!pxs_sink_can_begin(1, 1, sink.state)) {
        return 0;
    }
    sink.state = 1u;
    pixels = 0u;
    if (!pxs_sink_stage_length(&sink, 1, 1, 4u, &pixels) || pixels != 8u) {
        return 0;
    }
    sink.written = 16u;
    if (!pxs_sink_can_commit(&sink, 1, 0) ||
        !pxs_sink_abort_removes_temp(1u)) {
        return 0;
    }
    return 1;
}

static int decode_status(const FxServiceReply *reply,
                         FxZ63PixelShiftStatus *out)
{
    if (!reply || !out ||
        reply->bytes != (uint32_t)sizeof(FxZ63PixelShiftStatus)) {
        return 0;
    }
    out->allowed = read_le32(reply->data + 0u);
    out->group_size = read_le32(reply->data + 4u);
    out->frame_count = read_le32(reply->data + 8u);
    out->selected = read_le32(reply->data + 12u);
    out->busy = read_le32(reply->data + 16u);
    out->merge_state = read_le32(reply->data + 20u);
    out->last_result = read_le32(reply->data + 24u);
    out->progress_staged = read_le32(reply->data + 28u);
    out->progress_total = read_le32(reply->data + 32u);
    return 1;
}

static int status_fields_valid(const FxZ63PixelShiftStatus *status)
{
    if (status->allowed > 1u || status->busy > 1u ||
        !pxs_supported_group(status->group_size) ||
        status->frame_count > PXS_MAX_FRAMES ||
        status->selected > status->frame_count ||
        status->merge_state > PXS_MERGE_CANCELLED) {
        return 0;
    }
    return 1;
}

static void sync_local_mask(uint32_t selected)
{
    if (selected == 0u) {
        px.local_mask = 0u;
        px.mask_known = 1u;
        return;
    }
    if (px.mask_known && pxs_selected_count(px.local_mask) != selected) {
        px.mask_known = 0u;
        px.local_mask = 0u;
    }
}

static uint32_t current_menu_value(void)
{
    if (!px.gate_on || !px.status_valid) {
        return stock_menu_value();
    }
    return pack_menu(
        pxs_effective_group(px.status.group_size), px.status.selected,
        px.status.frame_count, px.status.merge_state,
        pxs_allowed(1, px.status.allowed != 0u) ? 1u : 0u,
        px.status.busy ? 1u : 0u, px.merge_unsupported);
}

static int submit_dispatch(const FxServiceModule *api, uint32_t value)
{
    if (!px.menu_handle || !px.menu_visible || !px.menu_binding) {
        return 0;
    }
    if (fx_sdk_z63_menu_dispatch(&px.client, api, px.menu_binding,
                                 px.menu_handle, FX_INPUT_CHANGE,
                                 value) != FX_OK) {
        return 0;
    }
    px.dispatch_value = value;
    px.op = PX_OP_DISPATCH;
    return 1;
}

static int maybe_dispatch(const FxServiceModule *api)
{
    uint32_t desired;
    if (px.stopping) {
        return 0;
    }
    desired = current_menu_value();
    if (!px.menu_handle || !px.menu_visible ||
        (px.menu_value_valid && px.menu_value == desired)) {
        return 0;
    }
    return submit_dispatch(api, desired);
}

static void fail_to_stock(const FxServiceModule *api)
{
    px.status_valid = 0u;
    px.mask_known = 0u;
    px.local_mask = 0u;
    px.merge_unsupported = 0u;
    px.requested_action = 0u;
    if (!maybe_dispatch(api)) {
        px.op = PX_OP_ACTIVE;
    }
}

static void start_stop(void)
{
    px.stopping = 1u;
    px.requested_action = 0u;
}

static int execute_action(const FxServiceModule *api)
{
    uint32_t action = px.requested_action;
    int allowed;
    int editable;

    px.requested_action = 0u;
    if (!action || !px.gate_on || !px.status_valid) {
        return maybe_dispatch(api);
    }
    allowed = pxs_allowed(1, px.status.allowed != 0u);
    editable = pxs_editable(1, px.status.allowed != 0u,
                            px.status.busy != 0u);
    if (action == PX_ACTION_CYCLE_SIZE) {
        uint32_t next_group = 0u;
        uint32_t next_mask = 0u;
        if (pxs_cycle_group(px.status.group_size, editable, &next_group,
                            &next_mask) &&
            fx_sdk_z63_pixel_shift_cycle_size(
                &px.client, api, px.pixel_binding) == FX_OK) {
            px.act_kind = PX_ACTION_CYCLE_SIZE;
            px.act_next_group = next_group;
            px.act_next_mask = next_mask;
            px.act_known = 1u;
            px.op = PX_OP_ACTION;
            return 1;
        }
    } else if (action == PX_ACTION_CLEAR) {
        uint32_t next_mask = 0u;
        if (pxs_clear_frames(editable, &next_mask) &&
            fx_sdk_z63_pixel_shift_clear(
                &px.client, api, px.pixel_binding) == FX_OK) {
            px.act_kind = PX_ACTION_CLEAR;
            px.act_next_mask = next_mask;
            px.act_known = 1u;
            px.op = PX_OP_ACTION;
            return 1;
        }
    } else if (action >= PX_ACTION_TOGGLE_BASE &&
               action < PX_ACTION_TOGGLE_LIMIT) {
        uint32_t index = action - PX_ACTION_TOGGLE_BASE;
        uint32_t next_mask = 0u;
        int known = 0;
        int ok;
        if (px.mask_known) {
            known = pxs_toggle_frame(px.local_mask, index,
                                     px.status.frame_count, editable,
                                     &next_mask);
            ok = known;
        } else {
            ok = pxs_toggle_frame(0u, index, px.status.frame_count,
                                  editable, &next_mask);
        }
        if (ok &&
            fx_sdk_z63_pixel_shift_toggle(
                &px.client, api, px.pixel_binding, index) == FX_OK) {
            px.act_kind = action;
            px.act_prev_selected = px.status.selected;
            px.act_known = known ? 1u : 0u;
            px.act_next_mask = known ? next_mask : 0u;
            px.op = PX_OP_ACTION;
            return 1;
        }
    } else if (action == PX_ACTION_MERGE) {
        uint32_t selected = 0u;
        uint32_t mask = px.mask_known ? px.local_mask : 0u;
        pxs_run_result run = pxs_run_preflight(
            allowed, px.status.group_size, mask, px.status.frame_count,
            px.status.busy != 0u, 0, &selected);
        (void)selected;
        if (run == PXS_RUN_CAPABILITY) {
            px.merge_unsupported = PX_MENU_MERGE_UNSUPPORTED;
        }
        return maybe_dispatch(api);
    }
    return maybe_dispatch(api);
}

static void finish_status(const FxServiceModule *api,
                          const FxServiceReply *reply, int after_action)
{
    FxZ63PixelShiftStatus status;
    uint32_t expected = 0u;
    int ok = 0;

    if (px.stopping) {
        return;
    }
    px.merge_unsupported = 0u;
    if (reply->result != (uint32_t)FX_OK ||
        !decode_status(reply, &status) || !status_fields_valid(&status)) {
        fail_to_stock(api);
        return;
    }
    px.status = status;
    px.status_valid = 1u;
    if (!after_action) {
        sync_local_mask(status.selected);
        if (px.requested_action) {
            if (!execute_action(api)) {
                px.op = PX_OP_ACTIVE;
            }
            return;
        }
        if (!maybe_dispatch(api)) {
            px.op = PX_OP_ACTIVE;
        }
        return;
    }
    if (px.act_kind == PX_ACTION_CYCLE_SIZE) {
        ok = status.group_size == px.act_next_group &&
             status.selected == pxs_selected_count(px.act_next_mask);
        if (ok) {
            px.local_mask = px.act_next_mask;
            px.mask_known = 1u;
        }
    } else if (px.act_kind == PX_ACTION_CLEAR) {
        ok = status.selected == pxs_selected_count(px.act_next_mask);
        if (ok) {
            px.local_mask = px.act_next_mask;
            px.mask_known = 1u;
        }
    } else if (px.act_known) {
        expected = pxs_selected_count(px.act_next_mask);
        ok = status.selected == expected;
        if (ok) {
            px.local_mask = px.act_next_mask;
            px.mask_known = 1u;
        }
    } else {
        ok = (status.selected + 1u == px.act_prev_selected ||
              px.act_prev_selected + 1u == status.selected);
        px.mask_known = 0u;
        px.local_mask = 0u;
    }
    px.act_kind = 0u;
    px.act_known = 0u;
    if (!ok) {
        fail_to_stock(api);
        return;
    }
    if (!maybe_dispatch(api)) {
        px.op = PX_OP_ACTIVE;
    }
}

static uint32_t count_cycles_to_default(uint32_t group)
{
    uint32_t current = pxs_effective_group(group);
    uint32_t cycles = 0u;
    while (current != PXS_GROUP_DEFAULT && cycles < 4u) {
        current = pxs_next_group(current);
        ++cycles;
    }
    return current == PXS_GROUP_DEFAULT ? cycles : 0u;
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
            px.gate_on = 0u;
            px.status_valid = 0u;
            px.mask_known = 0u;
            px.local_mask = 0u;
            px.merge_unsupported = 0u;
            px.requested_action = 0u;
            if (px.pixel_binding && !px.stopping) {
                if (fx_sdk_platform(&px.client, api, FX_BIND_CLOSE,
                                    px.pixel_binding, 0u, 0u, 0, 0u) ==
                    FX_OK) {
                    px.op = PX_OP_CLOSE_PIXEL;
                    break;
                }
                px.pixel_binding = 0u;
            }
            if (!maybe_dispatch(api)) {
                px.op = PX_OP_ACTIVE;
            }
            break;
        }
        px.gate_on = 1u;
        if (!px.pixel_binding && !px.stopping) {
            if (fx_sdk_open(&px.client, api,
                            FX_Z63_PIXEL_SHIFT_BINDING,
                            FX_Z63_PIXEL_SHIFT_VERSION) == FX_OK) {
                px.op = PX_OP_OPEN_PIXEL_ACTIVE;
            } else {
                fail_to_stock(api);
            }
            break;
        }
        px.op = PX_OP_STATUS;
        break;
    case PX_OP_CLOSE_PIXEL:
        px.pixel_binding = 0u;
        if (!maybe_dispatch(api)) {
            px.op = PX_OP_ACTIVE;
        }
        break;
    case PX_OP_OPEN_PIXEL_ACTIVE:
        if (result == FX_OK && reply->value[0]) {
            px.pixel_binding = reply->value[0];
            px.op = PX_OP_STATUS;
        } else {
            fail_to_stock(api);
        }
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
                                    PX_FEATURE_ID, 0u) == FX_OK) {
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
            px.op = PX_OP_ACTIVE;
        } else if (result == FX_STALE) {
            px.menu_handle = 0u;
            px.menu_visible = 0u;
            px.op = PX_OP_MENU_REGISTER;
        } else {
            px.menu_visible = 0u;
            px.setup_done = 1u;
            if (px.gate_on && px.gate_binding && !px.stopping &&
                fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                    PX_FEATURE_ID, 0u) == FX_OK) {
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
        px.mask_known = 0u;
        px.op = PX_OP_ACTIVE;
        break;
    case PX_OP_STATUS:
        finish_status(api, reply, 0);
        break;
    case PX_OP_ACTION:
        if (result != FX_OK) {
            px.act_kind = 0u;
            px.act_known = 0u;
            px.mask_known = 0u;
            px.local_mask = 0u;
            px.status_valid = 0u;
            px.op = PX_OP_STATUS;
        } else {
            px.op = PX_OP_VERIFY;
        }
        break;
    case PX_OP_VERIFY:
        finish_status(api, reply, 1);
        break;
    case PX_OP_DISPATCH:
        if (result == FX_OK) {
            px.menu_value = px.dispatch_value;
            px.menu_value_valid = 1u;
            px.op = PX_OP_ACTIVE;
        } else if (result == FX_STALE) {
            px.menu_handle = 0u;
            px.menu_visible = 0u;
            px.menu_value_valid = 0u;
            px.op = PX_OP_MENU_REGISTER;
        } else {
            px.menu_value_valid = 0u;
            px.op = PX_OP_ACTIVE;
        }
        break;
    case PX_OP_ACTIVE:
        px.op = PX_OP_ACTIVE;
        break;
    case PX_OP_STOP_GROUP:
        if (result != FX_OK) {
            px.stop_cycles_left = 0u;
        } else if (px.stop_cycles_left) {
            --px.stop_cycles_left;
        }
        px.op = px.stop_cycles_left ? PX_OP_STOP_GROUP : PX_OP_STOP_CLEAR;
        break;
    case PX_OP_STOP_CLEAR:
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
        start_stop();
        px.op = PX_OP_STOP_GROUP;
        px.stop_cycles_left = (px.ready && px.gate_on &&
                               px.pixel_binding && px.status_valid)
            ? count_cycles_to_default(px.status.group_size) : 0u;
    }
}

static int stop_step(const FxServiceModule *api)
{
    for (;;) {
        switch (px.op) {
        case PX_OP_STOP_GROUP:
            if (px.stop_cycles_left && px.gate_on &&
                px.pixel_binding && px.ready) {
                if (fx_sdk_z63_pixel_shift_cycle_size(
                        &px.client, api, px.pixel_binding) == FX_OK) {
                    return 0;
                }
            }
            px.stop_cycles_left = 0u;
            px.op = PX_OP_STOP_CLEAR;
            break;
        case PX_OP_STOP_CLEAR:
            if (px.gate_on && px.pixel_binding && px.ready) {
                if (fx_sdk_z63_pixel_shift_clear(
                        &px.client, api, px.pixel_binding) == FX_OK) {
                    return 0;
                }
            }
            px.op = PX_OP_STOP_GATE;
            break;
        case PX_OP_STOP_GATE:
            if (px.gate_binding && px.gate_on) {
                if (fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                        PX_FEATURE_ID, 0u) == FX_OK) {
                    return 0;
                }
                px.gate_on = 0u;
            }
            px.op = PX_OP_STOP_DISPATCH;
            break;
        case PX_OP_STOP_PERSIST:
            if (px.gate_binding && px.ready) {
                if (fx_sdk_z63_gate_persist(
                        &px.client, api, px.gate_binding) == FX_OK) {
                    return 0;
                }
            }
            px.op = PX_OP_STOP_DISPATCH;
            break;
        case PX_OP_STOP_DISPATCH:
            if (px.menu_handle && px.menu_visible &&
                px.menu_value_valid &&
                px.menu_value != stock_menu_value() &&
                submit_dispatch(api, stock_menu_value())) {
                px.op = PX_OP_STOP_DISPATCH;
                return 0;
            }
            px.op = PX_OP_STOP_HIDE;
            break;
        case PX_OP_STOP_HIDE:
            if (px.menu_handle && px.menu_visible && px.menu_binding) {
                if (fx_sdk_z63_menu_show(
                        &px.client, api, px.menu_binding, px.menu_handle,
                        0u) == FX_OK) {
                    return 0;
                }
                px.menu_visible = 0u;
            }
            px.op = PX_OP_STOP_UNREGISTER;
            break;
        case PX_OP_STOP_UNREGISTER:
            if (px.menu_handle && px.menu_binding) {
                if (fx_sdk_z63_menu_unregister(
                        &px.client, api, px.menu_binding,
                        px.menu_handle) == FX_OK) {
                    return 0;
                }
                px.menu_handle = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_PIXEL;
            break;
        case PX_OP_STOP_CLOSE_PIXEL:
            if (px.pixel_binding) {
                if (fx_sdk_platform(
                        &px.client, api, FX_BIND_CLOSE,
                        px.pixel_binding, 0u, 0u, 0, 0u) == FX_OK) {
                    return 0;
                }
                px.pixel_binding = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_GATE;
            break;
        case PX_OP_STOP_CLOSE_GATE:
            if (px.gate_binding) {
                if (fx_sdk_platform(
                        &px.client, api, FX_BIND_CLOSE,
                        px.gate_binding, 0u, 0u, 0, 0u) == FX_OK) {
                    return 0;
                }
                px.gate_binding = 0u;
            }
            px.op = PX_OP_STOP_CLOSE_MENU;
            break;
        case PX_OP_STOP_CLOSE_MENU:
            if (px.menu_binding) {
                if (fx_sdk_platform(
                        &px.client, api, FX_BIND_CLOSE,
                        px.menu_binding, 0u, 0u, 0, 0u) == FX_OK) {
                    return 0;
                }
                px.menu_binding = 0u;
            }
            px.op = PX_OP_STOPPED;
            break;
        case PX_OP_STOPPED:
            px.stopped = 1u;
            return 0;
        default:
            px.op = PX_OP_STOP_GROUP;
            px.stop_cycles_left = (px.ready && px.gate_on &&
                                   px.pixel_binding && px.status_valid)
                ? count_cycles_to_default(px.status.group_size) : 0u;
            break;
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api;

    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule)) {
        return (int)FX_ARGUMENT;
    }
    api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) {
        return (int)FX_ARGUMENT;
    }
    if ((api->capabilities &
         (FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING)) !=
        (FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING)) {
        return (int)FX_CAPABILITY;
    }
    if (!policy_checked) {
        if (!policy_self_check()) {
            return (int)FX_INTEGRITY;
        }
        policy_checked = 1u;
    }
    if (px.owner != api->owner || px.generation != api->generation) {
        px = (PxRuntime){0};
        px.owner = api->owner;
        px.generation = api->generation;
        px.op = PX_OP_OPEN_GATE;
        px.menu_value = stock_menu_value();
        px.menu_value_valid = 1u;
    }
    if (api->event == FX_EVENT_STOP) {
        if (!px.stopped) {
            start_stop();
        }
    } else if (api->event == FX_EVENT_ACTION && !px.stopping &&
               !px.stopped) {
        uint32_t value = api->event_value;
        if (value == PX_ACTION_CYCLE_SIZE || value == PX_ACTION_CLEAR ||
            value == PX_ACTION_MERGE ||
            (value >= PX_ACTION_TOGGLE_BASE &&
             value < PX_ACTION_TOGGLE_LIMIT)) {
            px.requested_action = value;
        }
    }
    if (px.stopped) {
        return 0;
    }
    if (px.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&px.client, api, &reply);
        if (taken == FX_BUSY) {
            return 0;
        }
        if (taken != FX_OK) {
            px.client.pending = 0u;
            return 0;
        }
        finish_reply(api, &reply);
        return 0;
    }
    if (px.stopping) {
        return stop_step(api);
    }
    switch (px.op) {
    case PX_OP_OPEN_GATE:
        (void)fx_sdk_open(&px.client, api, FX_Z63_GATE_BINDING,
                          FX_Z63_GATE_VERSION);
        break;
    case PX_OP_GATE_GET:
        (void)fx_sdk_z63_gate_get(&px.client, api, px.gate_binding,
                                  PX_FEATURE_ID);
        break;
    case PX_OP_OPEN_MENU:
        (void)fx_sdk_open(&px.client, api, FX_Z63_MENU_BINDING,
                          FX_Z63_MENU_VERSION);
        break;
    case PX_OP_MENU_REGISTER:
        (void)fx_sdk_z63_menu_register(&px.client, api, px.menu_binding,
                                       PX_FEATURE_ID);
        break;
    case PX_OP_MENU_SHOW:
        (void)fx_sdk_z63_menu_show(&px.client, api, px.menu_binding,
                                   px.menu_handle, 1u);
        break;
    case PX_OP_ACTIVE:
        if (fx_sdk_z63_gate_get(&px.client, api, px.gate_binding,
                                PX_FEATURE_ID) == FX_OK) {
            px.op = PX_OP_GATE_GET;
        }
        break;
    case PX_OP_STATUS:
    case PX_OP_VERIFY:
        (void)fx_sdk_z63_pixel_shift_status(&px.client, api,
                                            px.pixel_binding);
        break;
    case PX_OP_FAIL_CLOSED:
        (void)fx_sdk_z63_gate_set(&px.client, api, px.gate_binding,
                                  PX_FEATURE_ID, 0u);
        break;
    default:
        px.op = PX_OP_ACTIVE;
        break;
    }
    return 0;
}
