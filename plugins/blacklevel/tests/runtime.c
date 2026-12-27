#include <assert.h>
#include <string.h>
#include "../src/module.c"

static void test_status_cadence(void) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.exchange=&ex, .service_abi=FX_SERVICE_ABI, .owner=7, .generation=1,
        .event=FX_EVENT_TICK, .capabilities=FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    api.base.abi = FX_ABI;
    api.base.bytes = sizeof(api);
    reset_session(&api);
    binding = 9u;
    applied = applied_revision = 1u;
    const FxZ63BlacklevelStatus ok = {.revision=1u, .writable=1u, .active=1u};
    unsigned polls=0, statuses=0;
    for (unsigned i=0; i<40; ++i) {
        api.time_ms += client.pending ? 1u : BL_STATUS_MS;
        assert(fenestra_module_entry(&api.base) == 0);
        if (!client.pending) continue;
        ex.reply = (FxServiceReply){.sequence=client.pending, .result=FX_OK};
        switch (phase) {
        case BL_PH_STATUS:
            ++statuses;
            memcpy(ex.reply.data, &ok, sizeof(ok));
            ex.reply.bytes = sizeof(ok);
            break;
        case BL_PH_MENU_OPEN: ex.reply.value[0]=12u; break;
        case BL_PH_MENU_REG: {
            FxZ63Menu2Row row;
            assert(ex.request.bytes == sizeof(row));
            memcpy(&row, ex.request.data, sizeof(row));
            assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
            assert(row.place == (m2_step == 0u ? FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST
                                               : FX_Z63_MENU_PLACE_CAT_PHOTO));
            ex.reply.value[0] = m2_step + 1u;
            break;
        }
        case BL_PH_MENU_UPD: break;
        case BL_PH_MENU_POLL: ++polls; ex.reply.result=FX_EMPTY; break;
        default: assert(0);
        }
    }
    assert(m2_step == 2u && m2_stills_handle && m2_ext_handle && m2_shown_valid && polls > 1u && statuses > 1u);
}

int main(void) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.exchange = &ex};
    m2_stills_handle = 5u;
    m2_ext_handle = 6u;
    writable = 1u;
    stills = 0u;
    for (uint32_t i = 0; i < 4; ++i) {
        FxZ63Menu2Event ev = {i == 1 ? 6u : 5u, FX_Z63_MENU2_CONTROL_TOGGLE, i == 2 ? 2u : 1u, 0u};
        m2_upd_idx = 0u;
        phase = BL_PH_MENU_POLL;
        ex.reply.sequence = client.pending = i + 1u;
        ex.reply.bytes = i == 0 ? 12u : sizeof(ev);
        memcpy(ex.reply.data, &ev, sizeof(ev));
        assert(step_reply(&api) == 0);
        assert(m2_stills_dirty == (i == 3));
    }
    assert(m2_stills_target == 1u);
    /* Turning off the extensions toggle hides the native row and clears stills. */
    stills = 1u;
    m2_stills_dirty = 0u;
    m2_upd_idx = 2u;
    phase = BL_PH_MENU_POLL;
    FxZ63Menu2Event off = {6u, FX_Z63_MENU2_CONTROL_TOGGLE, 0u, 0u};
    ex.reply.sequence = client.pending = 9u;
    ex.reply.bytes = sizeof(off);
    memcpy(ex.reply.data, &off, sizeof(off));
    assert(step_reply(&api) == 0);
    assert(m2_ext_on == 0u && m2_ext_dirty == 1u && m2_stills_dirty == 1u && m2_stills_target == 0u);
    test_status_cadence();
    return 0;
}
