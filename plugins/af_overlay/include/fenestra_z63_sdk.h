#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset for af_overlay.
 * - z63.menu v1 aligns with M6GA-Fenestra v0.4.0-alpha.3 (z63_ext_abi.h).
 * - camera.af.subject_overlay v1 aligns with dev-all-features-20261224. */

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
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_show(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle, uint32_t visible) {
    const FxZ63MenuShow request = {handle, visible};
    if (!handle || visible > 1u) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_SHOW, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_unregister(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle) {
    const FxZ63MenuHandle request = {handle, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_UNREGISTER, 0u,
                           &request, sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_dispatch(FxSdkClient *c, const FxServiceModule *a,
    uint64_t binding, uint32_t handle, uint32_t event, uint32_t value) {
    const FxZ63MenuDispatch request = {handle, event, value, 0u};
    if (!handle) return FX_ARGUMENT;
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_Z63_MENU_DISPATCH, 0u,
                           &request, sizeof(request));
}

/* --- z63.menu v2 subset --- */
#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
#define FX_Z63_MENU_PLACE_CAT_FOCUS 3u
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u
};
enum {
    FX_Z63_MENU2_REGISTER = 0u,
    FX_Z63_MENU2_UPDATE = 1u,
    FX_Z63_MENU2_EVENT = 4u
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

/* --- z63.gate v1 subset --- */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
enum {
    FX_Z63_GATE_GET = 0u,
    FX_Z63_GATE_SET = 1u
};
typedef struct { uint32_t id_code, value; } FxZ63GateRequest;
_Static_assert(sizeof(FxZ63GateRequest) == 8u, "Z63 gate request ABI");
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

/* --- Shared feature text batch & event (dev-all-features-20261224) --- */
#define FX_Z63_TEXT_WORDS 340u
typedef struct {
    uint32_t first_slot, slot_count, language, units, reserved;
    uint16_t text[FX_Z63_TEXT_WORDS];
} FxZ63FeatureTextBatch;
_Static_assert(sizeof(FxZ63FeatureTextBatch) <= FX_SERVICE_BYTES, "Z63 text batch ABI");
typedef struct { uint32_t kind, value; } FxZ63FeatureEvent;
_Static_assert(sizeof(FxZ63FeatureEvent) == 8u, "Z63 feature event ABI");

/* --- camera.af.subject_overlay v1 (dev-all-features-20261224) --- */
#define FX_Z63_AF_OVERLAY_BINDING "camera.af.subject_overlay"
#define FX_Z63_AF_OVERLAY_VERSION 1u
enum {
    FX_Z63_AF_OP_STATUS=0u,FX_Z63_AF_OP_CONFIGURE=1u,
    FX_Z63_AF_OP_NEXT_EVENT=2u,FX_Z63_AF_OP_SELECT=3u,
    FX_Z63_AF_OP_ROLLBACK=4u,FX_Z63_AF_OP_TEXT=5u,FX_Z63_AF_OP_OBSERVE=6u
};
enum { FX_Z63_AF_EVENT_NONE=0u,FX_Z63_AF_EVENT_SELECT=1u,
       FX_Z63_AF_EVENT_RESET=2u };
enum {
    FX_Z63_AF_TEXT_ROW_OFF=0u,FX_Z63_AF_TEXT_ROW_ON=1u,
    FX_Z63_AF_TEXT_TITLE=2u,FX_Z63_AF_TEXT_CHOICE_BASE=3u,
    FX_Z63_AF_TEXT_BACK=7u,FX_Z63_AF_TEXT_LABEL=8u,
    FX_Z63_AF_TEXT_HELP=9u,FX_Z63_AF_TEXT_COUNT=10u
};
typedef struct {
    uint32_t setting_af_area_key,setting_subject_key;
    uint32_t stock_page_id,option_page_id;
    uint32_t row_text_base,menu_row_id;
} FxZ63AfConfig;
_Static_assert(sizeof(FxZ63AfConfig)==24u,"Z63 AF config ABI");
typedef struct {
    uint32_t configured,allowed,selected,focus_mode;
    uint32_t af_area,subject,observation_generation,reserved;
} FxZ63AfStatus;
_Static_assert(sizeof(FxZ63AfStatus)==32u,"Z63 AF status ABI");
typedef struct {
    uint32_t observation_generation;
    uint8_t cursor[4];
} FxZ63AfObservation;
_Static_assert(sizeof(FxZ63AfObservation) == 8u, "Z63 AF observation ABI");
typedef struct { uint32_t on,reserved; } FxZ63AfRequest;
_Static_assert(sizeof(FxZ63AfRequest)==8u,"Z63 AF request ABI");
static inline FxResult fx_sdk_z63_af_call(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t op,const void *data,uint32_t bytes) {
    if(op>FX_Z63_AF_OP_OBSERVE)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,op,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_af_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_STATUS,0,0u);
}
static inline FxResult fx_sdk_z63_af_configure(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AfConfig *config) {
    return config?fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_CONFIGURE,config,
                                     (uint32_t)sizeof(*config)):FX_ARGUMENT;
}
static inline FxResult fx_sdk_z63_af_next_event(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_NEXT_EVENT,0,0u);
}
static inline FxResult fx_sdk_z63_af_select(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t on) {
    const FxZ63AfRequest request={on,0u};
    if(on>1u)return FX_ARGUMENT;
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_SELECT,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_af_rollback(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_ROLLBACK,0,0u);
}
static inline FxResult fx_sdk_z63_af_observe(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_OBSERVE,0,0u);
}
static inline FxResult fx_sdk_z63_af_text(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63FeatureTextBatch *batch) {
    return batch?fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_TEXT,batch,
                                    (uint32_t)sizeof(*batch)):FX_ARGUMENT;
}
#endif
