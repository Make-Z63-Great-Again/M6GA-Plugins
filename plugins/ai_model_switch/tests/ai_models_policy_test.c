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
    assert(ai_models_layout_present() == 1);
    assert(ai_drive_valid('A') == 'A' && ai_drive_valid('a') == 'A');
    assert(ai_drive_valid('B') == 'B' && ai_drive_valid('b') == 'B');
    assert(ai_drive_valid('C') == 0);
    char bad_drive[] = "A:\\FENESTRA\\MODELS\\P754.BIN";
    bad_drive[0] = 'C';
    assert(ai_model_path_ok("A:\\FENESTRA\\MODELS\\P754.BIN"));
    assert(ai_model_path_ok("B:\\FENESTRA\\MODELS\\P754.BIN"));
    assert(ai_model_path_ok("b:\\FENESTRA\\MODELS\\P754.BIN"));
    assert(!ai_model_path_ok(bad_drive));
    assert(!ai_model_path_ok("A:\\FENESTRA\\MODELS\\..\\P754.BIN"));
    assert(!ai_model_path_ok("A:\\FENESTRA\\MODELS\\"));
    assert(!ai_model_path_ok("B:\\FENESTRA\\MODELS\\extra\\P754.BIN"));
    assert(!ai_model_path_ok("A:\\FENESTRA\\MODELS\\P754.TXT"));
    assert(!ai_model_path_ok("B:\\FENESTRA\\MODELS\\.BIN"));
    assert(strcmp(ai_slot_status_prefix(FX_Z63_AI_SLOT_AIRPLANE), "飞机(754)") == 0);
    assert(strstr(ai_slot_unavailable_hint(FX_Z63_AI_SLOT_AIRPLANE), "754") != NULL);

    FxZ63AiApply req;
    assert(ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4, 0));
    assert(req.version == 4u && req.payload_crc == 9u);
    assert(strcmp(req.path, "A:\\FENESTRA\\MODELS\\P744_V4.BIN") == 0);
    assert(ai_build_apply_on_drive(&req, FX_Z63_AI_SLOT_AIRPLANE, FX_Z63_AI_VARIANT_OPT, 0, 'b'));
    assert(strcmp(req.path, "B:\\FENESTRA\\MODELS\\P754.BIN") == 0);
    assert(!ai_build_apply_on_drive(&req, FX_Z63_AI_SLOT_AIRPLANE, FX_Z63_AI_VARIANT_OPT, 0, 'C'));
    assert(ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4, 1));
    assert(strcmp(req.path, "A:\\FENESTRA\\MODELS\\TEST744.BIN") == 0);
    assert(!ai_build_apply(&req, FX_Z63_AI_SLOT_PEOPLE, FX_Z63_AI_VARIANT_STOCK, 0));
    puts("PASS ai model policy");
    return 0;
}
