#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

/* Self-contained Z6III plugin wire ABI subset for fn3.
 * - camera.plugin.callback v1 aligns with M6GA-Fenestra v0.4.0-alpha.3 (z63_ext_abi.h).
 * - camera.controls.fn3 v1 requires a verified input route on BOOT and ARM. */

#include <stdint.h>
#include "fenestra_sdk.h"

/* z63.callbacks v1: Port-originated lifecycle requests delivered to a plugin.
 * The plugin owns the work; Port keeps only a feature tag, request sequence,
 * ACK result and bounded wait. One feature may be attached by one live owner. */
#define FX_Z63_CALLBACK_BINDING "camera.plugin.callback"
#define FX_Z63_CALLBACK_VERSION 1u
enum { FX_Z63_CB_ZH_FONT=1u, FX_Z63_CB_AI_MODEL=2u, FX_Z63_CB_FN3=3u };
enum { FX_Z63_CB_ATTACH=0u, FX_Z63_CB_POLL=1u, FX_Z63_CB_ACK=2u, FX_Z63_CB_DETACH=3u };
enum { FX_Z63_CB_FONT_BOOT=1u, FX_Z63_CB_FONT_APPLY=2u, FX_Z63_CB_FONT_RESTORE=3u,
       FX_Z63_CB_AI_ROLLBACK=10u, FX_Z63_CB_FN3_BOOT=20u, FX_Z63_CB_FN3_RESTORE=21u,
       FX_Z63_CB_FN3_ARM=22u, FX_Z63_CB_FN3_ROLLBACK=23u, FX_Z63_CB_FN3_RESET=24u };
