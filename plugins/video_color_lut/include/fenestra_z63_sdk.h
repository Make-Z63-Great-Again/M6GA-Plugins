#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset aligned with M6GA-Fenestra
 * v0.4.0-alpha.3 (src/platform/z63_c201/z63_ext_abi.h) and
 * origin/dev-all-features-20261224 (camera.video.color/tone/photo_log/
 * log_display services). */

#include <stdint.h>
#include "fenestra_sdk.h"

/* --- z63.tone v1 key whitelist --- */
#define FX_Z63_TONE_BINDING "z63.tone"
#define FX_Z63_TONE_VERSION 1u
enum { FX_Z63_TONE_GET = 0u, FX_Z63_TONE_SET = 1u };
#define FX_Z63_TONE_KEY_FILE_TYPE       0x06000f06u
#define FX_Z63_TONE_KEY_TONE_PRORES     0x06000f3du
#define FX_Z63_TONE_KEY_TONE_H265       0x06000f3eu
#define FX_Z63_TONE_KEY_VIEW_ASSIST     0x06001862u
#define FX_Z63_TONE_KEY_MONITOR_VOLUME  0x03000f33u
#define FX_Z63_TONE_KEY_NRAW_QUALITY    0x05000f55u

/* --- z63.file v1 --- */
#define FX_Z63_FILE_BINDING "z63.file"
#define FX_Z63_FILE_VERSION 1u

static inline FxResult fx_sdk_z63_file_open(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const char *name) {
    FxFileRequest request = {0u, 0u, FX_FILE_READ_ONLY, {0}};
    if (!name) return FX_ARGUMENT;
    uint32_t n = 0u;
    while (n < sizeof(request.name) && name[n]) { request.name[n] = name[n]; ++n; }
    if (!n || n == sizeof(request.name) || name[n]) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_FILE_OPEN, 0u,
                           &request, (uint32_t)sizeof(request));
}

/* --- z63.log_curve v1 constants --- */
#define FX_Z63_LOG_CURVE_POINTS 229u
#define FX_Z63_LOG_CURVE_NLOG 0u
#define FX_Z63_LOG_CURVE_SLOG3 1u
#define FX_Z63_LOG_CURVE_LOG3G10 2u

