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
    puts("PASS ai model policy");
    return 0;
}
