#include <assert.h>
#include <string.h>
#include "module.c"

static size_t u16_len(const uint16_t *s)
{
    size_t n = 0u;
    while (s[n]) ++n;
    return n;
}

int main(void)
{
    g.route_verified = g.gate_on = g.cfg_ready = 1u;
    assert(fn3_menu_status_code(1) == 3u); /* Older input service, no picker. */
    FxZ63Menu2Row menu_row;
    fn3_menu_build_gate(&menu_row);
    assert(u16_len(menu_row.help_zh) <= 30u && u16_len(menu_row.help_en) <= 30u);
    fn3_menu_build_native(&menu_row, 0, 3u);
    assert(u16_len(menu_row.help_zh) <= 30u && u16_len(menu_row.help_en) <= 30u);
    assert(menu_row.help_zh[0] == u'请');
    g.picker = 1u;
    const uint32_t counts[] = {6, 2, 3};
    for (unsigned i = 0; i < 3; ++i) {
        g.menu_want_status = fn3_menu_status_code(i);
        build_list(i);
        assert(g.list.total == counts[i] && g.list.selected == UINT32_MAX);
    }
    g.cfg_valid = 1u;
    g.cfg.valid_mask = 2u;
    g.menu_want_status = fn3_menu_status_code(1);
    build_list(1);
    assert(g.list.selected == 0 && g.list.labels[0][0] == '*');
    assert(fn3_menu_status_code(0) == FN3_LIST);
    fn3_menu_build_native(&menu_row, 0, FN3_LIST);
    assert(u16_len(menu_row.help_zh) <= 30u && u16_len(menu_row.help_en) <= 30u);
    assert(menu_row.help_zh[0] == u'未');
    fn3_menu_build_native(&menu_row, 1, FN3_LIST + 1u);
    assert(u16_len(menu_row.help_zh) <= 30u && u16_len(menu_row.help_en) <= 30u);
    assert(menu_row.help_zh[0] == u'选');
    memset(&g, 0, sizeof(g));
    FxServiceExchange ex = {0};
    FxServiceReply cfg = {.result = FX_OK, .bytes = 1, .data = {'1'}};
    assert(read_config(&cfg) == FX_OK && g.cfg_enabled && g.action_enabled);
    cfg.data[0] = '0';
    assert(read_config(&cfg) == FX_OK && !g.cfg_enabled && !g.action_enabled);
    cfg.data[0] = 'x';
    assert(read_config(&cfg) == FX_INTEGRITY && !g.cfg_valid && !g.action_enabled);
    cfg.result = FX_EMPTY;
    assert(read_config(&cfg) == FX_OK && !g.cfg_enabled);
    cfg.result = FX_STATE;
    assert(read_config(&cfg) == FX_STATE && !g.cfg_ready && !g.action_enabled);
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .capabilities = FX_SDK_CAPS};
    unsigned polls = 0, acks = 0, probes = 0;
    const uint32_t requests[] = {99u, FX_Z63_CB_FN3_BOOT, FX_Z63_CB_FN3_ARM,
        FX_Z63_CB_FN3_RESTORE, FX_Z63_CB_FN3_ROLLBACK, FX_Z63_CB_FN3_RESET};
    for (unsigned tick = 0; tick < 64; ++tick) {
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        ex.reply = (FxServiceReply){.sequence = q->sequence, .result = FX_OK};
        if (q->arg[0] == FX_BIND_OPEN) {
            if (!strcmp((const char *)q->data, FX_Z63_CALLBACK_BINDING)) ex.reply.value[0] = 1;
            else if (!strcmp((const char *)q->data, FX_Z63_MENU_BINDING) ||
                     !strcmp((const char *)q->data, FX_Z63_GATE_BINDING))
                ex.reply.result = FX_CAPABILITY;
            else {
                assert(!strcmp((const char *)q->data, FX_Z63_FN3_BINDING));
                ex.reply.value[0] = 2;
            }
        } else if (q->arg[1] == 2) {
            /* A Port without sites is probe-only, even for reset or restore. */
            assert(q->arg[2] == FX_Z63_FN3_REPORT_SIZE && !q->bytes);
            ex.reply.result = FX_CAPABILITY;
            ++probes;
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_POLL) {
            if (++polls == 1) ex.reply.result = FX_EMPTY;
            else if (polls <= 1u + COUNT(requests)) {
                ex.reply.value[0] = polls;
                ex.reply.value[1] = requests[polls - 2u];
            } else {
                assert(acks == COUNT(requests) && probes == 2 && !g.cfg_ready);
                return 0;
            }
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_ACK) {
            FxZ63CallbackAck ack;
            memcpy(&ack, q->data, sizeof(ack));
            assert(ack.sequence == polls);
            assert(ack.result == (acks == 0 ? FX_ARGUMENT : FX_CAPABILITY));
            ++acks;
        } else assert(q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_ATTACH);
    }
    assert(0 && "callback stalled");
}
