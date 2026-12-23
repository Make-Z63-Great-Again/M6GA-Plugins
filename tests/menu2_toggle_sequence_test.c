/* The menu helper and a module's own client share one request numbering.
 * The service below accepts only last+1, exactly like Core. */
#include <stdio.h>
#include <string.h>
#ifdef USE_B
#include "b_menu2_toggle.h"
#define Toggle BMenu2Toggle
#define Spec BMenu2Spec
#define step bm2_step
#define waiting bm2_waiting
#else
#include "m6ga_menu2_toggle.h"
#define Toggle M6gaMenu2Toggle
#define Spec M6gaMenu2Spec
#define step mm2_step
#define waiting mm2_waiting
#endif
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static FxServiceExchange ex;
static uint32_t last, served, bad;

static void serve(void) {
    const FxServiceRequest *q = &ex.request;
    if (q->sequence == last) return;
    if (q->sequence != last + 1u) { ++bad; return; }
    last = q->sequence;
    ++served;
    memset(&ex.reply, 0, sizeof(ex.reply));
    ex.reply.sequence = last;
    ex.reply.result = FX_OK;
    if (q->arg[0] == FX_BIND_OPEN) {
        ex.reply.value[0] = 7u;
        ex.reply.value[1] = FX_BIND_DEVICE;
        ex.reply.value[2] = FX_CALL_DEVICE;
    }
}

int main(void) {
    static Toggle menu;
    static const uint16_t text[] = {'x', 0};
    const Spec spec = {"row", "gate", 1u, 0, text, text, text, text};
    FxServiceModule api;
    memset(&api, 0, sizeof(api));
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 3u;
    for (uint32_t generation = 1u; generation <= 2u; ++generation) {
        FxSdkClient own = {0u, 0u};
        FxServiceReply reply;
        uint32_t mine = 0u, menus = 0u;
        memset(&ex, 0, sizeof(ex));
        last = served = bad = 0u;
        api.exchange = &ex;
        api.generation = generation;
        api.event = FX_EVENT_TICK;
        for (uint32_t i = 0u; i < 400u; ++i) {
            api.time_ms += 50u;
            if (i % 3u) serve();                 /* some ticks have no reply yet */
            if (own.pending) {
                const uint32_t before = ex.request.sequence;
                CHECK(!step(&menu, &own, &api, &spec)); /* never submits over us */
                CHECK(ex.request.sequence == before);
                if (fx_sdk_take(&own, &api, &reply) == FX_BUSY) continue;
                ++mine;
            }
            if (step(&menu, &own, &api, &spec)) { ++menus; continue; }
            CHECK(!own.pending);
            CHECK(fx_sdk_open(&own, &api, "own", 1u) == FX_OK);
        }
        CHECK(bad == 0u);
        CHECK(mine > 50u && menus > 2u && served > mine);
        /* Stop with a menu request in flight: wait for it, then keep counting. */
        if (own.pending) { serve(); CHECK(fx_sdk_take(&own, &api, &reply) == FX_OK); }
        for (uint32_t i = 0u; i < 100u && !menu.client.pending; ++i) {
            api.time_ms += 1000u;
            (void)step(&menu, &own, &api, &spec);
        }
        CHECK(menu.client.pending);
        api.event = FX_EVENT_STOP;
        CHECK(waiting(&menu, &api));
        serve();
        CHECK(!waiting(&menu, &api));
        CHECK(fx_sdk_open(&own, &api, "own", 1u) == FX_OK);
        serve();
        CHECK(fx_sdk_take(&own, &api, &reply) == FX_OK && bad == 0u);
        /* A stop path takes several steps; it must not wait again for the
         * menu reply that its own request has replaced. */
        CHECK(!waiting(&menu, &api));
        /* The next generation leaves a stale menu request behind. */
    }
    puts("PASS menu2-toggle-sequence");
    return 0;
}
