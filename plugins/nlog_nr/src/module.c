/*
 * nlog_nr entry.
 *
 * Pure tier / interlock / apply-restore policy lives in
 * src/nlog_nr_policy.c and include/nlog_nr_policy.h. This module never holds
 * firmware addresses, frame offsets, route assembly, caves, or card I/O;
 * every read and write goes through the service bindings declared below.
 *
 *   z63.tone        READ(level, file_type) / WRITE(level)
 *   z63.log_curve   SELECTED_LOG query for the N-Log interlock
 *   z63.menu        REGISTER(row) / UNREGISTER / DISPATCH
 *   z63.gate        SET(feature, on) / GET / PERSIST / RESTORE_FACTORY
 *   z63.nlog_nr     STOCK_TONE(slot) / STOCK_LEVEL / FRAME_SET(level, enabled)
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"
#include "nlog_nr_policy.h"

static const char *const nlog_nr_services[] = {
    "z63.tone",
    "z63.log_curve",
    "z63.menu",
    "z63.gate",
    "z63.nlog_nr",
};

/* Placeholder entry: service wiring lands once export_sdk exposes the
 * binding/dispatch symbols for the five services above. */
int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)nlog_nr_services;
    return 0;
}
