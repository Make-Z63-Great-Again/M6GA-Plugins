#include "fenestra_sdk.h"

static const char *const opengate_services[] = {
    "z63.opengate",
    "z63.menu",
    "z63.gate",
};

/* Stage-1 entry shell: the extracted policy stays inactive until the Port
 * exposes the z63.opengate service and the plugin binds menu/gate events. */
int fenestra_module_entry(const FxModuleServices *base) {
    (void)base;
    (void)opengate_services;
    return 0;
}
