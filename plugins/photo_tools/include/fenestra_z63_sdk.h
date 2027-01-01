#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset aligned with M6GA-Fenestra
 * v0.4.0-alpha.3 (src/platform/z63_c201/z63_ext_abi.h) and
 * camera.photo.tools v2 (dev-all-features-20261224). */

#include <stddef.h>
#include <stdint.h>
#include "fenestra_sdk.h"

/* --- camera.card.config v1 --- */
#define FX_Z63_CARD_CONFIG_BINDING "camera.card.config"
#define FX_Z63_CARD_CONFIG_VERSION 1u
#define FX_Z63_CARD_CONFIG_RECORD_BYTES 248u
#define FX_Z63_CARD_CONFIG_PATH_LUT_CFG 1u
#define FX_Z63_CARD_CONFIG_PATH_PLUGIN 2u
enum { FX_Z63_CARD_CONFIG_READ = 0u, FX_Z63_CARD_CONFIG_WRITE = 1u };
typedef struct {
    uint32_t path, bytes, step, rc;
    uint8_t record[FX_Z63_CARD_CONFIG_RECORD_BYTES];
} FxZ63CardConfigRecord;
_Static_assert(sizeof(FxZ63CardConfigRecord) == 264u, "Z63 card config ABI");
_Static_assert(sizeof(FxZ63CardConfigRecord) <= FX_SERVICE_BYTES, "Z63 card config fits");

static inline FxResult fx_sdk_z63_plugin_config_read(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, FxZ63CardConfigRecord *out) {
    if (!out) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = 0u;
    out->path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_CARD_CONFIG_READ, 0u,
                           out, (uint32_t)sizeof(*out));
}
static inline FxResult fx_sdk_z63_plugin_config_write(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63CardConfigRecord *record) {
    if (!record || record->path != FX_Z63_CARD_CONFIG_PATH_PLUGIN ||
        record->bytes != FX_Z63_CARD_CONFIG_RECORD_BYTES ||
        record->step || record->rc) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_CARD_CONFIG_WRITE, 0u,
                           record, (uint32_t)sizeof(*record));
}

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

