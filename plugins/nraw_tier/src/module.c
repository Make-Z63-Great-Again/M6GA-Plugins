/*
 * nraw_tier module entry placeholder.
 *
 * Tier mapping, budget caps, remaining-time row scaling and WLM menu/config
 * rules live in nraw_tier_policy.c. The adapter wiring z63.nraw.tier,
 * camera.video.codec_nraw, camera.sensor.window, card.files and the UI lands
 * with stage-3 port work; this entry keeps the manifest buildable without
 * firmware addresses or route assembly.
 */

#include "fenestra_sdk.h"
#include "nraw_tier_policy.h"

int fenestra_module_entry(const FxModuleServices *base)
{
    const char *binding = NRAW_TIER_BINDING;
    const char *config_path = NRAW_TIER_CONFIG_PATH;
    (void)base;
    (void)binding;
    (void)config_path;
    return 0;
}
