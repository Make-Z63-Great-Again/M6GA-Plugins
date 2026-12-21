/*
 * prores_ctrl entry.
 *
 * Pure grade / writer / restore / menu policy lives in src/prc_policy.c and
 * include/prc_policy.h. This module never holds firmware addresses, route
 * assemblies, or card I/O; every read/write goes through the service
 * bindings declared below.
 *
 *   z63.prores  APPLY(grade) / RESTORE / ROW_BPS
 *   z63.menu    REGISTER(row) / UNREGISTER / DISPATCH
 *   z63.gate    SET(feature, on) / GET / PERSIST / RESTORE_FACTORY
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"
#include "prc_policy.h"

static const char *const prores_ctrl_services[] = {
    "z63.prores",
    "z63.menu",
    "z63.gate",
};

/* Placeholder entry: service wiring lands once export_sdk exposes the
 * FxServiceModule binding/dispatch symbols for the three services above. */
int fenestra_module_entry(const FxModuleServices *base)
{
    (void)base;
    (void)prores_ctrl_services;
    return 0;
}
