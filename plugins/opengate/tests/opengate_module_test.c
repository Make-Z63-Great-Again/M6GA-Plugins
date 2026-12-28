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
    uint32_t enabled = 0, published = 0, closes = 0, revision = 9, events = 0;
    uint32_t opens = 0, stale = 0, busy = 0;
    for (uint32_t i = 0; i < 800; ++i) {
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
            else {
                assert(enabled && !strcmp(name, FX_Z63_OPENGATE_BINDING));
                assert(q->arg[1] == 2u);
                assert(opens == closes);
                ++opens;
                r.value[0] = 3u;
            }
        } else if (q->arg[0] == FX_BIND_CLOSE) {
            assert(q->arg[1] == 3u);
            ++closes;
        } else if (q->arg[1] == 1u) {
            if (op == FX_Z63_GATE_LOOKUP) {
                assert(!strcmp((const char *)q->data, "nraw_opengate"));
                if (i < 10) r.result = FX_EMPTY;
                else r.value[0] = 30u; /* Z63_FEATURE_NRAW_OPENGATE */
            } else if (op == FX_Z63_GATE_GET) r.value[0] = enabled;
            else if (op == FX_Z63_GATE_SET) {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(g.id_code == 30u && g.value <= 1u);
                enabled = g.value;
            } else assert(op == FX_Z63_GATE_PERSIST);
        } else if (q->arg[1] == 2u) {
            if ((op >> 8) == 3u) {
                assert(0 && "opengate must not register extra menu3 bindings or page hooks");
            } else if (op == 512u + FX_Z63_MENU2_REGISTER) r.value[0] = 4u;
            else if (op == 512u + FX_Z63_MENU2_EVENT) {
                if (published == 2u) {
                    api.event = FX_EVENT_STOP;
                    assert(fenestra_module_entry(&api.base) == 0);
                    assert(q->sequence == r.sequence); /* no overwrite before the reply */
                    r.result = FX_EMPTY;
                } else if (!events || (published == 1u && events == 1u) || (closes == 3u && events == 2u)) {
                    FxZ63Menu2Event ev = {4u, 1u, ++events & 1u, 0u};
                    memcpy(r.data, &ev, sizeof(ev));
                    r.bytes = sizeof(ev);
                } else r.result = FX_EMPTY;
            } else assert(op == 512u + FX_Z63_MENU2_UPDATE);
        } else if (op == FX_Z63_OPENGATE_STATUS) {
            FxZ63OpenGateStatus status = {.revision = revision};
            if (opens == 1u) status.reserved = 1u;
            else if (!busy) { r.result = FX_BUSY; busy = 1u; }
            memcpy(r.data, &status, sizeof(status));
            r.bytes = sizeof(status);
        } else {
            FxZ63OpenGatePolicySet set;
            assert(op == FX_Z63_OPENGATE_POLICY && q->bytes == sizeof(set));
            memcpy(&set, q->data, sizeof(set));
            assert(enabled && set.expected_revision == revision);
            assert(opens > 1u); /* malformed status must close before publishing */
            assert(!set.p.rate_h265_mask && !set.p.rate_p422_6k_mask && !set.p.rate_p422_4k_mask);
            assert(set.p.rate_nraw_6k_mask == 0x1c0u && set.p.rate_nraw_4k_mask == 0x1c0u);
            for (uint32_t j = 0; j < 6u; ++j) {
                const FxZ63OpenGateRowMap *m = &set.p.frame_maps[j];
                assert(j < set.p.frame_map_count && m->index == (j < 3u ? 70u : 82u) + j % 3u);
                assert(m->twin_index == m->index + 5u);
                assert(m->expected_id == (j < 3u ? 0x3192u : 0x3199u) + j % 3u);
                assert(m->twin_id == (j < 3u ? 0x3203u : 0x3208u) + j % 3u);
            }
            assert(set.p.rate_praw_6k_mask == 0x180u && set.p.rate_praw_4k_mask == 0x1c0u);
            if (!stale) {
                stale = 1u;
                r.result = FX_STALE;
                ++revision;
            } else if (opens == 2u) {
                r.value[0] = revision; /* a false OK must also release the binding */
            } else {
                ++published;
                r.value[0] = ++revision;
            }
        }
        ex.reply = r;
    }
    assert(busy && stale && events == 3u && published == 2u && opens == 4u && closes == opens);
    return 0;
}
