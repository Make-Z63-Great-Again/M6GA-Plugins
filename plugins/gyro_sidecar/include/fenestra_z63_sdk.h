#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset for gyro_sidecar.
 *
 * - z63.menu v1/v2 and z63.gate v1 are aligned with M6GA-Fenestra
 *   v0.4.0-alpha.3 (src/platform/z63_c201/z63_ext_abi.h).
 * - camera.motion.gyro v1, including the R4/R5 extensions in port_abi/port_gyro.h.
 * No firmware addresses or pointers cross this ABI. */

#include <stdint.h>
#include "fenestra_sdk.h"

/* --- z63.menu v1 --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
enum {
    FX_Z63_MENU_REGISTER = 0u,
    FX_Z63_MENU_SHOW = 1u,
    FX_Z63_MENU_UNREGISTER = 2u,
    FX_Z63_MENU_DISPATCH = 3u
};
typedef struct { uint32_t id_code, reserved; } FxZ63MenuRegister;
typedef struct { uint32_t handle, visible; } FxZ63MenuShow;
typedef struct { uint32_t handle, reserved; } FxZ63MenuHandle;
typedef struct { uint32_t handle, event, value, reserved; } FxZ63MenuDispatch;
_Static_assert(sizeof(FxZ63MenuRegister) == 8u, "Z63 menu register ABI");
_Static_assert(sizeof(FxZ63MenuShow) == 8u, "Z63 menu show ABI");
_Static_assert(sizeof(FxZ63MenuHandle) == 8u, "Z63 menu handle ABI");
_Static_assert(sizeof(FxZ63MenuDispatch) == 16u, "Z63 menu dispatch ABI");

static inline FxResult fx_sdk_z63_menu_register(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id_code) {
    const FxZ63MenuRegister request = {id_code, 0u};
    if (!id_code) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_REGISTER, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_show(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle, uint32_t visible) {
    const FxZ63MenuShow request = {handle, visible};
    if (!handle || visible > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_SHOW, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_unregister(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    const FxZ63MenuHandle request = {handle, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_UNREGISTER, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_dispatch(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle, uint32_t event, uint32_t value) {
    const FxZ63MenuDispatch request = {handle, event, value, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_DISPATCH, 0u,
                           &request, (uint32_t)sizeof(request));
}

/* --- z63.menu v2 --- */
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
    return fx_sdk_z63_menu2(c, a, binding, FX_Z63_MENU2_EVENT, request, (uint32_t)sizeof(request));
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