/* --- camera.video.color v2 --- */
#define FX_Z63_VIDEO_COLOR_BINDING "camera.video.color"
#define FX_Z63_VIDEO_COLOR_VERSION 2u
#define FX_Z63_VIDEO_COLOR_POINTS 229u
#define FX_Z63_VIDEO_COLOR_VA_BYTES 280u
#define FX_Z63_VIDEO_COLOR_NAME_BYTES 16u
#define FX_Z63_VIDEO_COLOR_TONE_LOG 2u
#define FX_Z63_VIDEO_COLOR_FILE_H265_10 3u
#define FX_Z63_VIDEO_COLOR_FILE_PRORES 4u
#define FX_Z63_VIDEO_COLOR_CURVE_CUSTOM 0u
#define FX_Z63_VIDEO_COLOR_CURVE_STOCK 1u
#define FX_Z63_VIDEO_COLOR_NAME_LUT 0u
#define FX_Z63_VIDEO_COLOR_NAME_STOCK 1u
enum {
    FX_Z63_VIDEO_COLOR_STAGE_CURVE = 0u,
    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST = 1u,
    FX_Z63_VIDEO_COLOR_COMMIT = 2u,
    FX_Z63_VIDEO_COLOR_RESTORE = 3u,
    FX_Z63_VIDEO_COLOR_STATUS = 4u,
    FX_Z63_VIDEO_COLOR_UI_VIEW = 5u,
    FX_Z63_VIDEO_COLOR_UI_POLL = 6u,
    FX_Z63_VIDEO_COLOR_UI_DIAG = 7u
};
enum {
    FX_Z63_VIDEO_COLOR_STATUS_COMMITTED = 1u << 0,
    FX_Z63_VIDEO_COLOR_STATUS_ATTACHED = 1u << 1,
    FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED = 1u << 2,
    FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED = 1u << 3
};
enum {
    FX_Z63_VIDEO_COLOR_VIEW_ACTIVE = 1u << 0,
    FX_Z63_VIDEO_COLOR_VIEW_GATE = 1u << 1,
    FX_Z63_VIDEO_COLOR_VIEW_LUT_READY = 1u << 2,
    FX_Z63_VIDEO_COLOR_VIEW_SCAN_DONE = 1u << 3
};
enum {
    FX_Z63_VIDEO_COLOR_UI_SELECT_LOG = 1u,
    FX_Z63_VIDEO_COLOR_UI_SELECT_LUT = 2u,
    FX_Z63_VIDEO_COLOR_UI_PAGE_STEP = 3u,
    FX_Z63_VIDEO_COLOR_UI_STRENGTH = 4u,
    FX_Z63_VIDEO_COLOR_UI_ROUTE = 5u,
    FX_Z63_VIDEO_COLOR_UI_KIND = 6u,
    FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG = 7u,
    FX_Z63_VIDEO_COLOR_UI_SCAN = 8u,
    FX_Z63_VIDEO_COLOR_UI_RESTORE = 9u,
    FX_Z63_VIDEO_COLOR_UI_SAVE = 10u,
    FX_Z63_VIDEO_COLOR_UI_BOOT = 11u,
    FX_Z63_VIDEO_COLOR_UI_REFRESH = 12u,
    FX_Z63_VIDEO_COLOR_UI_STOCK = 13u
};
typedef struct {
    uint32_t type, curve_kind, name_kind, reserved;
    uint16_t curve[FX_Z63_VIDEO_COLOR_POINTS];
    char name[FX_Z63_VIDEO_COLOR_NAME_BYTES];
} __attribute__((packed)) FxZ63VideoColorCurve;
typedef struct {
    uint32_t log_type, flags, reserved0, reserved1;
    uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES];
} FxZ63VideoColorViewAssist;
typedef struct {
    uint32_t file_type, log_type, tone, flags, expected_generation, reserved;
} FxZ63VideoColorCommit;
typedef struct { uint32_t generation, flags; } FxZ63VideoColorStatus;
typedef struct {
    uint32_t sequence, flags, log_type, log_selected, va_mode, va_selected;
    uint32_t lut_slot, lut_selected, lut_name_count, lut_file_count;
    uint32_t lut_page, lut_page_count, lut_file_idx;
    uint32_t lut_slots[3], lut_file_idx_by_log[3];
    uint32_t lut_kind_mask, lut_strength, lut_route, lut_photo_log, lut_error;
    uint32_t page_base, lut_active, lut_size, reserved[2];
    uint32_t supported_logs, format_type, curve_type, curve_active;
    uint32_t log_error, va_active;
    char slot_names[4][32];
    char page_names[4][64];
    char file_name[64];
} FxZ63VideoColorView;
typedef struct { uint32_t op, arg0, arg1, arg2; } FxZ63VideoColorCommand;
typedef struct {
    uint32_t step, err, retry, menu_state, menu_err, format_type, ready, flags;
    uint32_t loops, m2_ev, ui_cmd, last_cmd, rej, m2_polls;
    char svc[16];
} FxZ63VideoColorDiag;
_Static_assert(sizeof(FxZ63VideoColorDiag) == 72u, "Z63 video color diag ABI");
_Static_assert(sizeof(FxZ63VideoColorDiag) <= FX_SERVICE_BYTES, "Z63 video color diag fits");
_Static_assert(sizeof(FxZ63VideoColorCurve) == 490u, "Z63 video color curve ABI");
_Static_assert(sizeof(FxZ63VideoColorViewAssist) == 296u, "Z63 video color view assist ABI");
_Static_assert(sizeof(FxZ63VideoColorCommit) == 24u, "Z63 video color commit ABI");
_Static_assert(sizeof(FxZ63VideoColorStatus) == 8u, "Z63 video color status ABI");
_Static_assert(sizeof(FxZ63VideoColorView) <= FX_SERVICE_BYTES, "Z63 video color view fits");
_Static_assert(sizeof(FxZ63VideoColorCommand) == 16u, "Z63 video color command ABI");
_Static_assert(sizeof(FxZ63VideoColorCurve) <= FX_SERVICE_BYTES, "Z63 video color curve fits");
_Static_assert(sizeof(FxZ63VideoColorViewAssist) <= FX_SERVICE_BYTES, "Z63 video color view assist fits");

