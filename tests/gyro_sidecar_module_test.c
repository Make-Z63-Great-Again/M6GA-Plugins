/* gyro_sidecar against stand-ins for the gate, menu, card and motion services:
 * it has to finish its start-up, read the status and follow the switch. */
#include "menu2_fake_host.h"

#include <stdio.h>

#define GATE_BINDING UINT64_C(0x2222)
#define CARD_BINDING UINT64_C(0x3333)
#define MOTION_BINDING UINT64_C(0x4444)
#define FEATURE_ID 5u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on, gate_sets, gate_saves;
static uint32_t card_opens, motion_opens, motion_closes, status_calls;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static void answer(void) {
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof(a));
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        a.result = (uint32_t)FX_OK;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
        if (strcmp(name, FX_Z63_GATE_BINDING) == 0) {
            a.value[0] = GATE_BINDING;
        } else if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
            a.value[0] = FAKE_MENU_BINDING;
        } else if (strcmp(name, "card.files") == 0) {
            a.value[0] = CARD_BINDING;
            ++card_opens;
        } else if (strcmp(name, "camera.motion.gyro") == 0 && gate_on) {
            a.value[0] = MOTION_BINDING;
            ++motion_opens;
        } else {
            a.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[1] == MOTION_BINDING) ++motion_closes;
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == GATE_BINDING) {
        FxZ63GateRequest gate;
        memcpy(&gate, q->data, sizeof(gate));
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == FX_Z63_GATE_GET) {
            a.value[0] = gate_on;
        } else if (q->arg[2] == FX_Z63_GATE_LOOKUP) {
            a.value[0] = FEATURE_ID;
        } else if (q->arg[2] == FX_Z63_GATE_SET) {
            gate_on = gate.value;
            ++gate_sets;
        } else {
            ++gate_saves;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == MOTION_BINDING) {
        ++status_calls;
        a.result = (uint32_t)FX_OK;
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == CARD_BINDING) {
        a.result = (uint32_t)FX_OK;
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

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.owner = 7u;
    api.generation = 1u;
    api.time_ms = 1000u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_FILES | FX_SDK_MENU | FX_SDK_BINDING;

    /* Off: one card request, and no motion service. */
    run(5000u);
    CHECK(card_opens == 1u && motion_opens == 0u && status_calls == 0u);

    /* On: the status is read, and nothing is opened again and again. */
    gate_on = 1u;
    run(20000u);
    CHECK(card_opens == 1u && motion_opens == 1u && status_calls >= 1u);

    /* Off again: the motion service is given back. */
    gate_on = 0u;
    run(5000u);
    CHECK(motion_closes == 1u);

    /* STOP closes the services and leaves the user's switch alone. */
    gate_on = 1u;
    run(20000u);
    CHECK(motion_opens == 2u);
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
    CHECK(motion_closes == 2u && gate_on == 1u && gate_sets == 0u && gate_saves == 0u);

    printf("%s gyro_sidecar module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