/* --- camera.motion.gyro v1 --- */
#define FX_Z63_GYRO_BINDING "camera.motion.gyro"
#define FX_Z63_GYRO_VERSION 1u
enum {
    FX_Z63_GYRO_STATUS = 0u,
    FX_Z63_GYRO_STATUS_V2 = 1u,
    FX_Z63_GYRO_SAMPLE_READ = 2u,
    FX_Z63_GYRO_VIDEO_PATH = 3u,
    FX_Z63_GYRO_CLIP_DONE = 4u,
    FX_Z63_GYRO_PUBLISH = 5u,
    FX_Z63_GYRO_FILE_OPEN = 6u,
    FX_Z63_GYRO_FILE_WRITE = 7u,
    FX_Z63_GYRO_FILE_CLOSE = 8u,
    FX_Z63_GYRO_FILE_REMOVE = 9u,
    FX_Z63_GYRO_FILE_RENAME = 10u,
    FX_Z63_GYRO_CLIP_GET = 11u,    /* -> FxZ63GyroClip (288 B), value[0]=1/0,
                                      value[1]=(fps_num<<32)|fps_den (0 if unknown),
                                      value[2]=gscale_ppb, value[3]=sample_rate_hz */
    FX_Z63_GYRO_CLIP_SAMPLES = 12u,
    FX_Z63_GYRO_CLIP_RELEASE = 13u,
    /* Backwards-compatible extensions for .gcsv fps/scale reporting. */
    FX_Z63_GYRO_CLIP_META = 14u,   /* empty or FxZ63GyroClipRequest(max_samples=0)
                                      -> FxZ63GyroClipMeta (88 B), value[0]=1/0 */
    FX_Z63_GYRO_RATE_CONFIG = 15u, /* empty to query, or FxZ63GyroRateConfig (24 B) */
    FX_Z63_GYRO_CLIP_RAW_SAMPLES = 16u, /* shares the clip cursor with op 12 */
    FX_Z63_GYRO_CLIP_TIMING = 17u, /* value[1..3] = motion version, rows, overflow.
                                      Version 2 puts result counts in the upper halves. */
    FX_Z63_GYRO_CLIP_MOTION = 18u, /* independent clip cursor */
    FX_Z63_GYRO_CLIP_RESULTS = 19u, /* independent FxZ63GyroResultWire cursor */
    FX_Z63_GYRO_CLIP_PACKETS = 20u, /* GRAW v2 packet publication */
    FX_Z63_GYRO_WRITE_PACKETS = 21u, /* oldest closed clip packet export */
    FX_Z63_GYRO_IBIS_OBSERVER = 22u /* advisory observer state */
};
#define FX_Z63_GYRO_HANDLE_ANY UINT32_C(0xffffffff)
#define FX_Z63_GYRO_RESULT_NONE UINT32_C(0xffffffff)
#define FX_Z63_GYRO_VIDEO_PATH_BYTES 260u
#define FX_Z63_GYRO_PATH_BYTES 96u
#define FX_Z63_GYRO_WRITE_BYTES 752u
#define FX_Z63_GYRO_MAX_READ_SAMPLES 48u
#define FX_Z63_GYRO_MAX_RAW_SAMPLES  32u
#define FX_Z63_GYRO_MAX_MOTION_SAMPLES 8u
#define FX_Z63_GYRO_MAX_RESULTS 4u
#define FX_Z63_GYRO_MOTION_VERSION 1u
#define FX_Z63_GYRO_MOTION_WITH_RESULTS 2u
#define FX_Z63_GYRO_RESULT_VERSION 1u
#define FX_Z63_GYRO_TIMING_VERSION   1u
#define FX_Z63_GYRO_TIMING_OPEN      1u
#define FX_Z63_GYRO_TIMING_SAMPLES   2u
#define FX_Z63_GYRO_TIMING_STOP      4u
#define FX_Z63_GYRO_META_VERSION 1u
#define FX_Z63_GYRO_BASE_GSCALE_PPB 1000000u /* 0.001 rad/s/LSB */
#define FX_Z63_GYRO_OPEN_FLAGS 0x302u
#define FX_Z63_GYRO_IBIS_VERSION 1u

enum {
    FX_Z63_GYRO_FPS_SRC_UNKNOWN = 0u,
    FX_Z63_GYRO_FPS_SRC_EXTERNAL = 1u,
    FX_Z63_GYRO_FPS_SRC_MEASURED = 2u,
    FX_Z63_GYRO_FPS_SRC_SETTING = 3u /* selected rate, not measured frame timestamps */
};

enum {
    FX_Z63_GYRO_IBIS_NO_DATA = 0u,
    FX_Z63_GYRO_IBIS_HOLD = 1u,
    FX_Z63_GYRO_IBIS_READY = 2u,
    FX_Z63_GYRO_IBIS_REJECT = 3u
};
enum {
    FX_Z63_GYRO_IBIS_FALLBACK_NONE = 0u,
    FX_Z63_GYRO_IBIS_FALLBACK_NEED_WINDOW = 1u,
    FX_Z63_GYRO_IBIS_FALLBACK_TIMESTAMP = 2u,
    FX_Z63_GYRO_IBIS_FALLBACK_INPUT_MOTION = 3u,
    FX_Z63_GYRO_IBIS_FALLBACK_FEEDBACK_UNAVAILABLE = 4u,
    FX_Z63_GYRO_IBIS_FALLBACK_DROPPED_SAMPLES = 5u
};
enum {
    FX_Z63_GYRO_IBIS_FLAG_FEEDBACK_UNAVAILABLE = 1u << 0,
    FX_Z63_GYRO_IBIS_FLAG_DROPPED_SAMPLES = 1u << 1,
    FX_Z63_GYRO_IBIS_FLAG_READ_ONLY = 1u << 2
};

