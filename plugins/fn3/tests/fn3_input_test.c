/* Drive real SDK submit/take cycles. No privileged input or media is accessed. */
#include <assert.h>
#include <string.h>
#include "module.c"

static FxServiceExchange ex;
static FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
    .service_abi = FX_SERVICE_ABI, .exchange = &ex, .capabilities = FX_SDK_CAPS};
static uint32_t seq, kind, live, reads, saves, sets, acks, result, fail, probes, effects;
static uint64_t route, length;
static uint32_t payload, unavailable;
static uint32_t current[3];
static Fn3PolicyCfg file;
static FxResult load_result;

static void reset(void)
{
    memset(&g, 0, sizeof(g));
    memset(&ex, 0, sizeof(ex));
    seq = 1; kind = FX_Z63_CB_FN3_BOOT;
    live = reads = saves = sets = acks = result = fail = probes = effects = 0;
    route = UINT32_C(0x67928301); /* verified input v1 wire response */
    length = 208;
    payload = unavailable = 0;
    load_result = FX_OK;
    current[0] = 9; current[1] = 0; current[2] = 18;
    const uint32_t values[3] = {0, 24, 0};
    fn3_cfg_build(&file, 1, 2, values);
}

static void tick(void)
{
    api.time_ms += 100;
    assert(fenestra_module_entry(&api.base) == 0);
    const FxServiceRequest *q = &ex.request;
    FxServiceReply *a = &ex.reply;
    if (q->sequence == a->sequence) return;
    *a = (FxServiceReply){.sequence = q->sequence, .result = FX_OK};
    if (q->arg[0] == FX_BIND_OPEN) {
        if (!strcmp((const char *)q->data, FX_Z63_CALLBACK_BINDING)) a->value[0] = 1;
        else {
            assert(!strcmp((const char *)q->data, FX_Z63_FN3_BINDING));
            if (unavailable) a->result = FX_CAPABILITY;
            else a->value[0] = 2;
        }
        return;
    }
    if (q->arg[1] == 1) {
        if (q->arg[2] == FX_Z63_CB_POLL && kind) {
            a->value[0] = seq; a->value[1] = kind; kind = 0;
        } else if (q->arg[2] == FX_Z63_CB_ACK) {
            FxZ63CallbackAck ack;
            memcpy(&ack, q->data, sizeof(ack));
            assert(ack.sequence == seq && ack.feature == FX_Z63_CB_FN3);
            result = ack.result;
            ++acks;
        } else assert(q->arg[2] == FX_Z63_CB_ATTACH || q->arg[2] == FX_Z63_CB_POLL);
        return;
    }
    assert(q->arg[1] == 2);
    if (q->arg[2] != FX_Z63_FN3_REPORT_SIZE) ++effects;
    switch (q->arg[2]) {
    case FX_Z63_FN3_REPORT_SIZE:
        ++probes;
        a->value[0] = length; a->value[1] = route; a->bytes = payload;
        if (fail == q->arg[2]) a->result = FX_INTERRUPTED;
        break;
    case FX_Z63_FN3_CFG_LOAD:
        ++reads; a->result = load_result;
        a->bytes = sizeof(file); memcpy(a->data, &file, sizeof(file));
        break;
    case FX_Z63_FN3_SETTINGS_GET:
        assert(q->bytes == sizeof(k_keys) && !memcmp(q->data, k_keys, sizeof(k_keys)));
        for (unsigned i = 0; i < 3; ++i) a->value[i] = current[i];
        if (fail == q->arg[2]) a->result = FX_STATE;
        break;
    case FX_Z63_FN3_SETTINGS_SET: {
        FxZ63Fn3Setting entries[3];
        assert(!live && q->bytes == sizeof(entries));
        memcpy(entries, q->data, sizeof(entries));
        assert(entries[0].value == 9 && entries[1].value == 24 && entries[2].value == 18);
        ++sets;
        if (fail == q->arg[2]) a->result = FX_IO;
        else current[1] = entries[1].value;
        break;
    }
    case FX_Z63_FN3_SET_REPORT: {
        FxZ63Fn3ReportState on;
        memcpy(&on, q->data, sizeof(on));
        assert(!on.latch);
        if (on.enabled) assert(!live && sets == 1 && current[1] == 24);
        if (on.enabled && fail == q->arg[2]) a->result = FX_IO;
        else live = on.enabled;
        break;
    }
    case FX_Z63_FN3_CFG_STORE:
        ++saves;
        assert(q->bytes == sizeof(file));
        if (fail == q->arg[2]) a->result = FX_IO;
        else assert(fn3_cfg_parse(&file, q->data, q->bytes));
        break;
    case FX_Z63_FN3_PUBLISH_STATUS:
        if (fail == q->arg[2]) a->result = FX_IO;
        break;
    default: assert(0 && "input-only module must not issue layout or code writes");
    }
}

