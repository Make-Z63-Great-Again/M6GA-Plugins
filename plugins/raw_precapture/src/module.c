/*
 * raw_precapture module entry placeholder.
 *
 * HSFC/quality policy, strip validation, mark/keep/restore/fill decisions and
 * the 8-slot strip pin ledger live in raw_pc_policy.c / raw_pc_ring.c. The
 * adapter wiring the Port hooks and stage-3 services lands later; this entry
 * keeps the manifest buildable without firmware addresses or route assembly.
 */

#include "fenestra_sdk.h"
#include "raw_pc_policy.h"

int fenestra_module_entry(const FxModuleServices *services)
{
    const char *feature = RAW_PC_FEATURE_ID;
    (void)services;
    (void)feature;
    return 0;
}
