/*
 * photo_tools entry.
 *
 * Pure geometry / crop / Route B policy lives in photo_tools_policy.c.
 * Firmware hooks, object layouts, buffer ownership and stock continuation
 * remain Port-side and are reached through the services below.
 */

#include "fenestra_sdk.h"
#include "photo_tools_policy.h"

static const char *const photo_tools_services[] = {
    "z63.photo.tools",
    "z63.menu",
    "z63.gate",
};

int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)photo_tools_services;
    return 0;
}
