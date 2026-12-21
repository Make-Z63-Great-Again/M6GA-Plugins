/*
 * photo_enhance module entry placeholder.
 *
 * Pure policies copied from the six Fenestra photo modules live in
 * photo_enhance_policy.c. SDK service adapters, preimage checks, write
 * verification, locks, snapshots and all file I/O remain Port-side.
 */

#include "fenestra_sdk.h"
#include "photo_enhance_policy.h"

static const char *const photo_enhance_services[] = {
    "camera.photo.color",
    "camera.photo.enhance",
    "card.files",
    "z63.gate",
    "z63.menu",
};

int fenestra_module_entry(const FxModuleServices *sdk)
{
    (void)sdk;
    (void)photo_enhance_services;
    (void)PE_PHOTO_FULL_WIDTH;
    return PE_OK;
}