static inline FxResult fx_sdk_z63_video_color_stage_curve(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63VideoColorCurve *curve) {
    if (!curve || curve->reserved) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_STAGE_CURVE, 0u,
                           curve, (uint32_t)sizeof(*curve));
}
static inline FxResult fx_sdk_z63_video_color_stage_view_assist(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63VideoColorViewAssist *record) {
    if (!record || record->flags || record->reserved0 || record->reserved1) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, 0u,
                           record, (uint32_t)sizeof(*record));
}
static inline FxResult fx_sdk_z63_video_color_commit(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63VideoColorCommit *commit) {
    if (!commit || commit->flags || commit->reserved) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_COMMIT, 0u,
                           commit, (uint32_t)sizeof(*commit));
}
static inline FxResult fx_sdk_z63_video_color_restore(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_RESTORE, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_video_color_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_video_color_ui_publish(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63VideoColorView *view) {
    if (!view || view->reserved[0] || view->reserved[1]) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_UI_VIEW, 0u,
                           view, (uint32_t)sizeof(*view));
}
static inline FxResult fx_sdk_z63_video_color_ui_poll(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_UI_POLL, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_video_color_ui_diag(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63VideoColorDiag *diag) {
    if (!diag) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_COLOR_UI_DIAG, 0u,
                           diag, (uint32_t)sizeof(*diag));
}
static inline FxResult fx_sdk_z63_video_color_ui_take_command(FxServiceReply *reply,
    FxZ63VideoColorCommand *out) {
    if (!reply || !out) return FX_ARGUMENT;
    *out = (FxZ63VideoColorCommand){0u, 0u, 0u, 0u};
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof(*out)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = reply->data[i];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_video_color_take_status(FxServiceReply *reply,
    FxZ63VideoColorStatus *out) {
    if (!reply || !out) return FX_ARGUMENT;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof(*out)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = reply->data[i];
    return FX_OK;
}

/* --- camera.video.tone v1 --- */
#define FX_Z63_VIDEO_TONE_BINDING "camera.video.tone"
#define FX_Z63_VIDEO_TONE_VERSION 1u
#define FX_Z63_TONE_KEY_PHOTO_CONTEXT 0x06000016u
#define FX_Z63_TONE_KEY_PHOTO_TONE 0x07000593u
enum { FX_Z63_VIDEO_TONE_GET = 0u, FX_Z63_VIDEO_TONE_SET = 1u, FX_Z63_VIDEO_TONE_CAS = 2u };
typedef struct { uint32_t key, value; } FxZ63VideoToneRequest;
typedef struct { uint32_t key, value, expected_generation, reserved; } FxZ63VideoToneCas;
typedef struct { uint32_t value, generation; } FxZ63VideoToneState;
_Static_assert(sizeof(FxZ63VideoToneRequest) == 8u, "Z63 video tone request ABI");
_Static_assert(sizeof(FxZ63VideoToneCas) == 16u, "Z63 video tone CAS ABI");
_Static_assert(sizeof(FxZ63VideoToneState) == 8u, "Z63 video tone state ABI");
static inline FxResult fx_sdk_z63_video_tone_get(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t key) {
    const FxZ63VideoToneRequest request = {key, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_TONE_GET, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_video_tone_set(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t key, uint32_t value) {
    const FxZ63VideoToneRequest request = {key, value};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_TONE_SET, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_video_tone_take_state(FxServiceReply *reply,
    FxZ63VideoToneState *out) {
    if (!reply || !out) return FX_ARGUMENT;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof(*out)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = reply->data[i];
    return FX_OK;
}

/* --- camera.video.photo_log v1 --- */
#define FX_Z63_VIDEO_PHOTO_LOG_BINDING "camera.video.photo_log"
#define FX_Z63_VIDEO_PHOTO_LOG_VERSION 1u
#define FX_Z63_VIDEO_PHOTO_LOG_POINTS 229u
enum { FX_Z63_VIDEO_PHOTO_LOG_PUBLISH = 0u, FX_Z63_VIDEO_PHOTO_LOG_CLEAR = 1u };
typedef struct {
    uint32_t enable, generation, reserved0, reserved1;
    uint16_t curve[FX_Z63_VIDEO_PHOTO_LOG_POINTS];
} __attribute__((packed)) FxZ63PhotoLogCache;
_Static_assert(sizeof(FxZ63PhotoLogCache) == 474u, "Z63 photo log cache ABI");
_Static_assert(sizeof(FxZ63PhotoLogCache) <= FX_SERVICE_BYTES, "Z63 photo log cache fits");
static inline FxResult fx_sdk_z63_video_photo_log_publish(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63PhotoLogCache *cache) {
    if (!cache || cache->reserved0 || cache->reserved1) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, 0u,
                           cache, (uint32_t)sizeof(*cache));
}
static inline FxResult fx_sdk_z63_video_photo_log_clear(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_PHOTO_LOG_CLEAR, 0u, 0, 0u);
}

/* --- camera.video.log_display v2 --- */
#define FX_Z63_VIDEO_LOG_DISPLAY_BINDING "camera.video.log_display"
#define FX_Z63_VIDEO_LOG_DISPLAY_VERSION 2u
#define FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES 16u
enum {
    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG = 0u,
    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT = 2u,
    FX_Z63_VIDEO_LOG_DISPLAY_CLEAR = 3u,
    FX_Z63_VIDEO_LOG_DISPLAY_STATUS = 4u
};
typedef struct {
    uint32_t retired, selected, flags, reserved;
    uint8_t label[2][FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES];
} FxZ63LogDisplayConfig;
typedef struct { uint32_t generation, flags; } FxZ63LogDisplayStatus;
_Static_assert(sizeof(FxZ63LogDisplayConfig) == 48u, "Z63 log display config ABI");
static inline FxResult fx_sdk_z63_video_log_display_config(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63LogDisplayConfig *config) {
    if (!config || config->retired || config->flags || config->reserved) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, 0u,
                           config, (uint32_t)sizeof(*config));
}
static inline FxResult fx_sdk_z63_video_log_display_commit(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_video_log_display_clear(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_VIDEO_LOG_DISPLAY_CLEAR, 0u, 0, 0u);
}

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
static inline FxResult fx_sdk_z63_card_config_write(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63CardConfigRecord *record) {
    if (!record || record->path != FX_Z63_CARD_CONFIG_PATH_LUT_CFG ||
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
static inline FxResult fx_sdk_z63_menu2_list_set(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63Menu2ListChunk *chunk) {
    if (!chunk || !chunk->handle || chunk->reserved ||
        chunk->total > FX_Z63_MENU2_LIST_MAX || chunk->count > FX_Z63_MENU2_LIST_CHUNK)
        return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_LIST_SET, chunk, (uint32_t)sizeof(*chunk));
}
static inline FxResult fx_sdk_z63_menu2_register(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63Menu2Row *row) {
    if (!row || row->size != (uint32_t)sizeof(*row) || row->version != FX_Z63_MENU2_VERSION)
        return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_REGISTER, row, (uint32_t)sizeof(*row));
}
static inline FxResult fx_sdk_z63_menu2_unregister(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_UNREGISTER,
                            &handle, (uint32_t)sizeof(handle));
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
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_set(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id_code, uint32_t on) {
    const FxZ63GateRequest request = {id_code, on};
    if (!id_code || on > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GATE_SET, 0u,
                           &request, (uint32_t)sizeof(request));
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
                           request, (uint32_t)sizeof(request));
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

#endif
