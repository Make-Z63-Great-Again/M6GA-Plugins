/* nlog_nr against stand-ins for z63.gate, z63.tone, z63.log_curve and
 * z63.nlog_nr: who owns the camera's noise reduction level, and when. */
#include "menu2_fake_host.h"
#include "nlog_nr_policy.h"

#include <stdio.h>

#define GATE_BINDING UINT64_C(0x2222)
#define TONE_BINDING UINT64_C(0x3333)
#define LOG_BINDING UINT64_C(0x4444)
#define NR_BINDING UINT64_C(0x5555)
#define FEATURE_ID 18u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on = 1u, level, writes, wanted, tone_after_gate = 1u;
static FxZ63NlogNrPlan plan;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static uint32_t call(const FxServiceRequest *q, FxServiceReply *a) {
    uint32_t op = (uint32_t)q->arg[2];
    if (q->arg[1] == GATE_BINDING) {
        FxZ63GateRequest gate;
        memcpy(&gate, q->data, sizeof(gate));
        if (op != FX_Z63_GATE_GET && op != FX_Z63_GATE_LOOKUP) return FX_OK;
        a->value[0] = op == FX_Z63_GATE_GET ? gate_on : FEATURE_ID;
        return FX_OK;
    }
    if (q->arg[1] == TONE_BINDING) {
        struct { uint32_t key, value; } tone;
        if (!gate_on && !tone_after_gate) return FX_CAPABILITY;
        memcpy(&tone, q->data, sizeof(tone));
        if (tone.key != FX_Z63_TONE_KEY_NLOG_NR_LEVEL) return FX_CAPABILITY;
        if (op == FX_Z63_TONE_SET) {
            level = tone.value;
            ++writes;
        }
        memcpy(a->data, &level, sizeof(level));
        a->bytes = 4u;
        return FX_OK;
    }
    if (q->arg[1] == LOG_BINDING) return FX_OK; /* N-Log */
    if (q->arg[1] == NR_BINDING) {
        if (op == FX_Z63_NLOG_NR_CONFIGURE) {
            memcpy(&plan, q->data, sizeof(plan));
            return FX_OK;
        }
        if (op == FX_Z63_NLOG_NR_TAKE_REQUEST) {
            if (wanted == UINT32_MAX) return FX_EMPTY;
            a->value[0] = wanted;
            wanted = UINT32_MAX;
            return FX_OK;
        }
    }
    return FX_ARGUMENT;
}

static void answer(void) {
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof(a));
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        a.value[0] = strcmp(name, FX_Z63_MENU_BINDING) == 0 ? FAKE_MENU_BINDING :
                     strcmp(name, FX_Z63_GATE_BINDING) == 0 ? GATE_BINDING :
                     strcmp(name, FX_Z63_TONE_BINDING) == 0 ? TONE_BINDING :
                     strcmp(name, FX_Z63_LOG_CURVE_BINDING) == 0 ? LOG_BINDING :
                     strcmp(name, FX_Z63_NLOG_NR_BINDING) == 0 ? NR_BINDING : 0u;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
        a.result = (uint32_t)(a.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM) {
        a.result = call(q, &a);
    }
    exchange.reply = a;
}

static void run(uint32_t ms) {
    for (uint32_t i = 0u; i < ms; i += 10u) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += 10u;
    }
}

/* A fresh start: the camera is at `start`, the plugin sets `tier`. */
static void start(uint32_t start_level, uint32_t tier) {
    ++api.generation;
    memset(&menu, 0, sizeof(menu));
    memset(&plan, 0, sizeof(plan));
    api.event = 0u;
    gate_on = 1u;
    level = start_level;
    wanted = tier;
    run(6000u);
    writes = 0u;
    CHECK(level == tier);
    CHECK(plan.active == 1u && plan.mirror_level == tier);
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.owner = 7u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    /* The user picks another level in the camera menu: it stays, and it is
     * also what is there after the switch goes off. */
    start(NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);
    CHECK(plan.rollback_valid == 1u && plan.rollback_level == NLOG_NR_TIER_LOW);
    level = NLOG_NR_TIER_NORMAL;
    run(6000u);
    CHECK(level == NLOG_NR_TIER_NORMAL && writes == 0u);
    CHECK(plan.mirror_level == NLOG_NR_TIER_NORMAL && plan.rollback_valid == 0u);
    gate_on = 0u;
    run(3000u);
    CHECK(level == NLOG_NR_TIER_NORMAL && writes == 0u);

    /* Untouched: the old level comes back once. */
    start(NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);
    gate_on = 0u;
    run(3000u);
    CHECK(level == NLOG_NR_TIER_LOW && writes == 1u);

    /* Changed by hand just before the end, before the next look at it. */
    start(NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);
    level = NLOG_NR_TIER_NORMAL;
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
    CHECK(level == NLOG_NR_TIER_NORMAL && writes == 0u);

    /* The camera refuses the level: the stop gives up instead of hanging. */
    start(NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);
    gate_on = 0u;
    tone_after_gate = 0u;
    run(3000u);
    CHECK(writes == 0u);
    tone_after_gate = 1u;
    gate_on = 1u;
    run(3000u);
    CHECK(level == NLOG_NR_TIER_HIGH && plan.active == 1u);

    printf("%s nlog_nr module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