typedef struct { uint32_t feature,reserved; } FxZ63CallbackFeature;
typedef struct { uint32_t feature,sequence,result,reserved; } FxZ63CallbackAck;
_Static_assert(sizeof(FxZ63CallbackFeature)==8u,"Z63 callback feature ABI");
_Static_assert(sizeof(FxZ63CallbackAck)==16u,"Z63 callback ack ABI");
static inline FxResult fx_sdk_z63_callback_attach(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_ATTACH,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_poll(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_POLL,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_ack(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature,uint32_t sequence,int32_t result) {
    const FxZ63CallbackAck request={feature,sequence,(uint32_t)result,0u};
    if(!feature || !sequence)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_ACK,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_detach(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_DETACH,0u,&request,sizeof(request));
}

/* camera.controls.fn3 v1. REPORT_SIZE returns the compiled filter size and
 * the checked input route ID. Only the Port owns report dispatch. Old operation
 * numbers are reserved and the input route rejects address-based calls. */
#define FX_Z63_FN3_BINDING "camera.controls.fn3"
#define FX_Z63_FN3_VERSION 1u
/* Opaque input contract identifier. A v1 binding alone does not imply
 * support. A legacy Port returns only the size and must stay inactive. */
#define FX_Z63_FN3_INPUT_ROUTE_V1 UINT32_C(0x67928301)
#define FX_Z63_FN3_PICKER_V1 1u
enum { FX_Z63_FN3_SET_REPORT=6u,
       FX_Z63_FN3_CFG_LOAD=7u, FX_Z63_FN3_CFG_STORE=8u,
       FX_Z63_FN3_SETTINGS_GET=9u, FX_Z63_FN3_SETTINGS_SET=10u,
       FX_Z63_FN3_PUBLISH_STATUS=11u, FX_Z63_FN3_REPORT_SIZE=12u, FX_Z63_FN3_ASSIGN=15u };
typedef struct { uint32_t key,value; } FxZ63Fn3Setting;
typedef struct { uint32_t enabled,latch,reserved[2]; } FxZ63Fn3ReportState;
typedef struct {
    int32_t state;
    uint32_t applied,cfg_enabled,cfg_valid_mask,cfg_values[3];
    uint32_t cfg_save_rc,cfg_save_count,cfg_ready,cfg_restoring;
    uint32_t diag_step,diag_rc,diag_bytes,reserved;
} FxZ63Fn3Status;
_Static_assert(sizeof(FxZ63Fn3ReportState)==16u,"Z63 Fn3 report state ABI");
_Static_assert(sizeof(FxZ63Fn3Setting)==8u,"Z63 Fn3 setting ABI");
_Static_assert(sizeof(FxZ63Fn3Status)==60u,"Z63 Fn3 status ABI");
static inline FxResult fx_sdk_z63_fn3_set_report(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t enabled,uint32_t latch) {
    const FxZ63Fn3ReportState request={enabled?1u:0u,latch?1u:0u,{0u,0u}};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SET_REPORT,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_cfg_load(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CFG_LOAD,0u,0,0u);
}
static inline FxResult fx_sdk_z63_fn3_cfg_store(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const void *data,uint32_t bytes) {
    if(!data || !bytes || bytes>64u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CFG_STORE,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_fn3_settings_get(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const uint32_t keys[3]) {
    if(!keys)return FX_ARGUMENT;
    uint8_t data[3u*sizeof(uint32_t)]={0};
    for(uint32_t i=0;i<3u;++i)
        for(uint32_t j=0;j<4u;++j)data[i*4u+j]=(uint8_t)(keys[i]>>(8u*j));
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SETTINGS_GET,0u,data,sizeof(data));
}
static inline FxResult fx_sdk_z63_fn3_settings_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const uint32_t keys[3],const uint32_t values[3]) {
    if(!keys || !values)return FX_ARGUMENT;
    FxZ63Fn3Setting settings[3];
    for(uint32_t i=0;i<3u;++i){settings[i].key=keys[i];settings[i].value=values[i];}
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SETTINGS_SET,0u,settings,sizeof(settings));
}
static inline FxResult fx_sdk_z63_fn3_publish_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63Fn3Status *status) {
    if(!status)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_PUBLISH_STATUS,0u,status,sizeof(*status));
}
static inline FxResult fx_sdk_z63_fn3_report_size(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_REPORT_SIZE,0u,0,0u);
}
static inline int fx_sdk_z63_fn3_input_supported(const FxServiceReply *reply) {
    return reply->result == FX_OK && !reply->bytes &&
           reply->value[0] >= 16u && reply->value[0] <= 256u && !(reply->value[0] & 7u) &&
           reply->value[1] == FX_Z63_FN3_INPUT_ROUTE_V1;
}

/* --- z63.menu v2 subset --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
#define FX_Z63_MENU_PLACE_CAT_ASSIST 18u
#define FX_Z63_MENU_PLACE_NATIVE_PAGE(group, page_id) \
    (UINT32_C(0x80000000) | (((uint32_t)(group) & 0xffu) << 16) | ((uint32_t)(page_id) & 0xffffu))
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,
    FX_Z63_MENU2_CONTROL_STATUS = 4u,
    FX_Z63_MENU2_CONTROL_LIST = 7u
};
enum {
    FX_Z63_MENU2_REGISTER = 0u,
    FX_Z63_MENU2_UPDATE = 1u,
    FX_Z63_MENU2_UNREGISTER = 2u,
    FX_Z63_MENU2_EVENT = 4u,
    FX_Z63_MENU2_LIST_SET = 5u
};
#define FX_Z63_MENU2_LIST_LABEL_UTF16 24u
#define FX_Z63_MENU2_LIST_CHUNK 12u
typedef struct {
    uint32_t handle, total, offset, count, selected, reserved;
    uint16_t labels[FX_Z63_MENU2_LIST_CHUNK][FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListChunk;
_Static_assert(sizeof(FxZ63Menu2ListChunk) == 600u, "Z63 menu2 list ABI");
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
    FX_Z63_GATE_SET = 1u,
    FX_Z63_GATE_LOOKUP = 16u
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

#endif
