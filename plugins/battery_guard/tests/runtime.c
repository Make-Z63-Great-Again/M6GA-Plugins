#include <assert.h>
#include <string.h>
#include "../src/module.c"

int main(void) {
    FxServiceModule api = {0};
    FxServiceReply reply = {.result = FX_OK, .bytes = sizeof(FxZ63CardConfigRecord)};
    FxZ63CardConfigRecord cfg = {.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN, .bytes = 7u};
    bg_pack(3u, cfg.record);
    memcpy(reply.data, &cfg, sizeof(cfg));
    answered(&api, LOAD, &reply);
    assert(!g.floor_due && !g.wanted);
    cfg.bytes = BG_RECORD_BYTES;
    memcpy(reply.data, &cfg, sizeof(cfg));
    answered(&api, LOAD, &reply);
    assert(g.floor_due && g.wanted == 3u);
    g.row_choice = 4u;
    g.row_status = 5u;
    FxZ63Menu2Event ev = {4u, 1u, 2u, 0u};
    reply.bytes = sizeof(ev);
    memcpy(reply.data, &ev, sizeof(ev));
    answered(&api, PRESSED, &reply);
    assert(g.wanted == 2u && g.save_due);
    reply.result = FX_STALE;
    answered(&api, SHOW_STATUS, &reply);
    assert(!g.row_status && g.row_choice == 4u);
    return 0;
}