static void wait_ack(void)
{
    for (unsigned i = 0; i < 80 && acks < seq; ++i) tick();
    assert(acks == seq);
    tick();
}

int main(void)
{
    reset(); unavailable = 1; wait_ack();
    assert(result == FX_CAPABILITY && !probes && !effects);
    for (unsigned i = 0; i < 8; ++i) {
        reset();
        switch (i) {
        case 0: route = 0; break; /* old Port only returned length */
        case 1: route ^= 1; break;
        case 2: route |= UINT64_C(1) << 32; break;
        case 3: length = 8; break;
        case 4: length = 264; break;
        case 5: length = 199; break;
        case 6: payload = 1; break;
        case 7: fail = FX_Z63_FN3_REPORT_SIZE; break;
        }
        wait_ack();
        assert(result == FX_CAPABILITY && probes == 1 && !effects && !live);
        ++seq; kind = FX_Z63_CB_FN3_RESTORE; wait_ack();
        assert(result == FX_CAPABILITY && !effects);
    }
    reset(); kind = FX_Z63_CB_FN3_RESET; wait_ack();
    assert(result == FX_CAPABILITY && !probes && !effects);
    reset(); wait_ack();
    assert(live && reads == 1 && probes == 1);
    route ^= 1;
    ++seq; kind = FX_Z63_CB_FN3_ARM; wait_ack();
    assert(result == FX_CAPABILITY && !live && !g.cfg_ready && !g.applied);
    assert(reads == 1 && probes == 2);
    unsigned stopped = effects;
    for (unsigned i = 0; i < 24; ++i) tick();
    assert(stopped == effects);
    ++seq; kind = FX_Z63_CB_FN3_ROLLBACK; wait_ack();
    assert(result == FX_CAPABILITY && stopped == effects);
    reset(); load_result = FX_EMPTY; wait_ack();
    assert(!result && !live && !sets && !g.cfg_ready);
    reset(); file.crc32 ^= 1; wait_ack();
    assert(result == FX_INTEGRITY && !live && !sets);
    reset(); fn3_cfg_build(&file, 0, 0, NULL); wait_ack();
    assert(!result && !live && !sets && !g.cfg_ready);
    const unsigned failures[] = {FX_Z63_FN3_SETTINGS_GET, FX_Z63_FN3_SETTINGS_SET,
        FX_Z63_FN3_SET_REPORT, FX_Z63_FN3_PUBLISH_STATUS};
    for (unsigned i = 0; i < COUNT(failures); ++i) {
        reset(); fail = failures[i]; wait_ack();
        assert(result && !live && !g.applied && !g.cfg_ready && !g.cfg_restoring);
    }
    reset(); wait_ack();
    assert(!result && live && g.applied && g.cfg_ready && sets == 1);
    current[2] = 34;
    fail = FX_Z63_FN3_CFG_STORE;
    for (unsigned i = 0; i < 30 && !saves; ++i) tick();
    tick();
    assert(saves == 1 && g.save_rc && !g.save_count && live && file.valid_mask == 2);
    assert(g.last_settings[2] == 18 && g.cfg.valid_mask == 2);
    fail = 0;
    for (unsigned i = 0; i < 32; ++i) tick();
    assert(saves == 2 && live && g.save_count == 1 && !g.save_rc);
    assert(file.valid_mask == 6 && file.values[1] == 24 && file.values[2] == 34);
    ++seq; kind = FX_Z63_CB_FN3_RESTORE; wait_ack();
    assert(!result && !live && !g.cfg_ready && !g.applied);
    return 0;
}
