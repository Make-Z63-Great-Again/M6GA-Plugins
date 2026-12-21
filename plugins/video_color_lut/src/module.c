#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_menu.h"
#include "vcl_view_assist.h"

/*
 * Portable ABI-1 runtime for video_color_lut.
 *
 * FxModuleServices calls are asynchronous: submit at most one copied request
 * and consume its reply on a later entry. Services are opened in a fixed
 * order, with z63.file last. Its attach is refused before APP_READY, so every
 * card call and every policy mutation stays gated by a successful attach.
 * With no ACTION event the module is dormant (default off): it opens/checks
 * bindings but does not write tone, curves, or card files.
 *
 * Service bindings: z63.log_curve, z63.view_assist, z63.tone, z63.file,
 * z63.menu, z63.gate.
 */

#define VCL_CFG_BYTES 248u
#define VCL_CFG_NAME_MAX 64u
#define VCL_CFG_MAGIC "FXLUT3"
#define VCL_LUT_READ_CHUNK \
    (FX_SERVICE_BYTES - (uint32_t)sizeof(FxFileRequest))
#define VCL_MENU_RETRY_MS 1000u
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
_Static_assert(FX_Z63_VIEW_ASSIST_TABLE_MATRIX == 0u &&
               FX_Z63_VIEW_ASSIST_TABLE_CURVE_A == 1u &&
               FX_Z63_VIEW_ASSIST_TABLE_CURVE_B == 2u,
               "z63.view_assist table ids");

enum {
    VCL_STEP_IDLE = 0,
    VCL_STEP_OPEN_LOG,
    VCL_STEP_OPEN_VA,
    VCL_STEP_OPEN_TONE,
    VCL_STEP_OPEN_FILE,
    VCL_STEP_GET_FILE_TYPE,
    VCL_STEP_GET_TONE,
    VCL_STEP_GET_VA,
    VCL_STEP_CFG_OPEN,
    VCL_STEP_CFG_READ,
    VCL_STEP_CFG_CLOSE,
    VCL_STEP_LUT_OPEN,
    VCL_STEP_LUT_READ,
    VCL_STEP_LUT_CLOSE,
    VCL_STEP_COMPILE,
    VCL_STEP_SET_TONE,
    VCL_STEP_APPLY_CURVE,
    VCL_STEP_VA_SYNC,
    VCL_STEP_VA_QUERY,
    VCL_STEP_CLEAN_FILE,
    VCL_STEP_CLEAN_CURVE,
    VCL_STEP_CLEAN_VA_RESTORE,
    VCL_STEP_CLEAN_VA_INVALIDATE,
    VCL_STEP_CLEAN_TONE,
    VCL_STEP_CLEAN_DONE,
    VCL_STEP_STOPPED,
    VCL_STEP_MENU_WAIT,
};

enum {
    VCL_FILE_NONE = 0,
    VCL_FILE_CFG,
    VCL_FILE_LUT,
};

enum {
    VCL_MENU_IDLE = 0,
    VCL_MENU_GATE_OPEN,
    VCL_MENU_LOOKUP,
    VCL_MENU_GET,
    VCL_MENU_DETECT,
    VCL_MENU_OPEN,
    VCL_MENU_REGISTER,
    VCL_MENU_EVENT,
    VCL_MENU_SET_GATE,
    VCL_MENU_UPDATE,
    VCL_MENU_PERSIST,
    VCL_MENU_RESYNC,
};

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
    uint32_t file_kind;
    uint32_t cleanup_retry;
    uint32_t va_query_role;
    uint32_t va_active;
    uint32_t cfg_valid;
    uint32_t dirty_tone;
    uint32_t dirty_curve;
    uint32_t dirty_va;
    uint32_t tone_attempted;
    uint32_t curve_attempted;
    uint32_t va_attempted;
    uint32_t applied_type;
    uint64_t log_binding;
    uint64_t va_binding;
    uint64_t tone_binding;
    uint64_t file_binding;
    uint64_t file_handle;
    uint8_t file_name[64];
    uint8_t cfg[VCL_CFG_BYTES];
    uint8_t cache_invalid;
    const uint16_t *curve;
    vcl_lut3d_parser parser;
    vcl_lut3d_state lut;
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
} VclRuntime;

static VclRuntime vcl;
static uint16_t vcl_resampled[229];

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

