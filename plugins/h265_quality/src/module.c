#include "fenestra_sdk.h"

static const char *const h265_quality_services[] = {
    "z63.h265.quality",
};

/* Stage-1 entry shell: the extracted policy stays inactive until runtime
 * binding and UI wiring are implemented. */
int fenestra_module_entry(void *sdk) {
    (void)sdk;
    (void)h265_quality_services;
    return 0;
}
