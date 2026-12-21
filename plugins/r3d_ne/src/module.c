/*
 * r3d_ne module entry placeholder.
 *
 * Pure decisions (format hooks, state transitions, service/menu rules and the
 * card config record) live in r3d_ne_policy.c. The module adapter that submits
 * camera.video.r3d_ne and card.files requests lands with the stage-3 wiring;
 * this entry keeps the manifest buildable without firmware addresses or
 * route assembly.
 */

#include "fenestra_sdk.h"
#include "r3d_ne_policy.h"

int fenestra_module_entry(const FxModuleServices *base)
{
    const char *binding = R3D_NE_BINDING;
    const char *config_path = R3D_NE_CONFIG_PATH;
    (void)base;
    (void)binding;
    (void)config_path;
    return 0;
}