static int text_equal(const char *left, const char *right)
{
    if (!left || !right)
        return 0;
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

static int is_cleanup_step(uint32_t step)
{
    return step >= VCL_STEP_CLEAN_FILE && step <= VCL_STEP_CLEAN_DONE;
}

static void reset_runtime(const FxServiceModule *api)
{
    zero_bytes(&vcl, (uint32_t)sizeof(vcl));
    vcl.owner = api->owner;
    vcl.generation = api->generation;
    vcl.requested_type = VCL_LOG_NLOG;
    vcl.step = VCL_STEP_OPEN_LOG;
    vcl_lut3d_init(&vcl.lut);
}

static void request_cleanup(int from_action)
{
    vcl.armed = 0u;
    vcl.cycle_requested = 1u;
    vcl.cleanup_needed = 1u;
    if (from_action)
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
    if (!vcl.file_handle && !vcl.dirty_tone && !vcl.dirty_curve &&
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
    vcl.va_query_role = 3u;
    if (vcl.file_handle)
        vcl.step = VCL_STEP_CLEAN_FILE;
    else
        vcl.step = VCL_STEP_CLEAN_CURVE;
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
    state.lut3d_route = VCL_VA_MODE_BOTH;
    state.lut3d_strength = vcl.cfg_valid ?
        read_le32(vcl.cfg + 8u) : VCL_LUT3D_STRENGTH_DEFAULT;
    state.native_va = vcl.va_mode;
    state.native_va_ok = vcl.va_read_ok ? 1 : 0;
    state.va_index = 0u;
    state.va_variant = 0u;
    uint32_t kind = vcl_va_effective_kind(&state, vcl.requested_type);
    if (kind == VCL_LUT3D_KIND_PASSTHROUGH &&
        vcl.requested_type < VCL_LOG_COUNT)
        state.lut3d_kind_mask = UINT32_C(1) << vcl.requested_type;
    return state;
}

static int cfg_name_for_type(char name[VCL_CFG_NAME_MAX])
{
    if (!vcl.cfg_valid || vcl.requested_type == VCL_LOG_NLOG ||
        vcl.requested_type >= VCL_LOG_COUNT)
        return 0;
    const uint8_t *raw = vcl.cfg + 20u +
        vcl.requested_type * VCL_CFG_NAME_MAX;
    uint32_t n = 0u;
    while (n < VCL_CFG_NAME_MAX && raw[n])
        ++n;
    if (n < 4u || n >= VCL_CFG_NAME_MAX)
        return 0;
    for (uint32_t i = n; i < VCL_CFG_NAME_MAX; ++i)
        if (raw[i])
            return 0;
    if (!text_equal((const char *)raw + n - 5u, ".cube") &&
        !text_equal((const char *)raw + n - 4u, ".cub"))
        return 0;
    for (uint32_t i = 0u; i < n; ++i) {
        uint8_t ch = raw[i];
        if (ch < 0x21u || ch > 0x7eu || ch == '\\' || ch == '/' ||
            ch == ':' || (ch >= 'A' && ch <= 'Z'))
            return 0;
    }
    copy_bytes(name, raw, n + 1u);
    name[n] = '\0';
    return 1;
}

static const char *relative_lut_prefix(uint32_t type)
{
    if (type == VCL_LOG_SLOG3)
        return "LUTS\\SLOG3\\";
    if (type == VCL_LOG_LOG3G10)
        return "LUTS\\LOG3G10\\";
    return NULL;
}

static int build_lut_path(const char *name)
{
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
    if (!vcl_lut3d_path_valid(full))
        return 0;
    copy_bytes(vcl.file_name, rel_prefix, rel_prefix_len);
    copy_bytes(vcl.file_name + rel_prefix_len, name, name_len + 1u);
    return 1;
}

static int compile_curve_plan(void)
{
    if (!vcl.armed || vcl.requested_type == VCL_LOG_NLOG ||
        vcl.requested_type >= VCL_LOG_COUNT)
        return 0;
    uint32_t expected = vcl_log_expected_tone(vcl.file_type,
                                               vcl.requested_type);
    uint32_t key = vcl_log_tone_key(vcl.file_type);
    if (expected == UINT32_MAX || !key ||
        !vcl_log_tone_gate(vcl.file_type, expected) ||
        !vcl_log_custom_allowed(vcl.file_type, expected,
                                vcl.requested_type) ||
        vcl_log_selected_type(1u, 1, vcl.requested_type, vcl.file_type,
                              1, expected) != vcl.requested_type)
        return 0;

    vcl_va_state strength_state = va_snapshot();
    uint32_t strength = vcl_va_effective_strength(&strength_state);
    int derived = 0;
    if (vcl.lut_ready && vcl_lut3d_active(&vcl.lut) &&
        vcl_lut3d_resample_curve229_q15(&vcl.lut, strength,
                                        vcl_resampled)) {
        derived = 1;
    } else {
        vcl_lut3d_clear(&vcl.lut);
        vcl.lut_ready = 0u;
    }
    vcl.va = va_snapshot();

    vcl_log_curve_choice choice;
    if (!vcl_log_curve_select(vcl.requested_type,
                              derived ? vcl_resampled : NULL,
                              derived ? "3D LUT" : NULL, &choice) ||
        !choice.custom || !choice.curve)
        return 0;
    uint16_t decoded[33];
    if (!vcl_log_decode_curve33(vcl.requested_type, decoded))
        return 0;
    vcl.cache_invalid = vcl_va_cache_invalidate_value();
    if (vcl_va_table_cache_valid(vcl.cache_invalid, 0u) ||
        vcl_va_table_cache_valid(vcl.cache_invalid, 1u))
        return 0;

    vcl.tone_key = key;
    vcl.expected_tone = expected;
    vcl.curve = choice.curve;
    vcl.va_active = vcl_va_active(&vcl.va) ? 1u : 0u;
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

static int submit_va_query(const FxServiceModule *api)
{
    static const uint32_t roles[3] = {
        VCL_VA_TABLE_MATRIX, VCL_VA_TABLE_CURVE_B, VCL_VA_TABLE_CURVE_A,
    };
    while (vcl.va_query_role < 3u) {
        uint32_t role = roles[vcl.va_query_role++];
        vcl_va_table_selection selection;
        if (!vcl_va_select_table(&vcl.va, role, &selection) ||
            selection.source == VCL_VA_SOURCE_NONE)
            continue;
        uint32_t table = role == VCL_VA_TABLE_MATRIX ?
            FX_Z63_VIEW_ASSIST_TABLE_MATRIX :
            role == VCL_VA_TABLE_CURVE_B ?
                FX_Z63_VIEW_ASSIST_TABLE_CURVE_B :
                FX_Z63_VIEW_ASSIST_TABLE_CURVE_A;
        return fx_sdk_z63_view_assist_query(
                   &vcl.client, api, vcl.va_binding, table) == FX_OK;
    }
    return 0;
}

static FxResult submit_step(const FxServiceModule *api, uint32_t step)
{
    switch (step) {
    case VCL_STEP_OPEN_LOG:
        return fx_sdk_open(&vcl.client, api, FX_Z63_LOG_CURVE_BINDING,
                           FX_Z63_LOG_CURVE_VERSION);
    case VCL_STEP_OPEN_VA:
        return fx_sdk_open(&vcl.client, api, FX_Z63_VIEW_ASSIST_BINDING,
                           FX_Z63_VIEW_ASSIST_VERSION);
    case VCL_STEP_OPEN_TONE:
        return fx_sdk_open(&vcl.client, api, FX_Z63_TONE_BINDING,
                           FX_Z63_TONE_VERSION);
    case VCL_STEP_OPEN_FILE:
        return fx_sdk_open(&vcl.client, api, FX_Z63_FILE_BINDING,
                           FX_Z63_FILE_VERSION);
    case VCL_STEP_GET_FILE_TYPE:
        return fx_sdk_z63_tone(&vcl.client, api, vcl.tone_binding,
                               FX_Z63_TONE_GET, FX_Z63_TONE_KEY_FILE_TYPE,
                               0u);
    case VCL_STEP_GET_TONE:
        return fx_sdk_z63_tone(&vcl.client, api, vcl.tone_binding,
                               FX_Z63_TONE_GET, vcl.tone_key, 0u);
    case VCL_STEP_GET_VA:
        return fx_sdk_z63_tone(&vcl.client, api, vcl.tone_binding,
                               FX_Z63_TONE_GET, FX_Z63_TONE_KEY_VIEW_ASSIST,
                               0u);
    case VCL_STEP_CFG_OPEN:
        return fx_sdk_z63_file_open(&vcl.client, api, vcl.file_binding,
                                    "LUT.CFG");
    case VCL_STEP_CFG_READ:
    case VCL_STEP_LUT_READ:
        return submit_file_call(api, FX_FILE_READ);
    case VCL_STEP_CFG_CLOSE:
    case VCL_STEP_LUT_CLOSE:
    case VCL_STEP_CLEAN_FILE:
        return submit_file_call(api, FX_FILE_CLOSE);
    case VCL_STEP_LUT_OPEN:
        return fx_sdk_z63_file_open(&vcl.client, api, vcl.file_binding,
                                    (const char *)vcl.file_name);
    case VCL_STEP_SET_TONE:
    case VCL_STEP_CLEAN_TONE:
        return fx_sdk_z63_tone(&vcl.client, api, vcl.tone_binding,
                               FX_Z63_TONE_SET, vcl.tone_key,
                               step == VCL_STEP_SET_TONE ?
                                   vcl.expected_tone : VCL_LOG_TONE_NLOG);
    case VCL_STEP_APPLY_CURVE:
        return fx_sdk_z63_log_curve_custom(&vcl.client, api,
                                           vcl.log_binding,
                                           vcl.requested_type, vcl.curve);
    case VCL_STEP_VA_SYNC:
        return fx_sdk_z63_view_assist_sync(&vcl.client, api,
                                           vcl.va_binding,
                                           vcl.requested_type);
    case VCL_STEP_CLEAN_CURVE:
        return fx_sdk_z63_log_curve_restore(&vcl.client, api,
                                            vcl.log_binding, VCL_LOG_NLOG);
    case VCL_STEP_CLEAN_VA_RESTORE:
        return fx_sdk_z63_view_assist_restore(&vcl.client, api,
                                               vcl.va_binding);
    case VCL_STEP_CLEAN_VA_INVALIDATE:
        return fx_sdk_z63_view_assist_invalidate(&vcl.client, api,
                                                  vcl.va_binding);
    default:
        return FX_STATE;
    }
}

static int cleanup_should_retry(FxResult result)
{
    if (result == FX_OK || result == FX_STATE)
        return 0;
    if (vcl.cleanup_retry < 3u) {
        ++vcl.cleanup_retry;
        return 1;
    }
    vcl.cleanup_retry = 0u;
    return 0;
}

static void finish_apply(void)
{
    vcl.applied_type = vcl.requested_type;
    vcl.cycle_requested = 0u;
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

static int accept_log_choice(uint32_t wanted)
{
    if (wanted >= VCL_LOG_COUNT)
        wanted = VCL_LOG_NLOG;
    uint32_t wanted_armed = wanted == VCL_LOG_NLOG ? 0u : 1u;
    int same = wanted == vcl.requested_type &&
        wanted_armed == vcl.armed && !vcl.cleaning &&
        !vcl.cleanup_needed &&
        (vcl.cycle_requested ||
         (wanted_armed && vcl.applied_type == wanted) ||
         (!wanted_armed && vcl.step == VCL_STEP_IDLE));
    if (same)
        return 0;
    vcl.cycle_requested = 1u;
    vcl.requested_type = wanted;
    vcl.armed = wanted_armed;
    if (vcl.armed) {
        vcl.lut_ready = 0u;
        vcl.cfg_valid = 0u;
        vcl.lut_failed = 0u;
        vcl_lut3d_clear(&vcl.lut);
    }
    if (!vcl.armed)
        request_cleanup(1);
    return 1;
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

static void handle_menu_reply(const FxServiceModule *api,
                              FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    uint32_t phase = vcl.menu_phase;
    switch (phase) {
    case VCL_MENU_GATE_OPEN:
        if (menu_open_ok(reply)) {
            vcl.gate_binding = reply->value[0];
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_LOOKUP: {
        uint32_t code = 0u;
        if (fx_sdk_z63_gate_take_lookup(reply, &code) == FX_OK &&
            code == VCL_FEATURE_CODE) {
            vcl.gate_code = code;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    }
    case VCL_MENU_GET:
        if (result == FX_OK && reply->value[0] <= 1u) {
            vcl.legacy_gate_on = (uint32_t)reply->value[0];
            vcl.gate_value_ready = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_DETECT: {
        if (result == FX_BUSY || result == FX_INTERRUPTED) {
            menu_retry(api, VCL_MENU_RETRY_MS);
            break;
        }
        uint32_t detected = VCL_LOG_NLOG;
        if (result == FX_OK && reply->value[0] < VCL_LOG_COUNT)
            detected = (uint32_t)reply->value[0];
        vcl.menu_value = vcl.legacy_gate_on ? detected : VCL_LOG_NLOG;
        vcl.menu_detect_done = 1u;
        if (vcl.legacy_gate_on && detected != VCL_LOG_NLOG) {
            vcl.requested_type = detected;
            vcl.armed = 1u;
            vcl.applied_type = detected;
        }
        vcl.menu_phase = VCL_MENU_IDLE;
        vcl.step = VCL_STEP_IDLE;
        break;
    }
    case VCL_MENU_OPEN:
        if (menu_open_ok(reply)) {
            vcl.menu_binding = reply->value[0];
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    case VCL_MENU_REGISTER: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &handle) == FX_OK) {
            vcl.menu_handle = handle;
            vcl.menu_registered = 1u;
            vcl.menu_setup_done = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            menu_retry(api, VCL_MENU_RETRY_MS);
        }
        break;
    }
    case VCL_MENU_EVENT: {
        FxZ63Menu2Event event;
        FxResult taken = fx_sdk_z63_menu2_take_event(reply, &event);
        if (taken == FX_EMPTY) {
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
            break;
        }
        if (taken == FX_OK && event.handle == vcl.menu_handle &&
            event.event == FX_Z63_MENU2_CONTROL_CHOICE &&
            event.value < VCL_LOG_COUNT) {
            vcl.pending_choice = event.value;
            uint32_t on = event.value == VCL_LOG_NLOG ? 0u : 1u;
            if (fx_sdk_z63_gate_set(&vcl.client, api, vcl.gate_binding,
                                    VCL_FEATURE_CODE, on) == FX_OK) {
                vcl.menu_phase = VCL_MENU_SET_GATE;
                vcl.step = VCL_STEP_MENU_WAIT;
            } else {
                menu_retry(api, VCL_MENU_RETRY_MS);
            }
        } else if (taken == FX_STALE || taken == FX_CAPABILITY) {
            vcl.menu_registered = 0u;
            vcl.menu_setup_done = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        } else {
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    }
    case VCL_MENU_SET_GATE:
        if (result == FX_OK) {
            vcl.legacy_gate_on =
                vcl.pending_choice == VCL_LOG_NLOG ? 0u : 1u;
            vcl.menu_value = vcl.pending_choice;
            (void)accept_log_choice(vcl.pending_choice);
            vcl.menu_update_pending = 1u;
            vcl.menu_persist_pending = 1u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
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
        } else {
            vcl.menu_update_pending = 1u;
            menu_retry(api, 500u);
        }
        break;
    case VCL_MENU_PERSIST:
        if (result == FX_BUSY || result == FX_INTERRUPTED) {
            vcl.menu_persist_pending = 1u;
            menu_retry(api, 500u);
        } else {
            vcl.menu_persist_pending = 0u;
            vcl.menu_phase = VCL_MENU_IDLE;
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    case VCL_MENU_RESYNC:
        if (result == FX_OK && reply->value[0] <= 1u)
            vcl.legacy_gate_on = (uint32_t)reply->value[0];
        vcl.menu_value =
            vcl.legacy_gate_on && vcl.requested_type < VCL_LOG_COUNT
                ? vcl.requested_type
                : VCL_LOG_NLOG;
        vcl.menu_update_pending = 1u;
        vcl.menu_persist_pending = 0u;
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
    if (!vcl.menu_detect_done) {
        if (fx_sdk_z63_log_curve_detect(&vcl.client, api,
                                        vcl.log_binding) == FX_OK) {
            vcl.menu_phase = VCL_MENU_DETECT;
            vcl.step = VCL_STEP_MENU_WAIT;
        } else {
            vcl.menu_retry_at = api->time_ms + VCL_MENU_RETRY_MS;
        }
        return;
    }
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
    if (!vcl.menu_registered) {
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
    vcl.menu_setup_done = 1u;
    if (vcl.menu_update_pending) {
        if (!submit_menu_update(api))
            vcl.menu_retry_at = api->time_ms + 500u;
        return;
    }
    if (vcl.menu_persist_pending) {
        if (!submit_menu_persist(api))
            vcl.menu_retry_at = api->time_ms + 500u;
        return;
    }
    if (fx_sdk_z63_menu2_event(&vcl.client, api, vcl.menu_binding,
                               vcl.menu_handle) == FX_OK) {
        vcl.menu_phase = VCL_MENU_EVENT;
        vcl.step = VCL_STEP_MENU_WAIT;
    } else {
        vcl.menu_retry_at = api->time_ms + 500u;
    }
}

static void handle_reply(const FxServiceModule *api, FxServiceReply *reply)
{
    FxResult result = (FxResult)reply->result;
    if (vcl.step == VCL_STEP_MENU_WAIT) {
        handle_menu_reply(api, reply);
        return;
    }
    switch (vcl.step) {
    case VCL_STEP_OPEN_LOG:
        if (result == FX_OK && reply->value[0]) {
            vcl.log_binding = reply->value[0];
            vcl.step = VCL_STEP_OPEN_VA;
        }
        break;
    case VCL_STEP_OPEN_VA:
        if (result == FX_OK && reply->value[0]) {
            vcl.va_binding = reply->value[0];
            vcl.step = VCL_STEP_OPEN_TONE;
        }
        break;
    case VCL_STEP_OPEN_TONE:
        if (result == FX_OK && reply->value[0]) {
            vcl.tone_binding = reply->value[0];
            vcl.step = VCL_STEP_OPEN_FILE;
        }
        break;
    case VCL_STEP_OPEN_FILE:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_binding = reply->value[0];
            vcl.ready = 1u;
            vcl.step = VCL_STEP_IDLE;
        }
        break;
    case VCL_STEP_GET_FILE_TYPE:
        if (result != FX_OK || reply->bytes != 4u) {
            request_cleanup(0);
            vcl.force_restore = 1u;
            break;
        }
        vcl.file_type = read_le32(reply->data);
        vcl.tone_key = vcl_log_tone_key(vcl.file_type);
        if (!vcl.tone_key) {
            request_cleanup(0);
            vcl.force_restore = 1u;
            break;
        }
        vcl.step = VCL_STEP_GET_TONE;
        break;
    case VCL_STEP_GET_TONE:
        if (result != FX_OK || reply->bytes != 4u) {
            request_cleanup(0);
            vcl.force_restore = 1u;
            break;
        }
        vcl.tone = read_le32(reply->data);
        vcl.step = VCL_STEP_GET_VA;
        break;
    case VCL_STEP_GET_VA:
        if (result == FX_OK && reply->bytes == 4u) {
            vcl.va_mode = read_le32(reply->data);
            vcl.va_read_ok = 1u;
        } else {
            vcl.va_mode = VCL_VA_OFF;
            vcl.va_read_ok = 0u;
        }
        vcl.step = vcl.armed && vcl.requested_type != VCL_LOG_NLOG ?
            VCL_STEP_CFG_OPEN : VCL_STEP_COMPILE;
        break;
    case VCL_STEP_CFG_OPEN:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_handle = reply->value[0];
            vcl.file_kind = VCL_FILE_CFG;
            vcl.step = VCL_STEP_CFG_READ;
        } else {
            vcl.cfg_valid = 0u;
            vcl.step = VCL_STEP_COMPILE;
        }
        break;
    case VCL_STEP_CFG_READ:
        if (result == FX_OK && reply->bytes == VCL_CFG_BYTES) {
            copy_bytes(vcl.cfg, reply->data, VCL_CFG_BYTES);
            vcl.cfg_valid =
                text_equal((const char *)vcl.cfg, VCL_CFG_MAGIC) &&
                vcl.cfg[6] == 0u && vcl.cfg[7] == 0u ? 1u : 0u;
        } else {
            vcl.cfg_valid = 0u;
        }
        vcl.step = vcl.file_handle ? VCL_STEP_CFG_CLOSE : VCL_STEP_COMPILE;
        break;
    case VCL_STEP_CFG_CLOSE:
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        {
            char name[VCL_CFG_NAME_MAX];
            if (cfg_name_for_type(name) && build_lut_path(name)) {
                vcl.lut_failed = 0u;
                vcl.step = VCL_STEP_LUT_OPEN;
            } else {
                vcl.step = VCL_STEP_COMPILE;
            }
        }
        break;
    case VCL_STEP_LUT_OPEN:
        if (result == FX_OK && reply->value[0]) {
            vcl.file_handle = reply->value[0];
            vcl.file_kind = VCL_FILE_LUT;
            vcl.lut_failed = 0u;
            vcl_lut3d_parse_begin(&vcl.parser, &vcl.lut);
            vcl.step = VCL_STEP_LUT_READ;
        } else {
            vcl.lut_ready = 0u;
            vcl.step = VCL_STEP_COMPILE;
        }
        break;
    case VCL_STEP_LUT_READ:
        if (result == FX_OK && reply->bytes == 0u) {
            vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                         VCL_STEP_COMPILE;
        } else if (result == FX_OK && reply->bytes <= VCL_LUT_READ_CHUNK) {
            if (vcl_lut3d_parse_feed(&vcl.parser, reply->data,
                                     reply->bytes) == 0) {
                vcl.step = VCL_STEP_LUT_READ;
            } else {
                vcl.lut_failed = 1u;
                vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                             VCL_STEP_COMPILE;
            }
        } else {
            vcl.lut_failed = 1u;
            vcl.step = vcl.file_handle ? VCL_STEP_LUT_CLOSE :
                                         VCL_STEP_COMPILE;
        }
        break;
    case VCL_STEP_LUT_CLOSE:
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        vcl.lut_ready = 0u;
        if (!vcl.lut_failed) {
            uint32_t size = 0u;
            if (vcl_lut3d_parse_finish(&vcl.parser, &size) == 0 &&
                size != 0u) {
                vcl.lut_ready = 1u;
            } else {
                vcl_lut3d_clear(&vcl.lut);
            }
        }
        vcl.step = VCL_STEP_COMPILE;
        break;
    case VCL_STEP_SET_TONE:
        if (result == FX_OK) {
            vcl.tone = vcl.expected_tone;
            vcl.dirty_tone = 1u;
            vcl.step = VCL_STEP_APPLY_CURVE;
        } else {
            vcl.tone_attempted = 1u;
            request_cleanup(0);
            vcl.force_restore = 1u;
        }
        break;
    case VCL_STEP_APPLY_CURVE:
        vcl.curve_attempted = 1u;
        if (result == FX_OK) {
            vcl.dirty_curve = 1u;
            if (vcl.va_active) {
                vcl.step = VCL_STEP_VA_SYNC;
            } else {
                finish_apply();
            }
        } else {
            vcl.dirty_curve = 1u;
            request_cleanup(0);
            vcl.force_restore = 1u;
        }
        break;
    case VCL_STEP_VA_SYNC:
        vcl.va_attempted = 1u;
        if (result == FX_OK) {
            vcl.dirty_va = 1u;
            vcl.va_query_role = 0u;
            vcl.step = VCL_STEP_VA_QUERY;
        } else {
            vcl.dirty_va = 1u;
            request_cleanup(0);
            vcl.force_restore = 1u;
        }
        break;
    case VCL_STEP_VA_QUERY:
        vcl.step = VCL_STEP_VA_QUERY;
        break;
    case VCL_STEP_CLEAN_FILE:
        vcl.file_handle = 0u;
        vcl.file_kind = VCL_FILE_NONE;
        vcl.step = VCL_STEP_CLEAN_CURVE;
        break;
    case VCL_STEP_CLEAN_CURVE:
        if (!vcl.dirty_curve && !vcl.curve_attempted &&
            !vcl.force_restore) {
            vcl.step = VCL_STEP_CLEAN_VA_RESTORE;
            break;
        }
        if (cleanup_should_retry(result))
            break;
        vcl.dirty_curve = 0u;
        vcl.curve_attempted = 0u;
        vcl.step = VCL_STEP_CLEAN_VA_RESTORE;
        break;
    case VCL_STEP_CLEAN_VA_RESTORE:
        if (!vcl.dirty_va && !vcl.va_attempted && !vcl.force_restore) {
            vcl.step = VCL_STEP_CLEAN_VA_INVALIDATE;
            break;
        }
        if (cleanup_should_retry(result))
            break;
        vcl.dirty_va = 0u;
        vcl.va_attempted = 0u;
        vcl.step = VCL_STEP_CLEAN_VA_INVALIDATE;
        break;
    case VCL_STEP_CLEAN_VA_INVALIDATE:
        if (cleanup_should_retry(result))
            break;
        vcl.step = VCL_STEP_CLEAN_TONE;
        break;
    case VCL_STEP_CLEAN_TONE:
        if (!vcl.dirty_tone && !vcl.tone_attempted && !vcl.force_restore) {
            vcl.step = VCL_STEP_CLEAN_DONE;
            break;
        }
        if (cleanup_should_retry(result))
            break;
        vcl.dirty_tone = 0u;
        vcl.tone_attempted = 0u;
        vcl.step = VCL_STEP_CLEAN_DONE;
        break;
    default:
        break;
    }
}

static int needs_tone_restore(void)
{
    return vcl.dirty_tone || vcl.tone_attempted || vcl.force_restore;
}

static int submit_cleanup_requests(const FxServiceModule *api)
{
    for (uint32_t guard = 0u; guard < 8u; ++guard) {
        switch (vcl.step) {
        case VCL_STEP_CLEAN_FILE:
            if (!vcl.file_handle) {
                vcl.step = VCL_STEP_CLEAN_CURVE;
                continue;
            }
            return submit_step(api, vcl.step) == FX_OK;
        case VCL_STEP_CLEAN_CURVE:
            if (!vcl.dirty_curve && !vcl.curve_attempted &&
                !vcl.force_restore) {
                vcl.step = VCL_STEP_CLEAN_VA_RESTORE;
                continue;
            }
            vcl.cleanup_retry = 0u;
            return submit_step(api, vcl.step) == FX_OK;
        case VCL_STEP_CLEAN_VA_RESTORE:
            if (!vcl.dirty_va && !vcl.va_attempted && !vcl.force_restore) {
                vcl.step = VCL_STEP_CLEAN_VA_INVALIDATE;
                continue;
            }
            vcl.cleanup_retry = 0u;
            return submit_step(api, vcl.step) == FX_OK;
        case VCL_STEP_CLEAN_VA_INVALIDATE:
            vcl.cache_invalid = vcl_va_cache_invalidate_value();
            if (vcl_va_table_cache_valid(vcl.cache_invalid, 0u) ||
                vcl_va_table_cache_valid(vcl.cache_invalid, 1u)) {
                vcl.step = VCL_STEP_CLEAN_TONE;
                continue;
            }
            vcl.cleanup_retry = 0u;
            return submit_step(api, vcl.step) == FX_OK;
        case VCL_STEP_CLEAN_TONE: {
            if (!needs_tone_restore()) {
                vcl.step = VCL_STEP_CLEAN_DONE;
                continue;
            }
            uint32_t key = vcl_log_tone_key(vcl.file_type);
            uint32_t expected = vcl_log_expected_tone(vcl.file_type,
                                                       VCL_LOG_NLOG);
            if (!key || expected == UINT32_MAX) {
                vcl.step = VCL_STEP_CLEAN_DONE;
                continue;
            }
            vcl.tone_key = key;
            vcl.cleanup_retry = 0u;
            return submit_step(api, vcl.step) == FX_OK;
        }
        default:
            return 0;
        }
    }
    return 0;
}

static int run_cleanup(const FxServiceModule *api)
{
    if (vcl.step == VCL_STEP_CLEAN_DONE) {
        vcl.dirty_tone = 0u;
        vcl.dirty_curve = 0u;
        vcl.dirty_va = 0u;
        vcl.tone_attempted = 0u;
        vcl.curve_attempted = 0u;
        vcl.va_attempted = 0u;
        vcl.force_restore = 0u;
        vcl.cleaning = 0u;
        vcl.applied_type = VCL_LOG_NLOG;
        vcl.lut_ready = 0u;
        vcl.cfg_valid = 0u;
        vcl_lut3d_clear(&vcl.lut);
        if (vcl.stopping) {
            vcl.stopped = 1u;
            vcl.step = VCL_STEP_STOPPED;
            vcl.cycle_requested = 0u;
            return 0;
        }
        if (vcl.armed && vcl.cycle_requested) {
            vcl.step = vcl.ready ? VCL_STEP_GET_FILE_TYPE :
                                   VCL_STEP_OPEN_LOG;
        } else {
            vcl.cycle_requested = 0u;
            vcl.step = vcl.ready ? VCL_STEP_IDLE : VCL_STEP_OPEN_LOG;
        }
        return 0;
    }
    return submit_cleanup_requests(api);
}

static int run_setup(const FxServiceModule *api)
{
    if (vcl.step == VCL_STEP_IDLE)
        vcl.step = VCL_STEP_OPEN_LOG;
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
            if (!compile_curve_plan()) {
                request_cleanup(0);
                vcl.force_restore = 1u;
                return 0;
            }
            vcl.step = vcl.tone == vcl.expected_tone ?
                VCL_STEP_APPLY_CURVE : VCL_STEP_SET_TONE;
            continue;
        case VCL_STEP_VA_QUERY:
            if (submit_va_query(api)) {
                vcl.dirty_va = 1u;
                return 1;
            }
            finish_apply();
            return 0;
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

    if (api->event == FX_EVENT_STOP) {
        vcl.stopping = 1u;
        vcl.armed = 0u;
        vcl.cleanup_needed = 1u;
    } else if (api->event == FX_EVENT_ACTION) {
        uint32_t wanted = api->event_value < VCL_LOG_COUNT ?
            api->event_value : VCL_LOG_NLOG;
        (void)accept_log_choice(wanted);
    }
    if (vcl.stopped)
        return 0;

    if (vcl.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&vcl.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            vcl.client.pending = 0u;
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
        return 0;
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
    if (!vcl.ready) {
        (void)run_setup(api);
        return 0;
    }
    if (!vcl.client.pending &&
        (vcl.menu_update_pending || vcl.menu_persist_pending)) {
        run_menu_tail(api);
        return 0;
    }
    if (vcl.client.pending)
        return 0;
    if (vcl.armed && vcl.cycle_requested) {
        (void)run_apply(api);
        return 0;
    }
    run_menu_tail(api);
    return 0;
}
