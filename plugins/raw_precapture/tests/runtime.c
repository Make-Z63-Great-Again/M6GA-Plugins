#include "fenestra_z63_sdk.h"
#include "raw_pc_policy.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

static void scenario(unsigned stop) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .owner = 2, .generation = stop + 1u,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING,
        .event = FX_EVENT_TICK, .exchange = &ex};
    unsigned gate = 0, rows = 0, saves = 0, active = 0, status = 0, clears = 0;
    unsigned closed = 0, snapshots = 0;
    unsigned sequence = 0, grace = 0, lookups = 0;
    for (unsigned i = 0; i < 240; ++i) {
        if (i == 165 && stop) {
            assert(closed == 1 && !gate && !active);
            gate = 1; /* externally re-enabled after the first clean shutdown */
        }
        if (api.event == FX_EVENT_STOP) {
            if (++grace > 16u) break;
            ++api.time_ms;
        } else api.time_ms += 100;
        assert(fenestra_module_entry(&api.base) == FX_OK);
        const FxServiceRequest *q = &ex.request;
        if (q->sequence == sequence) continue;
        assert(q->sequence == ++sequence && q->generation == api.generation);
        FxServiceReply r = {.sequence = q->sequence, .result = FX_OK};
        unsigned op = (unsigned)q->arg[2];
        if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = (const char *)q->data;
            if (!strcmp(name, FX_Z63_GATE_BINDING)) r.value[0] = 1;
            else if (!strcmp(name, FX_Z63_MENU_BINDING)) r.value[0] = 2;
            else { assert(gate && !strcmp(name, FX_Z63_RAW_PRECAPTURE_BINDING)); r.value[0] = 3; }
            r.value[1] = FX_BIND_DEVICE;
            r.value[2] = FX_CALL_DEVICE;
        } else if (q->arg[0] == FX_BIND_CLOSE) {
            assert(q->arg[1] == 3);
            if (closed) {
                assert(api.event == FX_EVENT_STOP && active && gate);
                active = 0; /* Port cancels the plan on detach. */
            } else assert(!active && !gate);
            ++closed;
        } else if (q->arg[1] == 1) {
            if (op == FX_Z63_GATE_LOOKUP) {
                assert(!strcmp((const char *)q->data, "raw_precapture"));
                ++lookups;
                if (lookups == 1) r.result = FX_EMPTY;
                else if (lookups == 2) r.value[0] = 16u;
                else if (lookups == 3) r.value[0] = UINT64_C(0x100000027);
                else {
                    r.value[0] = 39u;
                    if (lookups == 4) r.bytes = 1u;
                }
            } else if (op == FX_Z63_GATE_PERSIST) ++saves;
            else {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(lookups >= 5 && g.id_code == 39);
                if (op == FX_Z63_GATE_GET) r.value[0] = gate;
                else { assert(op == FX_Z63_GATE_SET && rows && g.value != gate); gate = g.value; }
            }
        } else if (q->arg[1] == 2) {
            if (op == 512 + FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                memcpy(&row, q->data, sizeof(row));
                assert(row.value == 0 && !gate && !active);
                ++rows;
                r.value[0] = 5;
            } else if (op == 512 + FX_Z63_MENU2_EVENT) {
                if ((!gate && !saves) || (gate && !closed && status >= 2)) {
                    FxZ63Menu2Event ev = {5, FX_Z63_MENU2_CONTROL_TOGGLE, !gate, 0};
                    memcpy(r.data, &ev, sizeof(ev));
                    r.bytes = sizeof(ev);
                } else r.result = FX_EMPTY;
            } else assert(op == 512 + FX_Z63_MENU2_UPDATE);
        } else {
            assert(q->arg[1] == 3);
            if (op == FX_Z63_RAW_PRECAPTURE_SNAPSHOT) {
                assert(gate);
                FxZ63RawPrecaptureInputs in = {1, 1, 0, RAW_PC_C30, RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, 2, 0};
                ++snapshots;
                if (snapshots == 2) in.quality = RAW_PC_TYPE_JPEG;
                if (snapshots > 2) in.quality = RAW_PC_TYPE_RAWJPEG;
                memcpy(r.data, &in, sizeof(in));
                r.bytes = sizeof(in);
            } else if (op == FX_Z63_RAW_PRECAPTURE_CONFIGURE) {
                FxZ63RawPrecapturePlan plan;
                memcpy(&plan, q->data, sizeof(plan));
                if (plan.valid) {
                    assert(gate && plan.control_on && plan.combo_enabled && plan.selected);
                    assert(snapshots != 2 && (snapshots == 1 || clears == 1u + closed));
                    assert(plan.selected_mode == (snapshots == 1 ? RAW_PC_FRAME_MODE_RAW : RAW_PC_FRAME_MODE_RAWJPEG));
                    assert(plan.display_quality == (snapshots == 1 ? RAW_PC_EFF_RAW : 2u));
                } else {
                    assert(!plan.control_on && !plan.selected && !plan.combo_enabled);
                    if (active) ++clears;
                }
                active = plan.valid;
            } else {
                assert(op == FX_Z63_RAW_PRECAPTURE_STATUS && active);
                FxZ63RawPrecaptureStatus s = {.allowed = 1, .release = RAW_PC_C30,
                    .quality = RAW_PC_TYPE_RAW, .compression = RAW_PC_COMP_HE, .frame_mode = RAW_PC_FRAME_MODE_RAW};
                if (snapshots == 1) s.allowed = 0; /* Revoked between CONFIGURE and STATUS. */
                else { s.quality = RAW_PC_TYPE_RAWJPEG; s.frame_mode = RAW_PC_FRAME_MODE_RAWJPEG; }
                memcpy(r.data, &s, sizeof(s));
                r.bytes = sizeof(s);
                ++status;
            }
        }
        if (closed == 1 && active && ((stop == 1 && q->arg[1] == 3) ||
                                    (stop == 2 && q->arg[1] == 2))) {
            api.event = FX_EVENT_STOP;
            r = (FxServiceReply){0}; /* first grace step clears the previous reply */
        }
        ex.reply = r;
    }
    assert(rows == 1 && saves == 2 && status >= 2 && clears == 2 && !active);
    assert(closed == 1u + !!stop && gate == !!stop);
    api.event = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == FX_OK && ex.request.sequence == ex.reply.sequence);
}

int main(void) {
    for (unsigned stop = 0; stop < 3; ++stop) scenario(stop);
    return 0;
}
