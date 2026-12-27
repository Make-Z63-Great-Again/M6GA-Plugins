#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset aligned with M6GA-Fenestra
 * v0.4.0-alpha.3 (src/platform/z63_c201/z63_ext_abi.h) and
 * camera.photo.pixel_shift v2 (dev-all-features-20261224). */

#include <stdint.h>
#include "fenestra_sdk.h"

/* --- z63.menu v1/v2 --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
enum {
    FX_Z63_MENU_REGISTER = 0u,
    FX_Z63_MENU_SHOW = 1u,
    FX_Z63_MENU_UNREGISTER = 2u,
    FX_Z63_MENU_DISPATCH = 3u
};

#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
#define FX_Z63_MENU2_LIST_MAX 65u
#define FX_Z63_MENU2_LIST_LABEL_UTF16 24u
#define FX_Z63_MENU2_LIST_CHUNK 12u
#define FX_Z63_MENU2_LIST_NO_SELECTION UINT32_MAX
#define FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG 0x80000000u
#define FX_Z63_MENU_PLACE_NATIVE_PAGE(group, page_id) \
    (FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG | (((uint32_t)(group) & 0xffu) << 16) | ((uint32_t)(page_id) & 0xffffu))

enum {
    FX_Z63_MENU_PLACE_CAT_PHOTO = 1u,
    FX_Z63_MENU_PLACE_CAT_VIDEO,
    FX_Z63_MENU_PLACE_CAT_FOCUS,
    FX_Z63_MENU_PLACE_CAT_SYSTEM,
    FX_Z63_MENU_PLACE_OWN_PAGE,
    FX_Z63_MENU_PLACE_NATIVE_SETUP,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,
    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
    FX_Z63_MENU_PLACE_RETIRED_12,
    FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,
    FX_Z63_MENU_PLACE_NATIVE_AF_ROW,
    FX_Z63_MENU_PLACE_CAT_ASSIST,
    FX_Z63_MENU_PLACE_CAT_DEBUG,
    FX_Z63_MENU_PLACE_COUNT
};
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,
    FX_Z63_MENU2_CONTROL_CHOICE,
    FX_Z63_MENU2_CONTROL_ACTION,
    FX_Z63_MENU2_CONTROL_STATUS,
    FX_Z63_MENU2_CONTROL_SUBPAGE,
    FX_Z63_MENU2_CONTROL_RADIO,
    FX_Z63_MENU2_CONTROL_LIST
};
enum {
    FX_Z63_MENU2_REGISTER = 0u,
    FX_Z63_MENU2_UPDATE = 1u,
    FX_Z63_MENU2_UNREGISTER = 2u,
    FX_Z63_MENU2_PLACE_INFO = 3u,
    FX_Z63_MENU2_EVENT = 4u,
    FX_Z63_MENU2_LIST_SET = 5u,
    FX_Z63_MENU2_LIST_CLEAR = 6u
};
typedef struct {
    uint32_t handle, total, offset, count, selected, reserved;
    uint16_t labels[FX_Z63_MENU2_LIST_CHUNK][FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListChunk;
typedef struct {
    uint32_t size, version;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t place, control;
    int32_t order;
    uint16_t title_zh[FX_Z63_MENU2_TEXT_UTF16], title_en[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help_zh[FX_Z63_MENU2_HELP_UTF16], help_en[FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint32_t option_count, value, visible, enabled, reserved;
} FxZ63Menu2Row;
typedef struct {
    uint32_t handle, value, visible, enabled, reserved;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} FxZ63Menu2Update;
typedef struct { uint32_t handle, event, value, reserved; } FxZ63Menu2Event;
_Static_assert(sizeof(FxZ63Menu2Row) == 488u, "Z63 menu2 row ABI");
_Static_assert(sizeof(FxZ63Menu2Update) == 148u, "Z63 menu2 update ABI");
_Static_assert(sizeof(FxZ63Menu2Event) == 16u, "Z63 menu2 event ABI");
_Static_assert(sizeof(FxZ63Menu2ListChunk) == 600u, "Z63 menu2 list chunk ABI");
_Static_assert(sizeof(FxZ63Menu2Row) <= FX_SERVICE_BYTES, "Z63 menu2 row fits one exchange");
_Static_assert(sizeof(FxZ63Menu2ListChunk) <= FX_SERVICE_BYTES, "Z63 menu2 list chunk fits one exchange");

static inline FxResult fx_sdk_z63_menu2(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t op, const void *data, uint32_t bytes) {
    if (op > FX_Z63_MENU2_LIST_CLEAR) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_MENU2_VERSION * 256u + op, 0u, data, bytes);
}
static inline FxResult fx_sdk_z63_menu2_register(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63Menu2Row *row) {
    if (!row || row->size != (uint32_t)sizeof(*row) || row->version != FX_Z63_MENU2_VERSION)
        return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_REGISTER, row, (uint32_t)sizeof(*row));
}
static inline FxResult fx_sdk_z63_menu2_unregister(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    const uint32_t request[2] = {handle, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_UNREGISTER, request, sizeof(request));
}
static inline FxResult fx_sdk_z63_menu2_update(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63Menu2Update *change) {
    if (!change || change->reserved) return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_UPDATE, change, (uint32_t)sizeof(*change));
}
static inline FxResult fx_sdk_z63_menu2_event(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    const uint32_t request[2] = {handle, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_EVENT, request, sizeof(request));
}
static inline FxResult fx_sdk_z63_menu2_take_register(FxServiceReply *reply, uint32_t *handle) {
    if (!reply || !handle) return FX_ARGUMENT;
    *handle = 0u;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (!reply->value[0]) return FX_INTEGRITY;
    *handle = (uint32_t)reply->value[0];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_menu2_take_event(FxServiceReply *reply, FxZ63Menu2Event *out) {
    if (!reply || !out) return FX_ARGUMENT;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof(*out)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = reply->data[i];
    return FX_OK;
}

/* --- z63.gate v1 --- */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
enum {
    FX_Z63_GATE_GET = 0u,
    FX_Z63_GATE_SET = 1u,
    FX_Z63_GATE_PERSIST = 2u,
    FX_Z63_GATE_RESTORE_FACTORY = 3u,
    FX_Z63_GATE_EVENT_POLL = 4u,
    FX_Z63_GATE_LOOKUP = 16u
};
#define FX_Z63_GATE_EVENT_SETTING 1u
typedef struct { uint32_t id_code, value; } FxZ63GateRequest;
typedef struct { uint32_t sequence, kind, key, value; } FxZ63GateEvent;
_Static_assert(sizeof(FxZ63GateRequest) == 8u, "Z63 gate request ABI");
_Static_assert(sizeof(FxZ63GateEvent) == 16u, "Z63 gate event ABI");

