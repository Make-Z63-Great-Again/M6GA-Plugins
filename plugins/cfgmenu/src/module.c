/*
 * cfgmenu entry placeholder.
 *
 * Pure master/feature switch policy and the FXMC record codec live in
 * switch_policy.c and fxmc_config.c. The module adapter that binds z63.gate
 * and z63.menu, then routes confirmed arm/rollback results into the policy,
 * lands once export_sdk exposes those service bindings. No firmware addresses,
 * route assembly, or card I/O live in this plugin.
 */

#include "fenestra_sdk.h"
#include "cfgmenu_fxmc.h"
#include "cfgmenu_switch_policy.h"

static const char *const cfgmenu_services[] = {
    "z63.gate",
    "z63.menu",
};

int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)cfgmenu_services;
    return 0;
}
