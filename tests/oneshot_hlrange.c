/* Exercise the plugin's own wire types against the Port registry in separate translation units. */
#include <assert.h>
#include <string.h>
#include "fenestra_platform.h"
#include "module.c"

extern FxResult fx_z63_menu3_call(FxPlatformOwner *, uint64_t, uint32_t, const FxServiceRequest *, FxServiceReply *);
extern int fx_z63_menu3_dispatch_row_action(uint32_t);
extern void fx_z63_menu3_detach_token(uint64_t);

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    assert(!strcmp(name, "z63.menu") && version == 1);
    *binding = 13;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data, uint32_t bytes,
                  const FxServiceReply **out) {
    static FxServiceReply reply;
    FxPlatformOwner owner = {.owner = 1, .generation = 1};
    FxServiceRequest req = {.bytes = bytes};
    if (bytes) memcpy(req.data, data, bytes);
    memset(&reply, 0, sizeof reply);
    if (out) *out = &reply;
    return fx_z63_menu3_call(&owner, binding, operation & 255u, &req, &reply);
}
int fxh_stopping(void) { return 0; }
int fxh_entry(const FxModuleServices *base, const FxhConfig *config) { (void)base; (void)config; return 0; }

int main(void) {
    int32_t value = 0;
    m3_sync(value);
    const uint32_t photo = m3_h[0], video = m3_h[1];
    assert(photo && video && photo != video);
    assert(fx_z63_menu3_dispatch_row_action(photo));
    assert(fx_z63_menu3_dispatch_row_action(photo));
    assert(m3_poll(&value) && value == 2);
    m3_sync(value);
    assert(m3_poll(&value) && value == 4);
    m3_sync(value);
    assert(!m3_poll(&value));  /* mirroring must not replay the previous user value */
    assert(m3_h[0] == photo && m3_h[1] == video);
    assert(fx_z63_menu3_dispatch_row_action(video));
    assert(m3_poll(&value) && value == 6);
    m3_sync(value);
    assert(fx_z63_menu3_dispatch_row_action(video));
    m3_close();
    assert(!fx_z63_menu3_dispatch_row_action(photo));
    m3_sync(value);
    assert(m3_h[1] != video);
    assert(!m3_poll(&value) && value == 6);  /* queued event from before disable */
    assert(fx_z63_menu3_dispatch_row_action(m3_h[0]));
    assert(m3_poll(&value) && value == 8);
    fx_z63_menu3_detach_token(m3_port);
    assert(!fx_z63_menu3_dispatch_row_action(m3_h[1]));
}
