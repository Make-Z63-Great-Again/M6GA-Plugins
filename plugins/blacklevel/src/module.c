/*
 * blacklevel WLM entry placeholder.
 *
 * The pure fast/slow settling policy lives in src/blacklevel_policy.c.
 * Sensor state reads, stock calls and packet emission remain in the Port
 * behind the services declared in plugin.json.
 */

#include "fenestra_sdk.h"

static const char *const blacklevel_services[] = {
    "camera.sensor.black_level",
    "z63.gate",
    "z63.menu",
};

int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)blacklevel_services;
    return 0;
}
