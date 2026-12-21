/*
 * dehaze module entry placeholder.
 *
 * Pure arm/select/rollback/diagnostic/menu policy lives in
 * dehaze_policy.c. The stage-3 adapter that binds z63.dehaze, z63.gate and
 * z63.menu lands later; this entry keeps the manifest buildable without
 * firmware addresses, preimage windows or route assembly.
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"
#include "dehaze_policy.h"

static const char *const dehaze_services[] = {
    DEHAZE_BINDING,
    DEHAZE_GATE_BINDING,
    DEHAZE_MENU_BINDING,
};

int fenestra_module_entry(const FxModuleServices *services)
{
    (void)services;
    (void)dehaze_services;
    return 0;
}
