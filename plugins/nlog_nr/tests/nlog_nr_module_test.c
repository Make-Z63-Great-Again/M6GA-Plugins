#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

static void scenario(unsigned test) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {0};
    api.base.abi = FX_ABI;
    api.base.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = api.generation = test + 1u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &ex;
    api.event = FX_EVENT_TICK;
    uint32_t level = 2u, active = 0, changed = 0, restores = 0, reads = 0, requests = 0;
    unsigned probes = 0, formats = 0, tones = 0, disarmed = 0, closed = 0;
    unsigned sequence = 0, refused = 0, grace = 0;
    unsigned level_reg = 0, level_unreg = 0, level_ev_sent = 0;
    unsigned lookups = 0;
    unsigned level_en_on = 0, level_en_off = 0, gate_step = 0;
    for (uint32_t i = 0; i < (test == 11 ? 600u : 300u); ++i) {
        if (api.event == FX_EVENT_STOP) {
            if (++grace > 16u) break;
            ++api.time_ms;
        } else api.time_ms += 100;
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == sequence) continue;
        assert(q->sequence == ++sequence);
        assert(q->operation == FX_S_PLATFORM);
        FxServiceReply r = {.sequence = q->sequence, .result = FX_OK};
        uint32_t op = (uint32_t)q->arg[2];
        if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = (const char *)q->data;
            r.value[1] = FX_BIND_DEVICE;
            r.value[2] = FX_CALL_DEVICE;
            if (!strcmp(name, FX_Z63_GATE_BINDING)) r.value[0] = 1u;
            else if (!strcmp(name, FX_Z63_MENU_BINDING)) r.value[0] = 2u;
            else if (!strcmp(name, FX_Z63_TONE_BINDING)) r.value[0] = 3u;
            else if (!strcmp(name, FX_Z63_LOG_CURVE_BINDING)) r.value[0] = 4u;
            else {
                assert(!strcmp(name, FX_Z63_NLOG_NR_BINDING) && q->arg[1] == 2u);
                r.value[0] = 5u;
            }
        } else if (q->arg[0] == FX_BIND_CLOSE) {
            assert(q->arg[1] >= 3 && q->arg[1] <= 5);
            if (q->arg[1] == 5) {
                active = 0;
                if (test == 9) level = 2; /* guarded service rollback on detach */
            }
            ++closed;
        } else if (q->arg[1] == 1u) {
            if (op == FX_Z63_GATE_LOOKUP) {
                assert(!strcmp((const char *)q->data, "item51.nlog_nr"));
                ++lookups;
                r.value[0] = test == 12 ? 38u : test == 13 ? UINT64_C(0x100000028) : 40u;
                if (test == 14) r.bytes = 1u;
            } else {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(test < 12 && op == FX_Z63_GATE_GET && g.id_code == 40u);
                if (test == 11) {
                    if (gate_step == 0 && level_reg) gate_step = 1;
                    else if (gate_step == 1 && active) { ++level_en_on; gate_step = 2; }
                    else if (gate_step == 2 && !active) { ++level_en_off; gate_step = 3; }
                    else if (gate_step == 3 && active) { ++level_en_on; gate_step = 4; api.event = FX_EVENT_STOP; }
                    r.value[0] = (gate_step == 1 || gate_step == 3) ? 1u : 0u;
                } else {
                    r.value[0] = !(test == 6 && changed);
                }
            }
        } else if (q->arg[1] == 2u) {
            if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW)) {
                FxZ63Menu3Insert ins;
                assert(q->bytes == sizeof(ins));
                memcpy(&ins, q->data, sizeof(ins));
                assert(test != 12);
                assert(!strcmp(ins.id, "nlog_nr.level"));
                assert(ins.group == 2u && ins.page_id == FX_Z63_M3_PAGE_VIDEO_TONE);
                assert(ins.anchor_row_id == FX_Z63_M3_ROW_H265_NLOG);
                assert(ins.position == FX_Z63_M3_POS_AFTER);
                assert(ins.control == FX_Z63_MENU2_CONTROL_CHOICE);
                assert(ins.option_count == 4u && ins.value < 4u);
                assert(ins.cond[0].kind == FX_Z63_M3_COND_PARENT_ROW_EQ &&
                       ins.cond[0].value == FX_Z63_M3_ROW_PRORES_NLOG);
                assert(ins.cond[1].kind == FX_Z63_M3_COND_PARENT_ROW_EQ &&
                       (ins.cond[1].flags & FX_Z63_M3_COND_OR) &&
                       ins.cond[1].value == FX_Z63_M3_ROW_H265_NLOG);
                assert(ins.cond[2].kind == FX_Z63_M3_COND_FEATURE_GATE_ON &&
                       ins.cond[2].target == 40u);
                if (test == 11) assert(gate_step == 0);
                ++level_reg;
                r.value[0] = 8u;
            } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER)) {
                uint32_t h = 0u;
                assert(q->bytes == 4u);
                memcpy(&h, q->data, 4u);
                assert(h == 8u);
                ++level_unreg;
            } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE)) {
                FxZ63Menu3SetValue sv;
                assert(q->bytes == sizeof(sv));
                memcpy(&sv, q->data, sizeof(sv));
                assert(sv.handle == 8u && sv.value >= 0 && sv.value < 4);
                if (changed && test == 0) {
                    api.event = FX_EVENT_STOP;
                    assert(fenestra_module_entry(&api.base) == 0);
                    assert(q->sequence == r.sequence);
                }
            } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT)) {
                if (changed && test == 0) {
                    api.event = FX_EVENT_STOP;
                    assert(fenestra_module_entry(&api.base) == 0);
                    assert(q->sequence == r.sequence);
                }
                if (test == 10 && active && !level_ev_sent) {
                    FxZ63Menu3Event ev = {.handle = 8u, .kind = FX_Z63_M3_EV_CHOICE, .value = 3u};
                    memcpy(r.data, &ev, sizeof(ev));
                    r.bytes = sizeof(ev);
                    ++level_ev_sent;
                } else {
                    r.result = FX_EMPTY;
                }
            } else if (op == 512u + FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                assert(q->bytes == sizeof(row));
                memcpy(&row, q->data, sizeof(row));
                assert(!strcmp(row.id, "nlog_nr.gate"));
                assert(row.place == FX_Z63_MENU_PLACE_CAT_VIDEO);
                assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
                r.value[0] = 7u;
            } else {
                assert(op == 512u + FX_Z63_MENU2_EVENT || op == 512u + FX_Z63_MENU2_UPDATE);
                if (changed && test == 0) {
                    api.event = FX_EVENT_STOP;
                    assert(fenestra_module_entry(&api.base) == 0);
                    assert(q->sequence == r.sequence);
                }
                if (op == 512u + FX_Z63_MENU2_EVENT) r.result = FX_EMPTY;
            }
        } else if (q->arg[1] == 3u) {
            uint32_t kv[2];
            memcpy(kv, q->data, sizeof(kv));
            if (kv[0] == FX_Z63_TONE_KEY_FILE_TYPE || kv[0] == FX_Z63_TONE_KEY_TONE_H265 ||
                kv[0] == FX_Z63_TONE_KEY_TONE_PRORES) {
                assert(op == FX_Z63_TONE_GET && !kv[1]);
                uint32_t value;
                if (kv[0] == FX_Z63_TONE_KEY_FILE_TYPE) {
                    value = test == 4 ? 6u : test == 2 ? 4u : 3u;
                    ++formats;
                } else {
                    assert(kv[0] == (test == 2 ? FX_Z63_TONE_KEY_TONE_PRORES : FX_Z63_TONE_KEY_TONE_H265));
                    value = (test == 2 && changed) || test == 5 ? 0u : 2u;
                    ++tones;
                }
                memcpy(r.data, &value, 4); r.bytes = 4;
            } else if (op == FX_Z63_TONE_GET) {
                assert(kv[0] == FX_Z63_TONE_KEY_NLOG_NR_LEVEL);
                if (restores) ++reads;
                memcpy(r.data, &level, sizeof(level));
                r.bytes = sizeof(level);
            } else if (kv[1] == 3u) {
                assert(active && !changed);
                level = 3u;
                ++changed;
            } else {
                assert(kv[1] == 2u && changed && !active);
                if (++restores == 2u || test) level = 2u; /* first SET acknowledged but ignored */
            }
        } else if (q->arg[1] == 4u) {
            assert(op == FX_Z63_LOG_CURVE_DETECT);
            ++probes;
            if (test == 3) r.result = FX_INTEGRITY;
            else r.value[0] = test == 1 && changed ? FX_Z63_LOG_CURVE_SLOG3 : FX_Z63_LOG_CURVE_NLOG;
        } else if (op == FX_Z63_NLOG_NR_CONFIGURE) {
            FxZ63NlogNrPlan plan;
            assert(q->bytes == sizeof(plan));
            memcpy(&plan, q->data, sizeof(plan));
            if (plan.active) assert(formats && tones && (test < 3 || test >= 6));
            if (!plan.active && test >= 8 && (test == 9 || !refused)) {
                ++refused;
                r.result = FX_BUSY;
            }
            else {
                if (!plan.active && active) ++disarmed;
                active = plan.active;
            }
        } else {
            assert(active && op == FX_Z63_NLOG_NR_TAKE_REQUEST);
            if (test != 10 && !requests++) r.value[0] = 3u;
            else r.result = FX_EMPTY;
        }
        if (changed && api.event != FX_EVENT_STOP && (test == 7 || (test >= 8 && test <= 10 && q->arg[1] == 2))) {
            api.event = FX_EVENT_STOP;
            r = (FxServiceReply){0}; /* STOP replaces a pending service or gate-client reply. */
        }
        ex.reply = r;
    }
    if (test >= 12) {
        assert(lookups > 1 && !level_reg && !level_unreg);
        assert(!probes && !requests && !active && !changed && !restores && !closed);
        return;
    }
    if (test == 11) {
        assert(level_reg == 1u && level_unreg == 1u &&
               level_en_on == 2u && level_en_off == 1u && gate_step == 4);
        return;
    }
    assert(probes && level == 2u);
    if (!test) assert(changed && restores == 2u && reads == 2u && closed == 3u && level_reg == 1u && level_unreg == 1u);
    else if (test == 10) assert(level_reg == 1u && level_ev_sent == 1u && changed && restores == 1u && reads == 1u && disarmed && !active);
    else if (test == 9) assert(changed && refused == 3u && !restores && !active && closed == 3u);
    else if (test <= 2) assert(changed && restores == 1u && reads == 1u && disarmed && !active);
    else if (test >= 6) assert(changed && restores == 1u && reads == 1u && disarmed && !active && closed == 3u);
    else assert(!active && !requests && !changed && !restores);
}

int main(void) {
    for (unsigned test = 0; test <= 14; ++test) scenario(test);
    return 0;
}
