#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset for raw_precapture.
 * z63.gate v1 / z63.menu v1-v2 align with M6GA-Fenestra v0.4.0-alpha.3
 * (z63_ext_abi.h); z63.raw.precapture v1 matches origin/thin-all-20261223. */

#include <stdint.h>
#include "fenestra_sdk.h"

/* --- z63.gate v1 --- */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
#define FX_Z63_RAW_PRECAPTURE_GATE_CODE 39u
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

/* --- z63.menu v1/v2 --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u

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
#define FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG 0x80000000u
#define FX_Z63_MENU_PLACE_NATIVE_PAGE(group, page_id) \
    (FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG | (((uint32_t)(group) & 0xFFu) << 16) | ((uint32_t)(page_id) & 0xFFFFu))
#define FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(place) \
    (((uint32_t)(place) & 0xFF000000u) == FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG)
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
    if (reply->bytes || !reply->value[0] || reply->value[0] > UINT32_MAX) return FX_INTEGRITY;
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
    /* This plugin only looks up raw_precapture. Reject legacy aliases before narrowing. */
    if (reply->bytes || reply->value[0] != FX_Z63_RAW_PRECAPTURE_GATE_CODE) return FX_INTEGRITY;
    *id_code = (uint32_t)reply->value[0];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_gate_persist(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_PERSIST, 0u, 0, 0u);
}

/* --- z63.raw.precapture v1 (origin/thin-all-20261223) --- */
#define FX_Z63_RAW_PRECAPTURE_BINDING "z63.raw.precapture"
#define FX_Z63_RAW_PRECAPTURE_VERSION 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG 0u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_JPEG 3u
enum {
    FX_Z63_RAW_PRECAPTURE_STATUS = 0u,
    FX_Z63_RAW_PRECAPTURE_SNAPSHOT = 1u,
    FX_Z63_RAW_PRECAPTURE_CONFIGURE = 2u
};
typedef struct {
    uint32_t control_on, hdr_mode, raw_lossless, release;
    uint32_t quality, compression, jpeg_tier, star;
} FxZ63RawPrecaptureInputs;
_Static_assert(sizeof(FxZ63RawPrecaptureInputs) == 32u, "Z63 RAW pre-capture inputs ABI");
typedef struct {
    uint32_t valid, control_on, hdr_mode, raw_lossless, release;
    uint32_t quality, compression, jpeg_tier, star;
    uint32_t hsfc_result, combo_enabled, display_valid, display_quality;
    uint32_t selected, selected_mode, status_hsfc, status_frame_mode, reserved;
} FxZ63RawPrecapturePlan;
_Static_assert(sizeof(FxZ63RawPrecapturePlan) == 72u, "Z63 RAW pre-capture plan ABI");
typedef struct {
    uint32_t allowed, release, quality, compression, frame_mode, hsfc;
    uint32_t ring_used, ring_rejected, admitted, kept, published, refused, last_refused;
} FxZ63RawPrecaptureStatus;
_Static_assert(sizeof(FxZ63RawPrecaptureStatus) == 52u, "Z63 RAW pre-capture status ABI");

static inline FxResult fx_sdk_z63_raw_precapture_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_RAW_PRECAPTURE_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_raw_precapture_snapshot(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_raw_precapture_configure(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63RawPrecapturePlan *plan) {
    if (!plan) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_RAW_PRECAPTURE_CONFIGURE, 0u,
                           plan, sizeof(*plan));
}

#endif
