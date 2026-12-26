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

#endif