/* --- camera.photo.tools v2 (dev-all-features-20261224) --- */
#define FX_Z63_PHOTO_TOOLS_BINDING "camera.photo.tools"
#define FX_Z63_PHOTO_TOOLS_VERSION 2u
#define FX_Z63_PHOTO_TOOLS_SDR_JPEG 0u
#define FX_Z63_PHOTO_TOOLS_SDR_HEIF 1u
#define FX_Z63_PHOTO_TOOLS_AREA_FX 0u
#define FX_Z63_PHOTO_TOOLS_AREA_DX 1u
#define FX_Z63_PHOTO_TOOLS_AREA_16_9 4u
#define FX_Z63_PHOTO_TOOLS_AREA_1_1 8u
#define FX_Z63_PHOTO_TOOLS_AREA_239 3u
#define FX_Z63_PHOTO_TOOLS_AREA_6524 6u
#define FX_Z63_PHOTO_TOOLS_XMP_CHUNK 512u
enum {
    FX_Z63_PHOTO_TOOLS_STATUS = 0u,
    FX_Z63_PHOTO_TOOLS_WRITE_AREA = 1u,
    FX_Z63_PHOTO_TOOLS_WRITE_TONE = 2u,
    FX_Z63_PHOTO_TOOLS_RESTORE = 3u,
    FX_Z63_PHOTO_TOOLS_REPORT = 4u,
    FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG = 5u,
    FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP = 6u,
    FX_Z63_PHOTO_TOOLS_XMP_COMMIT = 7u
};
#define FX_Z63_PT_F_ADMITTED            1u
#define FX_Z63_PT_F_PREIMAGE            2u
#define FX_Z63_PT_F_SDR_PREIMAGE        4u
#define FX_Z63_PT_F_ROUTEB_PREIMAGE     8u
#define FX_Z63_PT_F_ORDINARY            16u
#define FX_Z63_PT_F_RECORD_BUSY         32u
#define FX_Z63_PT_F_ROUTEB_BUFFER_BUSY  64u
#define FX_Z63_PT_F_BOOTED              128u
#define FX_Z63_PT_F_SDR_WIRED           256u
#define FX_Z63_PT_F_RAW_WIRED           512u
/* Retire bit 1024 so a legacy selector cannot use the new menu protocol. */
#define FX_Z63_PT_F_SDR_CONFIRMED       8192u /* Native SDR child, compressed output and cancellable events. */
#define FX_Z63_PT_F_SDR_ULTRA           16384u /* Three-choice SDR selector and per-shot HEIF quality. */
#define FX_Z63_PT_F_SDR_BURST           32768u /* Port supports SDR HEIF in C15..C120. */
#define FX_Z63_PT_F_SDR_FAILED          2048u /* Synchronous encode or copy failed on our latest shot. */
typedef struct {
    uint32_t flags, stock_area, tone_mode, release_mode, stock_sdr_heif, reserved;
} FxZ63PhotoToolsStatus;
#define FX_Z63_PT_R_SDR_HEIF            1u
#define FX_Z63_PT_R_RAW_UNCROPPED       2u
#define FX_Z63_PT_R_ROUTEB_ACTIVE       4u
#define FX_Z63_PT_R_WIDE_DIRTY          8u
#define FX_Z63_PT_R_SDR_READY           16u
#define FX_Z63_PT_R_SDR_ULTRA           32u /* Requires HEIF. READY still controls capture. */
#define FX_Z63_PT_R_SDR_BURST           64u /* Only while HEIF and READY are set for a burst. */
#define FX_Z63_PHOTO_TOOLS_FEATURE_ID   21u
#define FX_Z63_MENU_FEATURE_PHOTO_TOOLS FX_Z63_PHOTO_TOOLS_FEATURE_ID
#define FX_Z63_PT_ACT_SDR_JPEG          1u
#define FX_Z63_PT_ACT_SDR_HEIF          2u
#define FX_Z63_PT_ACT_AREA_FX           3u
#define FX_Z63_PT_ACT_AREA_DX           4u
#define FX_Z63_PT_ACT_AREA_16_9         5u
#define FX_Z63_PT_ACT_AREA_1_1          6u
#define FX_Z63_PT_ACT_RAW_TOGGLE        7u
#define FX_Z63_PT_ACT_RESTORE           8u
#define FX_Z63_PT_ACT_WIDE_239          9u
#define FX_Z63_PT_ACT_WIDE_6524         10u
#define FX_Z63_PT_ACT_AREA_ENTER        11u
typedef struct {
    uint32_t flags, image_area, selected_custom, wide_stage, wide_failed_stage, sdr_ack;
} FxZ63PhotoToolsReport;
typedef struct {
    uint32_t selector;
    uint32_t roi_x, roi_y, roi_w, roi_h;
    uint32_t lv_num, lv_den;
    uint32_t af_x, af_y, af_w, af_h;
} FxZ63PhotoToolsRouteB;
typedef struct {
    uint32_t offset, total, aspect, width, height;
    uint8_t data[FX_Z63_PHOTO_TOOLS_XMP_CHUNK];
} FxZ63PhotoToolsXmpChunk;
typedef struct { uint32_t value, reserved; } FxZ63PhotoToolsRequest;
_Static_assert(sizeof(FxZ63PhotoToolsStatus) == 24u, "Z63 photo tools status ABI");
_Static_assert(sizeof(FxZ63PhotoToolsReport) == 24u, "Z63 photo tools report ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRouteB) == 44u, "Z63 photo tools routeb ABI");
_Static_assert(sizeof(FxZ63PhotoToolsXmpChunk) == 532u, "Z63 photo tools xmp ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRequest) == 8u, "Z63 photo tools request ABI");

static inline FxResult fx_sdk_z63_photo_tools_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_photo_tools_write_area(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t area) {
    const FxZ63PhotoToolsRequest request = {area, 0u};
    if (area > FX_Z63_PHOTO_TOOLS_AREA_1_1) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_WRITE_AREA, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_write_tone(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t mode) {
    const FxZ63PhotoToolsRequest request = {mode, 0u};
    if (mode > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_WRITE_TONE, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_restore(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_RESTORE, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_photo_tools_report(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63PhotoToolsReport *report) {
    if (!report) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_REPORT, 0u,
                           report, sizeof(*report));
}
static inline FxResult fx_sdk_z63_photo_tools_routeb_config(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63PhotoToolsRouteB *config) {
    if (!config) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG, 0u,
                           config, sizeof(*config));
}
static inline FxResult fx_sdk_z63_photo_tools_xmp_chunk(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63PhotoToolsXmpChunk *chunk) {
    if (!chunk || !chunk->total || chunk->offset >= chunk->total) return FX_ARGUMENT;
    uint32_t bytes = chunk->total - chunk->offset;
    if (bytes > FX_Z63_PHOTO_TOOLS_XMP_CHUNK) bytes = FX_Z63_PHOTO_TOOLS_XMP_CHUNK;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP, 0u,
                           chunk, (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data) + bytes);
}
static inline FxResult fx_sdk_z63_photo_tools_xmp_commit(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t aspect,
    uint32_t width, uint32_t height) {
    FxZ63PhotoToolsXmpChunk request = {0u, 0u, aspect, width, height, {0}};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_PHOTO_TOOLS_XMP_COMMIT, 0u,
                           &request, (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data));
}

#endif
