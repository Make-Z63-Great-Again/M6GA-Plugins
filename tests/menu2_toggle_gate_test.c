/* A toggle row shows the saved switch also when the plugin starts before the
 * Port has loaded it, or when the switch changes without the row. */
#include <stdio.h>
#include <string.h>
#include "m6ga_menu2_toggle.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static FxServiceExchange ex;
static uint32_t last, gate_on, gate_loaded, gate_sets, persists, row_value, row_made, press;

static void serve(void) {
    const FxServiceRequest *q = &ex.request;
    FxServiceReply *r = &ex.reply;
    if (q->sequence == last) return;
    last = q->sequence;
    memset(r, 0, sizeof(*r));
    r->sequence = last;
    r->result = FX_OK;
    if (q->arg[0] == FX_BIND_OPEN) {
        const int gate = !strcmp((const char *)q->data, FX_Z63_GATE_BINDING);
        r->value[0] = gate ? 7u : 8u;
        r->value[1] = FX_BIND_DEVICE;
        r->value[2] = FX_CALL_DEVICE;
        return;
    }
    const uint32_t op = (uint32_t)q->arg[2];
    if (q->arg[1] == 7u) {
        FxZ63GateRequest g;
        memcpy(&g, q->data, sizeof(g));
        if (op == FX_Z63_GATE_LOOKUP) r->value[0] = 35u;
        else if (op == FX_Z63_GATE_GET) {
            if (gate_loaded) r->value[0] = gate_on;
            else r->result = (uint32_t)FX_STATE;
        } else if (op == FX_Z63_GATE_SET) { gate_on = g.value; ++gate_sets; }
        else if (op == FX_Z63_GATE_PERSIST) ++persists;
        return;
    }
    const uint32_t menu_op = op - FX_Z63_MENU2_VERSION * 256u;
    if (menu_op == FX_Z63_MENU2_REGISTER) {
        FxZ63Menu2Row row;
        memcpy(&row, q->data, sizeof(row));
        row_value = row.value;
        row_made = 1u;
        r->value[0] = 1u;
    } else if (menu_op == FX_Z63_MENU2_UPDATE) {
        FxZ63Menu2Update u;
        memcpy(&u, q->data, sizeof(u));
        row_value = u.value;
    } else if (press) {
        const FxZ63Menu2Event ev = {.handle = 1u, .event = FX_Z63_MENU2_CONTROL_TOGGLE, .value = !row_value};
        memcpy(r->data, &ev, sizeof(ev));
        r->bytes = (uint32_t)sizeof(ev);
        row_value = ev.value;
        press = 0u;
    } else r->result = (uint32_t)FX_EMPTY;
}

int main(void) {
    static M6gaMenu2Toggle menu;
    static const uint16_t text[] = {'x', 0};
    const M6gaMenu2Spec spec = {"row", "gate", 1u, 0, text, text, text, text};
    FxSdkClient own = {0u, 0u};
    FxServiceModule api;
    memset(&api, 0, sizeof(api));
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 3u;
    api.generation = 1u;
    api.exchange = &ex;
    api.event = FX_EVENT_TICK;
#define RUN(ms) for (uint32_t t = 0u; t < (ms); t += 50u) { api.time_ms += 50u; (void)mm2_step(&menu, &own, &api, &spec); serve(); }
    gate_on = 1u;
    RUN(3000u);
    CHECK(!row_made);                         /* nothing to show yet, and not "off" */
    gate_loaded = 1u;
    RUN(3000u);
    CHECK(row_made && row_value == 1u);       /* saved on: shown on */
    gate_on = 0u;                             /* switched somewhere else */
    RUN(3000u);
    CHECK(row_value == 0u);
    gate_on = 1u;
    RUN(3000u);
    CHECK(row_value == 1u);
    CHECK(gate_sets == 0u && persists == 0u); /* following never writes */
    press = 1u;
    RUN(3000u);
    CHECK(gate_on == 0u && row_value == 0u && gate_sets == 1u && persists == 1u);
    puts("PASS menu2-toggle-gate");
    return 0;
}
