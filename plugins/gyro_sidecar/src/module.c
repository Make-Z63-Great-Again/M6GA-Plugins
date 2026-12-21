/*
 * gyro_sidecar entry.
 *
 * Pure .gcsv path/format, capture lifecycle, branch-route validation and
 * status-page policy live in src/gyro_sidecar_policy.c and
 * include/gyro_sidecar_policy.h. This module never holds firmware
 * addresses, route assembly, atomics, seqlocks, caves, or card I/O; the
 * Port adapter feeds observations in and executes decisions through:
 *
 *   camera.motion.gyro  open/status binding and hook arming state
 *   card.files          sidecar temp open/write/close/remove/rename
 *   z63.menu            gyro export page, switch row and events
 *   z63.gate            feature gate and APP_READY admission
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"
#include "gyro_sidecar_policy.h"

static const char *const gyro_sidecar_services[] = {
    "camera.motion.gyro",
    "card.files",
    "z63.menu",
    "z63.gate",
};

/* Placeholder entry: service wiring lands once export_sdk exposes the
 * binding/dispatch symbols for the four services above. */
int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)gyro_sidecar_services;
    return 0;
}
