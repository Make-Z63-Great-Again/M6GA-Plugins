/*
 * video_color_lut scaffold entry.
 *
 * Stage-1 skeleton only: declares the service bindings this plugin will use
 * (z63.log_curve, z63.view_assist, z63.tone per M6GA-SPLIT-DESIGN-20261221)
 * and exports a no-op module entry. Business logic migrates in stage 3 from
 * the Fenestra z63_c201 lut3d / log_preload / view_assist_runtime sources.
 *
 * The real entry signature comes from fenestra_sdk.h in the exported SDK
 * header tree (FENESTRA_SDK_DIR); this file intentionally compiles only
 * against that header once it is present.
 */

#include "fenestra_sdk.h"

static const char *const video_color_lut_services[] = {
    "z63.log_curve",
    "z63.view_assist",
    "z63.tone",
};

/* Placeholder entry: real wiring lands with the stage-3 migration. */
int fenestra_module_entry(void *sdk)
{
    (void)sdk;
    (void)video_color_lut_services;
    return 0;
}