enum {
    FX_Z63_GYRO_SCALE_BASE_ONLY = 0u,
    FX_Z63_GYRO_SCALE_FPS_SCALED = 1u,
    FX_Z63_GYRO_SCALE_MEASURED_RATE = 2u,
    FX_Z63_GYRO_SCALE_CALIBRATED = 4u
};

typedef struct {
    uint64_t start_ticks;
    uint32_t revision, writable, enabled, app_ready, route_installed, hook_armed;
    uint32_t recording, clips_done, rows, last_error, movie_state;
    uint32_t samples, ring_dropped, ring_count, tick_hz;
    uint32_t path_sequence, video_start_events, video_end_events, path_captured;
    uint32_t open_rc, write_rc, close_rc, commit_rc, last_movie_state, last_live;
    uint32_t reserved;
} FxZ63GyroStatus;
typedef struct { uint64_t ticks; int16_t v[3]; } FxZ63GyroSampleWire;
typedef struct { uint32_t max_samples, reserved; } FxZ63GyroReadRequest;
/* EVR samples in firmware order. Physical units and axes unspecified. */
typedef struct { uint64_t ticks; int16_t v[6]; uint32_t reserved; } FxZ63GyroRawWire;
enum {
    GYRO_M_PRIMARY = 1u, GYRO_M_HISTORY = 2u, GYRO_M_MATCH = 4u,
    GYRO_M_AUX = 8u, GYRO_M_GAP = 16u, GYRO_M_REPEAT = 32u,
    GYRO_M_PROFILE = 64u, GYRO_M_SNAPSHOT = 128u,
    GYRO_M_RATIO_SHIFT = 8u /* v2 primary only, zero unknown or 1..6 */
};
typedef struct {
    uint64_t ticks, stamp, previous;
    uint32_t index, flags;
    int16_t v[6], history[5][3], aux[2];
    uint8_t weight, count;
    uint32_t mode, profile[3];
} FxZ63GyroMotionWire;
_Static_assert(sizeof(FxZ63GyroMotionWire) == 96u, "Z63 motion ABI");
typedef struct {
    uint64_t ticks;
    uint32_t observed; /* accepted EVR samples so far, not an index */
    uint8_t kind, flags;
    uint16_t reserved;
    int16_t v[6];
    uint8_t context[16], data[132];
} FxZ63GyroResultWire;
_Static_assert(sizeof(FxZ63GyroResultWire) == 176u, "Z63 result ABI");
/* Counter observations only, never video PTS. Missing anchors are zero;
 * flags (OPEN, SAMPLES, STOP) distinguish a valid counter value of zero. */
typedef struct {
    uint64_t open_ticks, first_ticks, last_ticks, stop_ticks;
    uint32_t version, id, tick_hz, flags;
} FxZ63GyroClipTiming;
_Static_assert(sizeof(FxZ63GyroRawWire) == 24u, "Z63 gyro raw ABI");
_Static_assert(sizeof(FxZ63GyroClipTiming) == 48u, "Z63 gyro timing ABI");
typedef struct {
    uint32_t clips_done, rows, recording, last_error;
    uint32_t open_rc, write_rc, close_rc, commit_rc;
    uint32_t video_start_events, video_end_events, path_captured;
    uint32_t last_movie_state, last_live, route_installed;
} FxZ63GyroPublish;
typedef struct {
    char path[FX_Z63_GYRO_PATH_BYTES];
    uint32_t flags, attributes;
} FxZ63GyroFileOpen;
typedef struct {
    uint32_t handle, bytes;
    uint8_t data[FX_Z63_GYRO_WRITE_BYTES];
} FxZ63GyroFileWrite;
typedef struct { uint32_t handle, reserved; } FxZ63GyroFileHandle;
typedef struct { char path[FX_Z63_GYRO_PATH_BYTES]; } FxZ63GyroFilePath;
typedef struct {
    char from[FX_Z63_GYRO_PATH_BYTES], to[FX_Z63_GYRO_PATH_BYTES];
} FxZ63GyroFileRename;
typedef struct {
    uint64_t start_ticks;
    uint32_t id, tick_hz, samples;
    uint32_t dropped;
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
    uint32_t reserved;
} FxZ63GyroClip;
typedef struct { uint32_t id, max_samples; } FxZ63GyroClipRequest;

