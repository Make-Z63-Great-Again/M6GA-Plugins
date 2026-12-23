/* desqueeze against stand-ins for z63.menu v2, z63.gate and
 * camera.video.desqueeze: which rows reach the Port, and when. */
#include "menu2_fake_host.h"
#include "desqueeze_policy.h"

#include <stdio.h>

#define GATE_BINDING UINT64_C(0x2222)
#define VIEW_BINDING UINT64_C(0x3333)
#define FEATURE_ID 23u
#define ROW "desq.ratio"

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on, view_open = 1u, view_refuse;
static uint32_t rows, sets, clears, view_calls, unexpected;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        } else {                                                          \
            printf("PASS line %u\n", (unsigned)__LINE__);                 \
        }                                                                 \
    } while (0)

static void view_call(const FxServiceRequest *request, FxServiceReply *reply) {
    ++view_calls;
    if (!gate_on) {
        reply->result = (uint32_t)FX_CAPABILITY;
    } else if (view_refuse) {
        reply->result = (uint32_t)FX_BUSY;
    } else if (request->arg[2] == FX_Z63_DESQUEEZE_SET && request->bytes == 4u) {
        memcpy(&rows, request->data, sizeof(rows));
        ++sets;
        reply->result = (uint32_t)FX_OK;
    } else if (request->arg[2] == FX_Z63_DESQUEEZE_CLEAR && !request->bytes) {
        rows = 0u;
        ++clears;
        reply->result = (uint32_t)FX_OK;
    }
}

static void answer(void) {
    const FxServiceRequest *request = &exchange.request;
    FxServiceReply reply;
    if (request->sequence == exchange.reply.sequence) return;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    reply.result = (uint32_t)FX_ARGUMENT;
    if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (strcmp(name, FX_Z63_MENU_BINDING) == 0)
            reply.value[0] = FAKE_MENU_BINDING;
        else if (strcmp(name, FX_Z63_GATE_BINDING) == 0)
            reply.value[0] = GATE_BINDING;
        else if (strcmp(name, FX_Z63_DESQUEEZE_BINDING) == 0 && view_open &&
                 request->arg[1] == FX_Z63_DESQUEEZE_VERSION)
            reply.value[0] = VIEW_BINDING;
        reply.result = (uint32_t)(reply.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == FAKE_MENU_BINDING) {
            fake_menu_call(&menu, request, &reply);
        } else if (request->arg[1] == VIEW_BINDING) {
            view_call(request, &reply);
        } else if (request->arg[1] == GATE_BINDING) {
            FxZ63GateRequest gate;
            memcpy(&gate, request->data, sizeof(gate));
            if (request->arg[2] == FX_Z63_GATE_GET && gate.id_code == FEATURE_ID) {
                reply.value[0] = gate_on;
                reply.result = (uint32_t)FX_OK;
            }
        }
    }
    if (reply.result == (uint32_t)FX_ARGUMENT) ++unexpected;
    exchange.reply = reply;
}

static void run(uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks; ++i) {
        if (fenestra_module_entry(&api.base) != 0) ++unexpected;
        answer();
        api.time_ms += 10u;
    }
}

static void restart(void) {
    memset(&exchange, 0, sizeof(exchange));
    memset(&menu, 0, sizeof(menu));
    ++api.generation;
    gate_on = view_refuse = rows = sets = clears = view_calls = 0u;
    view_open = 1u;
}

static uint32_t packed(uint32_t y0, uint32_t y1, uint32_t open_y0, uint32_t open_y1) {
    return (y0 >> 1) | ((y1 >> 1) << 7) | ((open_y0 >> 1) << 16) | ((open_y1 >> 1) << 23);
}

static const FxZ63Menu2Row *shown(void) {
    static const FxZ63Menu2Row none;
    const FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, ROW));
    return row ? row : &none;
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;

    /* Switch off: a locked "off" row and no request to the view service. */
    restart();
    run(60u);
    CHECK(menu.live_count == 1u && shown()->visible == 1u);
    CHECK(shown()->value == 0u && shown()->enabled == 0u && view_calls == 0u);

    /* Switch on: the row shows the ratio that is really applied. */
    gate_on = 1u;
    run(60u);
    CHECK(sets == 1u && rows != 0u);
    CHECK(shown()->value == 1u && shown()->enabled == 1u);
    uint32_t first = rows;

    /* Each choice reaches the Port once. */
    CHECK(fake_menu_press(&menu, ROW, 3u));
    run(60u);
    CHECK(sets == 2u && rows == packed(198u, 486u, 170u, 510u) && shown()->value == 3u);
    CHECK(fake_menu_press(&menu, ROW, 2u));
    run(60u);
    CHECK(sets == 3u && rows == packed(150u, 534u, 114u, 568u) && shown()->value == 2u);
    CHECK(fake_menu_press(&menu, ROW, 0u));
    run(60u);
    CHECK(clears == 1u && rows == 0u && shown()->value == 0u && shown()->enabled == 1u);
    CHECK(fake_menu_press(&menu, ROW, 1u));
    run(60u);
    CHECK(sets == 4u && rows == first);

    /* A refused request is repeated, and the menu stays alive meanwhile. */
    view_refuse = 1u;
    CHECK(fake_menu_press(&menu, ROW, 3u));
    run(60u);
    CHECK(rows == first && shown()->value == 3u);
    view_refuse = 0u;
    run(60u);
    CHECK(rows == packed(198u, 486u, 170u, 510u) && sets == 5u);

    /* Switch off and on again: the choice is kept. */
    gate_on = 0u;
    run(60u);
    CHECK(shown()->value == 0u && shown()->enabled == 0u);
    gate_on = 1u;
    run(60u);
    CHECK(shown()->value == 3u && rows == packed(198u, 486u, 170u, 510u));

    /* No view service: never pretend that a ratio is active. */
    restart();
    view_open = 0u;
    gate_on = 1u;
    run(60u);
    CHECK(menu.live_count == 1u && shown()->value == 0u && shown()->enabled == 0u);
    CHECK(view_calls == 0u);

    /* STOP gives the picture back and leaves the user's switch alone: any
     * call that changes or saves it would be counted as unexpected. */
    restart();
    gate_on = 1u;
    run(60u);
    CHECK(rows != 0u);
    api.event = FX_EVENT_STOP;
    run(1u);
    api.event = 0u;
    run(20u);
    CHECK(rows == 0u && clears == 1u && gate_on == 1u && menu.live_count == 0u);

    CHECK(menu.bad_requests == 0u && unexpected == 0u);
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