static inline FxResult fx_sdk_z63_gate_get(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id_code) {
    const FxZ63GateRequest request = {id_code, 0u};
    if (!id_code) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_GET, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_set(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id_code, uint32_t on) {
    const FxZ63GateRequest request = {id_code, on};
    if (!id_code || on > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_SET, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_lookup(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const char *id) {
    char request[FX_Z63_MENU2_ID_BYTES];
    if (!id || !id[0]) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < sizeof(request); ++i) request[i] = 0;
    for (uint32_t i = 0u; i < sizeof(request); ++i) {
        request[i] = id[i];
        if (!id[i]) break;
        if (i == sizeof(request) - 1u) return FX_ARGUMENT;
    }
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_LOOKUP, 0u,
                           request, sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_take_lookup(FxServiceReply *reply, uint32_t *id_code) {
    if (!reply || !id_code) return FX_ARGUMENT;
    *id_code = 0u;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    *id_code = (uint32_t)reply->value[0];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_gate_persist(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_PERSIST, 0u, 0, 0u);
}

/* --- camera.photo.pixel_shift v2 (dev-all-features-20261224) --- */
#define FX_Z63_PIXEL_SHIFT_BINDING "camera.photo.pixel_shift"
#define FX_Z63_PIXEL_SHIFT_VERSION 2u
#define FX_Z63_PIXEL_SHIFT_MAX_FRAMES 32u
#define FX_Z63_PIXEL_SHIFT_PATH_BYTES 128u
#define FX_Z63_PIXEL_SHIFT_STEP_PIXELS 4096u
enum {
    FX_Z63_PIXEL_SHIFT_STATUS = 0u,
    FX_Z63_PIXEL_SHIFT_SCAN_BEGIN = 1u,
    FX_Z63_PIXEL_SHIFT_SCAN_NEXT = 2u,
    FX_Z63_PIXEL_SHIFT_SCAN_END = 3u,
    FX_Z63_PIXEL_SHIFT_SELECT = 4u,
    FX_Z63_PIXEL_SHIFT_RUN = 5u,
    FX_Z63_PIXEL_SHIFT_STEP = 6u,
    FX_Z63_PIXEL_SHIFT_CANCEL = 7u,
    /* Optional v2 operation. Only selected indices from the current scan. */
    FX_Z63_PIXEL_SHIFT_READ = 8u
};
enum {
    FX_Z63_PIXEL_SHIFT_IDLE = 0u,
    FX_Z63_PIXEL_SHIFT_RUNNING = 1u,
    FX_Z63_PIXEL_SHIFT_DONE = 2u,
    FX_Z63_PIXEL_SHIFT_FAILED = 3u,
    FX_Z63_PIXEL_SHIFT_CANCELLED = 4u
};
typedef struct {
    uint32_t busy, merge_state, last_result, progress_staged, progress_total;
    uint32_t completion_sequence, runner_present, scan_active, reserved;
} FxZ63PixelShiftStatus;
typedef struct { uint32_t preferred_raw, reserved; } FxZ63PixelShiftScanBegin;
typedef struct { uint32_t max_entries, reserved; } FxZ63PixelShiftScanNext;
typedef struct {
    uint32_t bytes_low, bytes_high, has_entry, done, index, count, reserved0, reserved1;
    char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
} FxZ63PixelShiftScanEntry;
typedef struct {
    uint32_t count, reserved;
    uint32_t scan_index[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
} FxZ63PixelShiftSelection;
typedef struct { uint32_t scan_index, offset, bytes, reserved; } FxZ63PixelShiftRead;

/* Optional block I/O on the existing v2 binding. Work addresses must name
 * writable image ranges, never the module stack. The codec lives in EL0. */
#define FX_Z63_PIXEL_SHIFT_IO UINT32_C(0x50585331)
#define FX_Z63_PIXEL_SHIFT_WINDOW 65536u
#define FX_Z63_PIXEL_SHIFT_HISTORY (176u * 1024u)
enum {
    FX_Z63_PIXEL_SHIFT_SLICE = 9u,
    FX_Z63_PIXEL_SHIFT_STAGE = 10u,
    FX_Z63_PIXEL_SHIFT_COMMIT = 11u,
    FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE = 12u
};
typedef struct {
    uint32_t count, number, history_bytes, output_bytes;
} FxZ63PixelShiftRun;
typedef struct {
    uint64_t history, input;
    uint32_t scan_index, offset, bytes, reserved;
} FxZ63PixelShiftSlice;
typedef struct {
    uint64_t address;
    uint32_t offset, bytes;
} FxZ63PixelShiftStage;
_Static_assert(sizeof(FxZ63PixelShiftRun) == 16u, "pixel run ABI");
_Static_assert(sizeof(FxZ63PixelShiftSlice) == 32u, "pixel slice ABI");
_Static_assert(sizeof(FxZ63PixelShiftStage) == 16u, "pixel stage ABI");

_Static_assert(sizeof(FxZ63PixelShiftRead) == 16u, "Z63 pixel shift read ABI");
_Static_assert(sizeof(FxZ63PixelShiftStatus) == 36u, "Z63 pixel shift status ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanBegin) == 8u, "Z63 pixel shift scan begin ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanNext) == 8u, "Z63 pixel shift scan next ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanEntry) == 160u, "Z63 pixel shift scan entry ABI");
_Static_assert(sizeof(FxZ63PixelShiftSelection) == 136u, "Z63 pixel shift selection ABI");

static inline FxResult fx_sdk_z63_pixel_shift_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_begin(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_next(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t max_entries) {
    const FxZ63PixelShiftScanNext request = {max_entries, 0u};
    if (!max_entries || max_entries > 32u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_SCAN_NEXT, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_end(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_SCAN_END, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_select(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding,
    const FxZ63PixelShiftSelection *request) {
    if (!request || request->reserved ||
        request->count > FX_Z63_PIXEL_SHIFT_MAX_FRAMES) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_SELECT, 0u,
                           request, sizeof(*request));
}
static inline FxResult fx_sdk_z63_pixel_shift_run(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_RUN, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_step(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_STEP, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_cancel(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_CANCEL, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_read(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t index,
    uint32_t offset, uint32_t bytes) {
    FxZ63PixelShiftRead request = {index, offset, bytes, 0u};
    if (!bytes || bytes > FX_SERVICE_BYTES) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PIXEL_SHIFT_READ, 0u,
                           &request, sizeof(request));
}

#endif