typedef struct {
    uint64_t start_ticks;
    uint64_t duration_ticks;
    uint64_t tscale_fs;        /* round(1e15 / tick_hz); formats .gcsv tscale */
    uint32_t version;          /* FX_Z63_GYRO_META_VERSION */
    uint32_t id;
    uint32_t tick_hz;
    uint32_t samples;
    uint32_t dropped;
    uint32_t sample_rate_hz;   /* round((samples - 1) * tick_hz / duration_ticks) */
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t fps_source;       /* FX_Z63_GYRO_FPS_SRC_* */
    uint32_t gscale_ppb;       /* rad/s/LSB * 1e9 (1000000 == 0.001) */
    uint32_t ref_fps_num;
    uint32_t ref_fps_den;
    uint32_t rec_size;         /* raw snapshot of firmware rec_size */
    uint32_t rec_file_type;    /* raw snapshot of firmware rec_file_type */
    uint32_t scale_flags;      /* FX_Z63_GYRO_SCALE_* */
    uint32_t reserved;
} FxZ63GyroClipMeta;

typedef struct {
    uint32_t fps_num;          /* 0 = unknown/clear */
    uint32_t fps_den;          /* > 0 when fps_num > 0 */
    uint32_t base_gscale_ppb;  /* 0 = keep current (default 1000000) */
    uint32_t ref_fps_num;      /* 0 = disable fps ratio scaling */
    uint32_t ref_fps_den;      /* > 0 when ref_fps_num > 0 */
    uint32_t calibrated;       /* 0 or 1 */
} FxZ63GyroRateConfig;

/* Advisory state from the EL0 observer. The Port stores and returns it; it
 * never applies bias_internal to Nikon's mechanical control path. */
typedef struct {
    uint32_t version, status, fallback, flags;
    uint32_t clip_id, samples, stable_run, rejected, dropped;
    int32_t bias_internal[3];
    uint64_t first_ticks, last_ticks;
    uint32_t revision, reserved;
} FxZ63GyroIbisObserver;

_Static_assert(sizeof(FxZ63GyroStatus) == 112u, "Z63 gyro status ABI");
_Static_assert(sizeof(FxZ63GyroSampleWire) == 16u, "Z63 gyro sample ABI");
_Static_assert(sizeof(FxZ63GyroFileOpen) == 104u, "Z63 gyro file open ABI");
_Static_assert(sizeof(FxZ63GyroFileWrite) == 760u, "Z63 gyro file write ABI");
_Static_assert(sizeof(FxZ63GyroFileRename) == 192u, "Z63 gyro file rename ABI");
_Static_assert(sizeof(FxZ63GyroClip) == 288u, "Z63 gyro clip ABI");
_Static_assert(sizeof(FxZ63GyroClipRequest) == 8u, "Z63 gyro clip request ABI");
_Static_assert(sizeof(FxZ63GyroClipMeta) == 88u, "Z63 gyro clip meta ABI");
_Static_assert(sizeof(FxZ63GyroRateConfig) == 24u, "Z63 gyro rate config ABI");
_Static_assert(sizeof(FxZ63GyroIbisObserver) == 72u, "Z63 gyro IBIS observer ABI");

