#include <assert.h>
#include <string.h>
#include "module.c"

int main(void)
{
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .capabilities = FX_SDK_CAPS};
    unsigned polls = 0, acks = 0;
    for (unsigned tick = 0; tick < 32; ++tick) {
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        ex.reply = (FxServiceReply){.sequence = q->sequence, .result = FX_OK};
        if (q->arg[0] == FX_BIND_OPEN) {
            ex.reply.value[0] = !strcmp((const char *)q->data, FX_Z63_CALLBACK_BINDING) ? 1 : 2;
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_POLL) {
            if (++polls == 1) ex.reply.result = FX_EMPTY;
            else if (polls <= 3) {
                ex.reply.value[0] = polls;
                ex.reply.value[1] = polls == 2 ? 99u : FX_Z63_CB_FN3_ARM;
            } else {
                assert(acks == 2);
                return 0;
            }
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_ACK) {
            FxZ63CallbackAck ack;
            memcpy(&ack, q->data, sizeof(ack));
            assert(ack.sequence == polls && ack.result != FX_OK);
            if (++acks == 1) assert(ack.result == FX_ARGUMENT);
        } else if (q->arg[1] == 2) {
            assert(polls == 3);
            if (q->arg[2] == FX_Z63_FN3_REPORT_SIZE) ex.reply.value[0] = 32;
            else if (q->arg[2] == FX_Z63_FN3_CFG_LOAD) ex.reply.result = FX_EMPTY;
            else if (q->arg[2] == FX_Z63_FN3_READ) ex.reply.result = FX_STATE;
            else assert(q->arg[2] == FX_Z63_FN3_PUBLISH_STATUS && !g.status.applied);
        }
    }
    assert(0 && "callback stalled");
}
