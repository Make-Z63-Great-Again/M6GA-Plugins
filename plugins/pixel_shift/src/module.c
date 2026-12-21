/*
 * pixel_shift module entry placeholder.
 *
 * Pure selection, merge-outcome, path and NEFX metadata policy lives in
 * pixel_shift_policy.c. The stage-3 adapter will query z63.gate and bind
 * camera.photo.pixel_shift; directory enumeration, decoding, merge execution,
 * card writes, snapshots and rollback remain Port service primitives.
 */

#include "fenestra_sdk.h"
#include "pixel_shift_policy.h"

static const char *const pixel_shift_services[] = {
    "camera.photo.pixel_shift",
    "z63.gate",
};

int fenestra_module_entry(const FxModuleServices *sdk)
{
    const char *binding = PXS_BINDING;
    const char *gate_id = PXS_GATE_ID;
    (void)sdk;
    (void)pixel_shift_services;
    (void)binding;
    (void)gate_id;
    return 0;
}
