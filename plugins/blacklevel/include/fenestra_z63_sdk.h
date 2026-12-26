#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset for blacklevel.
 * z63.menu v1/v2 aligns with M6GA-Fenestra v0.4.0-alpha.3 (z63_ext_abi.h);
 * camera.sensor.black_level v1 matches origin/thin-all-20261223. */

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
/* Legacy alias used by thin-all-20261223; slot 12 is retired in v0.4.0-alpha.3. */
#define FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW FX_Z63_MENU_PLACE_RETIRED_12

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

/* --- camera.sensor.black_level v1 (origin/thin-all-20261223) --- */
#define FX_Z63_BLACKLEVEL_BINDING "camera.sensor.black_level"
#define FX_Z63_BLACKLEVEL_VERSION 1u
#define FX_Z63_BLACKLEVEL_SEND_NONE 0u
#define FX_Z63_BLACKLEVEL_SEND_FAST 1u
#define FX_Z63_BLACKLEVEL_SEND_SLOW 2u
enum {
    FX_Z63_BLACKLEVEL_STATUS = 0u,
    FX_Z63_BLACKLEVEL_SET = 1u,
    FX_Z63_BLACKLEVEL_CLEAR = 2u,
    FX_Z63_BLACKLEVEL_STILLS = 3u,
};
typedef struct { uint32_t value, reserved; } FxZ63BlacklevelChoice;
typedef struct {
    uint32_t revision, active;
    uint32_t mode_first, mode_last, mode_inhibit_mask, mode_inhibit_allowed;
    uint32_t capture_inhibit_mask, capture_inhibit_allowed;
    uint32_t gain_action, publish_action, pass_action, start_action, capture_action;
    uint32_t publish_selector, publish_step_blocked;
    uint32_t publish_flags_mask, publish_flags_blocked;
    uint32_t publish_skip_mask, publish_skip_blocked;
    uint32_t publish_aux_mask, publish_aux_blocked;
    uint32_t pass_step_before, pass_step_after;
    uint32_t fast_packet, slow_packet, lens_word;
    uint32_t row_hide_limit, row_value_id, row_value_widget;
    uint32_t offset_group, offset_from, offset_to, blocked_code;
} FxZ63BlacklevelSet;
typedef struct {
    uint32_t revision, active, writable, stills_opt_in;
} FxZ63BlacklevelStatus;
_Static_assert(sizeof(FxZ63BlacklevelSet) == 132u, "Z63 blacklevel set ABI");
_Static_assert(sizeof(FxZ63BlacklevelStatus) == 16u, "Z63 blacklevel status ABI");
_Static_assert(sizeof(FxZ63BlacklevelChoice) == 8u, "Z63 blacklevel choice ABI");

static inline FxResult fx_sdk_z63_blacklevel_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_BLACKLEVEL_STATUS, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_blacklevel_set(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63BlacklevelSet *set) {
    if (!set) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_BLACKLEVEL_SET, 0u,
                           set, (uint32_t)sizeof(*set));
}
static inline FxResult fx_sdk_z63_blacklevel_clear(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding) {
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_BLACKLEVEL_CLEAR, 0u, 0, 0u);
}
static inline FxResult fx_sdk_z63_blacklevel_stills(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t value) {
    const FxZ63BlacklevelChoice request = {value, 0u};
    if (value > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_BLACKLEVEL_STILLS, 0u,
                           &request, sizeof(request));
}

#endif
