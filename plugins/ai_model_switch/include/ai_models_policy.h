#ifndef M6GA_AI_MODELS_POLICY_H
#define M6GA_AI_MODELS_POLICY_H
#include <stdint.h>
#ifndef FENESTRA_PUBLIC_Z63_SDK_H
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
#endif
typedef struct {
    uint32_t slot,variant,version,payload_crc;
    const char *file;
    const char *legacy;
} AiVariantFile;
int ai_subject_slot(uint32_t subject);
const char *ai_subject_label(uint32_t subject);
const char *ai_slot_status_prefix(uint32_t slot);
const char *ai_slot_unavailable_hint(uint32_t slot);
int ai_models_layout_present(void);
int ai_uses_birdfind(void);
const AiVariantFile *ai_model_choice(uint32_t index);
int ai_drive_valid(char drive);
int ai_model_path_ok(const char *path);
int ai_variant_valid(uint32_t slot,uint32_t variant);
uint32_t ai_next_variant(uint32_t slot,uint32_t current);
const FxZ63AiSpec *ai_spec(uint32_t slot);
int ai_build_apply(FxZ63AiApply *out,uint32_t slot,uint32_t variant,int legacy);
int ai_build_apply_on_drive(FxZ63AiApply *out,uint32_t slot,uint32_t variant,int legacy,char drive);
void ai_copy_specs(FxZ63AiSpec out[FX_Z63_AI_SLOT_COUNT]);
#endif
