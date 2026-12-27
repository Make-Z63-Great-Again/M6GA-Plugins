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
    g.ext_on = 1u;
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
    PortPowerInfo info = {.abi = PORT_POWER_VERSION, .bytes = sizeof(info), .floor = 20u};
    reply.result = FX_OK; reply.bytes = sizeof(info);
    memcpy(reply.data, &info, sizeof(info));
    g.floor_due = 0u; g.sent = 2u;
    answered(&api, FLOOR, &reply);
    assert(g.choice == 2u);
    /* The Port drops registered floors when the master switch is turned off. */
    info.floor = 0u;
    memcpy(reply.data, &info, sizeof(info));
    answered(&api, READ, &reply);
    assert(g.floor_due && g.wanted == 2u);
    g.floor_due = 0u; g.sent = 3u;
    answered(&api, FLOOR, &reply);
    assert(g.choice == 2u && !g.save_due);
    /* Turning off the extensions toggle clears the floor and hides rows. */
    g.row_ext = 6u;
    g.shown[0] = 'x';
    FxZ63Menu2Event ext_off = {6u, FX_Z63_MENU2_CONTROL_TOGGLE, 0u, 0u};
    reply.result = FX_OK; reply.bytes = sizeof(ext_off);
    memcpy(reply.data, &ext_off, sizeof(ext_off));
    answered(&api, EXT_PRESSED, &reply);
    assert(!g.ext_on && g.choice_due && !g.shown[0] && g.wanted == 0u && g.floor_due);
    return 0;
}
