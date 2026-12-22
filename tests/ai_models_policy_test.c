#include "ai_models_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    assert(ai_subject_slot(FX_Z63_AI_PEOPLE) == (int)FX_Z63_AI_SLOT_PEOPLE);
    assert(ai_subject_slot(FX_Z63_AI_BIRD) == (int)FX_Z63_AI_SLOT_BIRD);
    assert(ai_subject_slot(FX_Z63_AI_AUTO) < 0);
    assert(ai_subject_slot(FX_Z63_AI_OFF) < 0);
    assert(ai_next_variant(FX_Z63_AI_SLOT_PEOPLE, 0u) == FX_Z63_AI_VARIANT_OPT);
    assert(ai_next_variant(FX_Z63_AI_SLOT_PEOPLE, FX_Z63_AI_VARIANT_OPT) == 0u);
    assert(ai_next_variant(FX_Z63_AI_SLOT_BIRD, 0u) == FX_Z63_AI_VARIANT_BIRD_V2);
    assert(ai_next_variant(FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4) == 0u);
    FxZ63AiApply req;
    assert(ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4, 0));
    assert(req.version == 4u && req.payload_crc == 9u);
    assert(strcmp(req.path, "A:\\FENESTRA\\MODELS\\P744_V4.BIN") == 0);
    assert(ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4, 1));
    assert(strcmp(req.path, "A:\\FENESTRA\\MODELS\\TEST744.BIN") == 0);
    assert(!ai_build_apply(&req, FX_Z63_AI_SLOT_PEOPLE, FX_Z63_AI_VARIANT_STOCK, 0));
    FxZ63AiSpec bird = {
        .slot = FX_Z63_AI_SLOT_BIRD,
        .stock_crc = 1u, .opt_crc = 2u, .alt_crc = 3u,
        .v3_cal_crc = 4u, .v4_crc = 5u,
    };
    assert(ai_classify_slot_crc(&bird, 1u) == FX_Z63_AI_VARIANT_STOCK);
    assert(ai_classify_slot_crc(&bird, 2u) == FX_Z63_AI_VARIANT_BIRD_V2);
    assert(ai_classify_slot_crc(&bird, 3u) == FX_Z63_AI_VARIANT_BIRD_V3);
    assert(ai_classify_slot_crc(&bird, 4u) == FX_Z63_AI_VARIANT_BIRD_V3_CAL);
    assert(ai_classify_slot_crc(&bird, 5u) == FX_Z63_AI_VARIANT_BIRD_V4);
    assert(ai_classify_slot_crc(&bird, 99u) == FX_Z63_AI_VARIANT_COUNT);
    FxZ63AiSpec people = {
        .slot = FX_Z63_AI_SLOT_PEOPLE,
        .stock_crc = 10u, .opt_crc = 20u,
    };
    assert(ai_classify_slot_crc(&people, 10u) == FX_Z63_AI_VARIANT_STOCK);
    assert(ai_classify_slot_crc(&people, 20u) == FX_Z63_AI_VARIANT_OPT);
    assert(ai_classify_slot_crc(&people, 99u) == FX_Z63_AI_VARIANT_COUNT);
    assert(ai_classify_slot_crc(0, 1u) == FX_Z63_AI_VARIANT_COUNT);
    puts("PASS ai model policy");
    return 0;
}
