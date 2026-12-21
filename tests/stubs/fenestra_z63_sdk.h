#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

#include <stdint.h>
#include "fenestra_opengate_service.h"

/* Test-only mirror of the menu v2 and Open Gate v2 wire structs. */
#define FX_Z63_OPENGATE_BINDING "z63.opengate"
#define FX_Z63_OPENGATE_VERSION 2u
#define FX_Z63_OG_FILE_H265_8BIT 2u
#define FX_Z63_OG_FILE_H265_10BIT 3u
#define FX_Z63_OG_FILE_PRORES_422 4u
#define FX_Z63_OG_FILE_PRORES_RAW 5u
#define FX_Z63_OG_FILE_NRAW 6u
#define FX_Z63_OG_KIND_OFF 0u
#define FX_Z63_OG_KIND_H265 2u
#define FX_Z63_OG_KIND_4K 4u
#define FX_Z63_OG_KIND_6K 6u
#define FX_Z63_OG_RATE_30 6u
#define FX_Z63_OG_RATE_25 7u
#define FX_Z63_OG_RATE_24 8u
typedef struct {
    uint32_t file_type,allowed,kind,rate;
    uint32_t plan_kind,latched_file_type,reserved,revision;
} FxZ63OpenGateStatus;
_Static_assert(sizeof(FxZ63OpenGateStatus) == 32u, "Open Gate status ABI");
#ifdef FENESTRA_SDK_H
static inline FxResult fx_sdk_z63_opengate_status(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, uint32_t file_type) {
    uint32_t request[4] = {file_type, 0u, 0u, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_OPENGATE_STATUS, 0u, request, sizeof(request));
}
static inline FxResult fx_sdk_z63_opengate_policy(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63OpenGatePolicySet *policy) {
    if (!policy) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_OPENGATE_POLICY, 0u, policy,
                           (uint32_t)sizeof(*policy));
}
static inline FxResult fx_sdk_z63_opengate_af_policy(FxSdkClient *c,
    const FxServiceModule *a, uint64_t binding, const FxZ63OpenGateAfPolicySet *policy) {
    if (!policy) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding,
                           FX_Z63_OPENGATE_AF_POLICY, 0u, policy,
                           (uint32_t)sizeof(*policy));
}
#endif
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
    FX_Z63_MENU_PLACE_COUNT
};

enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,
    FX_Z63_MENU2_CONTROL_CHOICE,
    FX_Z63_MENU2_CONTROL_ACTION,
    FX_Z63_MENU2_CONTROL_STATUS,
    FX_Z63_MENU2_CONTROL_SUBPAGE
};

typedef struct {
    uint32_t size, version;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t place, control;
    int32_t order;
    uint16_t title_zh[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t title_en[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help_zh[FX_Z63_MENU2_HELP_UTF16];
    uint16_t help_en[FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint32_t option_count, value, visible, enabled, reserved;
} FxZ63Menu2Row;

typedef struct {
    uint32_t handle, value, visible, enabled, reserved;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} FxZ63Menu2Update;

_Static_assert(sizeof(FxZ63Menu2Row) == 488u, "menu v2 row ABI");
_Static_assert(sizeof(FxZ63Menu2Update) == 148u, "menu v2 update ABI");

#endif
