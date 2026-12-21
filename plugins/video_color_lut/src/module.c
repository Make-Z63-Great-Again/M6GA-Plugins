/*
 * video_color_lut entry.
 *
 * Pure business logic lives in:
 *   src/lut3d.c               .cube streaming parse, tetrahedral sample, 229-pt resample
 *   src/log_curves.c          Log3G10/S-Log3 229-pt Q15 tables, curve selection, VA decode
 *   src/log_interlock.c       tone x file interlock rules and Log label/icon selection
 *   src/view_assist_policy.c  View Assist selection/table/cache policy
 *
 * This plugin never touches firmware addresses, caves, MMU, NOR, or card I/O
 * directly. All writes and reads go through the four service bindings below:
 *   z63.log_curve   DETECT / APPLY(type, curve229_q15) / RESTORE
 *   z63.view_assist GET_TABLES / SET_TABLES(matrix, curveA, curveB) / RESTORE / INVALIDATE
 *   z63.tone        READ(key) / WRITE(key, value)
 *   z63.file        LIST(dir) / READ(path)   (LUTS folders and .cube streaming)
 *
 * Default state is off (plugin.json switch.default=false).
 */

#include "fenestra_sdk.h"

static const char *const video_color_lut_services[] = {
    "z63.log_curve",
    "z63.view_assist",
    "z63.tone",
    "z63.file",
};

/* Placeholder entry: service wiring lands once export_sdk exposes the
 * FxServiceModule binding/dispatch symbols for the four services above. */
int fenestra_module_entry(const FxModuleServices *base)
{
    (void)base;
    (void)video_color_lut_services;
    return 0;
}
