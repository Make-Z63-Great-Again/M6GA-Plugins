#include <assert.h>
#include "../src/module.c"

int main(void) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    assert(fenestra_module_entry(&api.base) == 0);
    assert(ex.request.arg[0] == FX_BIND_OPEN && ex.request.arg[1] == 2);
    ex.reply.sequence = ex.request.sequence;
    ex.reply.result = FX_CAPABILITY;
    assert(fenestra_module_entry(&api.base) == 0);
    unsigned controls = 0;
    for (unsigned i = 0; i < 16; ++i) {
        api.time_ms += 500;
        assert(fenestra_module_entry(&api.base) == 0);
        assert(!binding && !enabled);
        if (ex.request.sequence == ex.reply.sequence) continue;
        assert(ex.request.operation == FX_S_UI);
        ++controls;
        ex.reply.sequence = ex.request.sequence;
        ex.reply.result = FX_OK;
    }
    assert(controls == 2);
    api.event = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0 && ex.reply.sequence + 1 == ex.request.sequence);
    assert(ex.request.operation == FX_S_EVENT && !enabled && !job_active && !wr_active);
    ex.reply.sequence = ex.request.sequence;
    ex.reply.result = FX_OK;
    ex.reply.value[0] = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0 && ex.request.operation == FX_S_EVENT);
    assert(ex.reply.sequence + 1 == ex.request.sequence);
    return 0;
}
