#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H
#define FENESTRA_PUBLIC_Z63_SDK_H 1

/* Self-contained Z6III plugin wire ABI subset for ai_model_switch.
 * - camera.plugin.callback v1 aligns with M6GA-Fenestra v0.4.0-alpha.3 (z63_ext_abi.h).
 * - camera.ai.model v1 aligns with dev-all-features-20261224. */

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

/* camera.ai.model v1: plugin-owned subject/variant policy backed by the
 * Port's privileged IPU detect/apply/restore primitives. The plugin supplies
 * the selected spec and expected model metadata; no model weights cross this
 * ABI. Paths are bounded card-relative names below FENESTRA\\MODELS\\. */
#define FX_Z63_AI_MODEL_BINDING "camera.ai.model"
#define FX_Z63_AI_MODEL_VERSION 1u
enum { FX_Z63_AI_STATUS=0u, FX_Z63_AI_DETECT=1u, FX_Z63_AI_APPLY=2u,
       FX_Z63_AI_RESTORE=3u, FX_Z63_AI_RESTORE_ALL=4u, FX_Z63_AI_PUBLISH=5u };
enum { FX_Z63_AI_AUTO=0u, FX_Z63_AI_PEOPLE, FX_Z63_AI_ANIMAL,
       FX_Z63_AI_BIRD, FX_Z63_AI_VEHICLE, FX_Z63_AI_AIRPLANE,
       FX_Z63_AI_OFF, FX_Z63_AI_SUBJECT_COUNT };
enum { FX_Z63_AI_SLOT_PEOPLE=0u, FX_Z63_AI_SLOT_ANIMAL, FX_Z63_AI_SLOT_BIRD,
       FX_Z63_AI_SLOT_VEHICLE, FX_Z63_AI_SLOT_AIRPLANE, FX_Z63_AI_SLOT_COUNT };
enum { FX_Z63_AI_VARIANT_STOCK=0u, FX_Z63_AI_VARIANT_OPT,
       FX_Z63_AI_VARIANT_BIRD_V2, FX_Z63_AI_VARIANT_BIRD_V3,
       FX_Z63_AI_VARIANT_BIRD_V3_CAL, FX_Z63_AI_VARIANT_BIRD_V4,
       FX_Z63_AI_VARIANT_COUNT };
typedef struct {
    uint64_t stock_va;
    uint32_t slot,model_id,hoff,plen;
    uint32_t stock_crc,opt_crc,alt_crc,v3_cal_crc,v4_crc,reserved;
} FxZ63AiSpec;
typedef struct {
    FxZ63AiSpec spec;
    uint32_t variant,version,payload_crc,reserved;
    char path[64];
} FxZ63AiApply;
typedef struct { uint32_t count,reserved; FxZ63AiSpec specs[FX_Z63_AI_SLOT_COUNT]; } FxZ63AiRestoreAll;
typedef struct {
    uint32_t subject,variants[FX_Z63_AI_SLOT_COUNT];
    uint32_t active_mask,last_result,last_detail,reserved;
} FxZ63AiMirror;
typedef struct {
    uint32_t revision,pool_id,pool_bytes,used_bytes;
    uint32_t active_slot,state,last_result,detail;
} FxZ63AiStatus;
_Static_assert(sizeof(FxZ63AiSpec)==48u,"Z63 AI spec ABI");
_Static_assert(sizeof(FxZ63AiApply)==128u,"Z63 AI apply ABI");
_Static_assert(sizeof(FxZ63AiRestoreAll)==248u,"Z63 AI restore-all ABI");
_Static_assert(sizeof(FxZ63AiMirror)==40u,"Z63 AI mirror ABI");
_Static_assert(sizeof(FxZ63AiStatus)==32u,"Z63 AI status ABI");
static inline FxResult fx_sdk_z63_ai_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_ai_detect(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *spec) {
    if(!spec)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_DETECT,0u,spec,sizeof(*spec));
}
static inline FxResult fx_sdk_z63_ai_apply(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiApply *request) {
    if(!request)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_APPLY,0u,request,sizeof(*request));
}
static inline FxResult fx_sdk_z63_ai_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *spec) {
    if(!spec)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_RESTORE,0u,spec,sizeof(*spec));
}
static inline FxResult fx_sdk_z63_ai_restore_all(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *specs,uint32_t count) {
    if(!specs || !count || count>FX_Z63_AI_SLOT_COUNT)return FX_ARGUMENT;
    FxZ63AiRestoreAll request;
    {
        uint8_t *zero=(uint8_t *)&request;
        for(uint32_t i=0;i<sizeof(request);++i)zero[i]=0u;
    }
    request.count=count;
    for(uint32_t i=0;i<count;++i) {
        const uint8_t *p=(const uint8_t *)(specs+i);
        uint8_t *d=(uint8_t *)(request.specs+i);
        for(uint32_t j=0;j<sizeof(FxZ63AiSpec);++j)d[j]=p[j];
    }
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_RESTORE_ALL,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_ai_publish(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiMirror *mirror) {
    if(!mirror)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_PUBLISH,0u,mirror,sizeof(*mirror));
}

/* --- z63.menu v2 (Extensions switch and native AF list) --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
#define FX_Z63_MENU2_LIST_LABEL_UTF16 24u
#define FX_Z63_MENU2_LIST_CHUNK 12u
enum {
    FX_Z63_MENU_PLACE_CAT_PHOTO = 1u,
    FX_Z63_MENU_PLACE_CAT_VIDEO,
    FX_Z63_MENU_PLACE_CAT_FOCUS,
    FX_Z63_MENU_PLACE_CAT_SYSTEM,
    FX_Z63_MENU_PLACE_NATIVE_AF_ROW = 17u,
    FX_Z63_MENU_PLACE_CAT_ASSIST = 18u,
    FX_Z63_MENU_PLACE_CAT_DEBUG = 19u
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
typedef struct {
    uint32_t handle, total, offset, count, selected, reserved;
    uint16_t labels[FX_Z63_MENU2_LIST_CHUNK][FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListChunk;
_Static_assert(sizeof(FxZ63Menu2ListChunk) == 600u, "Z63 menu2 list ABI");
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
static inline FxResult fx_sdk_z63_menu2_take_event(FxServiceReply *reply, FxZ63Menu2Event *out) {
    if (!reply || !out) return FX_ARGUMENT;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof(*out)) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = reply->data[i];
    return FX_OK;
}

#endif
