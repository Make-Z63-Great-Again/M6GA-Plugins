/* ai_model_switch against stand-ins for the menu, callback and AI services:
 * the plugin has to stay alive after a switch, or the next one does nothing. */
#include "menu2_fake_host.h"

#include <stdio.h>

#define CALLBACK_BINDING UINT64_C(0x2222)
#define AI_BINDING UINT64_C(0x3333)

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t applies, restores, acks, callback_request;
static int stopped;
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
    if (q->arg[1] == CALLBACK_BINDING) {
        if (op == FX_Z63_CB_POLL) {
            a->value[0] = callback_request;
            callback_request = 0u;
        } else if (op == FX_Z63_CB_ACK) {
            ++acks;
        }
        return FX_OK;
    }
    if (q->arg[1] == AI_BINDING) {
        if (op == FX_Z63_AI_RESTORE_ALL) ++restores;
        if (op == FX_Z63_AI_APPLY) ++applies;
        /* What such a service may leave behind; it is not a menu event. */
        a->value[0] = 1u;
        return FX_OK;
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
                     strcmp(name, FX_Z63_CALLBACK_BINDING) == 0 ? CALLBACK_BINDING :
                     strcmp(name, FX_Z63_AI_MODEL_BINDING) == 0 ? AI_BINDING : 0u;
        a.result = (uint32_t)(a.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM) {
        a.result = call(q, &a);
    }
    exchange.reply = a;
}

/* The Port never calls an entry again once it returned something else than 0. */
static void run(uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks && !stopped; ++i) {
        stopped = fenestra_module_entry(&api.base) != 0;
        answer();
        api.time_ms += 10u;
    }
}

static uint32_t shown(void) {
    FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, "aimodels.bird"));
    return row ? row->value : UINT32_MAX;
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    run(50u);
    CHECK(!stopped && shown() == 0u && restores == 0u);

    /* Two switches and back to the stock model. */
    CHECK(fake_menu_press(&menu, "aimodels.bird", 2u));
    run(50u);
    CHECK(!stopped && applies == 1u && restores == 1u && shown() == 2u);
    CHECK(fake_menu_press(&menu, "aimodels.bird", 3u));
    run(50u);
    CHECK(!stopped && applies == 2u && restores == 2u && shown() == 3u);
    CHECK(fake_menu_press(&menu, "aimodels.bird", 0u));
    run(50u);
    CHECK(!stopped && applies == 2u && restores == 3u && shown() == 0u);

    /* The camera asks for the stock model: one answer, and it goes on. */
    callback_request = 7u;
    run(50u);
    CHECK(!stopped && acks == 1u && restores == 4u);
    CHECK(fake_menu_press(&menu, "aimodels.bird", 2u));
    run(50u);
    CHECK(!stopped && applies == 3u && shown() == 2u);

    printf("%s ai_model_switch module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
