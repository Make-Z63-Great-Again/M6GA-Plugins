/*
 * desqueeze module entry placeholder.
 *
 * Pure aspect-ratio / fit / remap policy lives in src/desqueeze_policy.c and
 * include/desqueeze_policy.h. This module never holds firmware addresses,
 * route assemblies, or card I/O; the future adapter reads the view state
 * through the service bindings declared below:
 *
 *   z63.menu  REGISTER(row) / UNREGISTER / DISPATCH
 *   z63.gate  SET(feature, on) / GET / PERSIST / RESTORE_FACTORY
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"
#include "desqueeze_policy.h"

static const char *const desqueeze_services[] = {
    "z63.menu",
    "z63.gate",
};

/* Placeholder entry: real wiring lands with the stage-3 migration. */
int fenestra_module_entry(const FxModuleServices *base)
{
    (void)base;
    (void)desqueeze_services;
    return 0;
}
