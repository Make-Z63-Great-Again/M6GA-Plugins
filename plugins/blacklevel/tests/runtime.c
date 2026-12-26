#include <assert.h>
#include <string.h>
#include "../src/module.c"

int main(void) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.exchange = &ex};
    m2_radio[0] = 5u;
    m2_radio[1] = 6u;
    writable = 1u;
    for (uint32_t i = 0; i < 4; ++i) {
        FxZ63Menu2Event ev = {i == 1 ? 5u : 6u, 1u, i == 2 ? 2u : 0u, 0u};
        m2_poll_idx = 1u;
        phase = BL_PH_MENU_POLL;
        ex.reply.sequence = client.pending = i + 1u;
        ex.reply.bytes = i == 0 ? 12u : sizeof(ev);
        memcpy(ex.reply.data, &ev, sizeof(ev));
        assert(step_reply(&api) == 0);
        assert(m2_stills_dirty == (i == 3));
    }
    assert(m2_stills_target == 1u);
    return 0;
}
