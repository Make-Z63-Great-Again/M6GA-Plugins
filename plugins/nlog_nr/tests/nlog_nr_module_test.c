#include "fenestra_z63_sdk.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

int main(void) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {0};
    api.base.abi = FX_ABI;
    api.base.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = api.generation = 1u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &ex;
    api.event = FX_EVENT_TICK;
    uint32_t level = 2u, active = 0, changed = 0, restores = 0, reads = 0, requests = 0;
    for (uint32_t i = 0; i < 600; ++i) {
        api.time_ms += 10;
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        assert(q->sequence == ex.reply.sequence + 1u);
        assert(q->operation == FX_S_PLATFORM);
        FxServiceReply r = {.sequence = q->sequence, .result = FX_OK};
        uint32_t op = (uint32_t)q->arg[2];
        if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = (const char *)q->data;
            r.value[1] = FX_BIND_DEVICE;
            r.value[2] = FX_CALL_DEVICE;
            if (!strcmp(name, FX_Z63_GATE_BINDING)) r.value[0] = 1u;
            else if (!strcmp(name, FX_Z63_MENU_BINDING)) r.value[0] = 2u;
            else if (!strcmp(name, FX_Z63_TONE_BINDING)) r.value[0] = 3u;
            else if (!strcmp(name, FX_Z63_LOG_CURVE_BINDING)) r.value[0] = 4u;
            else {
                assert(!strcmp(name, FX_Z63_NLOG_NR_BINDING) && q->arg[1] == 2u);
                r.value[0] = 5u;
            }
        } else if (q->arg[1] == 1u) {
            if (op == FX_Z63_GATE_LOOKUP) {
                assert(!strcmp((const char *)q->data, "item51.nlog_nr"));
                r.value[0] = 27u;
            } else {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(op == FX_Z63_GATE_GET && g.id_code == 27u);
                r.value[0] = 1u;
            }
        } else if (q->arg[1] == 2u) {
            if (op == 512u + FX_Z63_MENU2_REGISTER) r.value[0] = 7u;
            else {
                assert(op == 512u + FX_Z63_MENU2_EVENT);
                if (changed) {
                    api.event = FX_EVENT_STOP;
                    assert(fenestra_module_entry(&api.base) == 0);
                    assert(q->sequence == r.sequence);
                }
                r.result = FX_EMPTY;
            }
        } else if (q->arg[1] == 3u) {
            uint32_t kv[2];
            memcpy(kv, q->data, sizeof(kv));
            assert(kv[0] == FX_Z63_TONE_KEY_NLOG_NR_LEVEL);
            if (op == FX_Z63_TONE_GET) {
                if (restores) ++reads;
                memcpy(r.data, &level, sizeof(level));
                r.bytes = sizeof(level);
            } else if (kv[1] == 3u) {
                assert(active && !changed);
                level = 3u;
                ++changed;
            } else {
                assert(kv[1] == 2u && changed);
                if (++restores == 2u) level = 2u; /* first SET acknowledged but ignored */
            }
        } else if (q->arg[1] == 4u) {
            assert(op == FX_Z63_LOG_CURVE_DETECT);
            r.value[0] = FX_Z63_LOG_CURVE_NLOG;
        } else if (op == FX_Z63_NLOG_NR_CONFIGURE) {
            FxZ63NlogNrPlan plan;
            assert(q->bytes == sizeof(plan));
            memcpy(&plan, q->data, sizeof(plan));
            active = plan.active;
        } else {
            assert(op == FX_Z63_NLOG_NR_TAKE_REQUEST);
            if (!requests++) r.value[0] = 3u;
            else r.result = FX_EMPTY;
        }
        ex.reply = r;
    }
    assert(changed && restores == 2u && reads == 2u && level == 2u);
    return 0;
}