static inline FxResult fx_sdk_z63_gyro_clip_get(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_GET, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_clip_meta(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id) {
    const FxZ63GyroClipRequest request = {id, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_META, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_rate_config_get(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_RATE_CONFIG, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_rate_config_set(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63GyroRateConfig *cfg) {
    if (!cfg) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_RATE_CONFIG, 0u,
                           cfg, (uint32_t)sizeof(*cfg));
}
static inline FxResult fx_sdk_z63_gyro_ibis_observer(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63GyroIbisObserver *state) {
    if (!state) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_IBIS_OBSERVER, 0u,
                           state, (uint32_t)sizeof(*state));
}
static inline FxResult fx_sdk_z63_gyro_clip_samples(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id, uint32_t max_samples) {
    const FxZ63GyroClipRequest request = {id, max_samples};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_SAMPLES, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_raw_samples(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id, uint32_t max_samples) {
    if (!max_samples || max_samples > FX_Z63_GYRO_MAX_RAW_SAMPLES) return FX_ARGUMENT;
    const FxZ63GyroClipRequest request = {id, max_samples};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_RAW_SAMPLES, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_motion(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id, uint32_t max_samples) {
    if (!max_samples || max_samples > FX_Z63_GYRO_MAX_MOTION_SAMPLES) return FX_ARGUMENT;
    const FxZ63GyroClipRequest request = {id, max_samples};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_MOTION, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_results(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id, uint32_t max_samples) {
    if (!max_samples || max_samples > FX_Z63_GYRO_MAX_RESULTS) return FX_ARGUMENT;
    const FxZ63GyroClipRequest request = {id, max_samples};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_RESULTS, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_timing(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id) {
    const FxZ63GyroClipRequest request = {id, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_TIMING, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_release(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t id) {
    const FxZ63GyroClipRequest request = {id, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_RELEASE, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_status(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_status_v2(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_STATUS_V2, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_samples(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t max_samples) {
    const FxZ63GyroReadRequest request = {max_samples, 0u};
    if (!max_samples || max_samples > 48u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_SAMPLE_READ, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_video_path(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_VIDEO_PATH, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_clip_done(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_CLIP_DONE, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_gyro_publish(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const FxZ63GyroPublish *publish) {
    if (!publish) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_PUBLISH, 0u,
                           publish, (uint32_t)sizeof(*publish));
}
static inline FxResult fx_sdk_z63_gyro_file_open(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const char *path, uint32_t flags, uint32_t attributes) {
    FxZ63GyroFileOpen request = {{0}, flags, attributes};
    if (!path) return FX_ARGUMENT;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && path[n]) { request.path[n] = path[n]; ++n; }
    if (!n || n == FX_Z63_GYRO_PATH_BYTES) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_FILE_OPEN, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_write(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle, const void *data, uint32_t bytes) {
    if (!data || !bytes || bytes > FX_Z63_GYRO_WRITE_BYTES) return FX_ARGUMENT;
    FxZ63GyroFileWrite request;
    request.handle = handle;
    request.bytes = bytes;
    const uint8_t *p = (const uint8_t *)data;
    for (uint32_t i = 0u; i < bytes; ++i) request.data[i] = p[i];
    for (uint32_t i = bytes; i < FX_Z63_GYRO_WRITE_BYTES; ++i) request.data[i] = 0u;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_FILE_WRITE, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_close(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    const FxZ63GyroFileHandle request = {handle, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_FILE_CLOSE, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_remove(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const char *path) {
    FxZ63GyroFilePath request = {{0}};
    if (!path) return FX_ARGUMENT;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && path[n]) { request.path[n] = path[n]; ++n; }
    if (!n || n == FX_Z63_GYRO_PATH_BYTES) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_FILE_REMOVE, 0u,
                           &request, (uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_rename(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, const char *from, const char *to) {
    FxZ63GyroFileRename request = {{0}, {0}};
    if (!from || !to) return FX_ARGUMENT;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && from[n]) { request.from[n] = from[n]; ++n; }
    if (!n || n == FX_Z63_GYRO_PATH_BYTES) return FX_ARGUMENT;
    n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && to[n]) { request.to[n] = to[n]; ++n; }
    if (!n || n == FX_Z63_GYRO_PATH_BYTES) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_GYRO_FILE_RENAME, 0u,
                           &request, (uint32_t)sizeof(request));
}

#endif
