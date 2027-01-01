#include "fenestra_z63_sdk.h"
#include "raw_pc_policy.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

static void scenario(unsigned stop, unsigned unsupported, unsigned c120) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .owner = 2, .generation = stop + 1u + 3u * unsupported + 6u * c120,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING,
        .event = FX_EVENT_TICK, .exchange = &ex};
    unsigned gate = 0, rows = 0, saves = 0, active = 0, status = 0, clears = 0;
    unsigned closed = 0, snapshots = 0, standby = 0;
    unsigned sequence = 0, grace = 0, lookups = 0;
    unsigned menu[2] = {0}, photo_attempts = 0, finishes = 0;
    unsigned rejected = 0, resynced = 0;
    unsigned on = !unsupported && stop == 1, off = !unsupported && !on;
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
        assert(q->bytes <= FX_SERVICE_BYTES);
        if (q->operation == FX_S_LIFECYCLE) {
            assert(api.event == FX_EVENT_STOP && q->arg[0] == FX_LIFE_FINISH && !active);
            assert(++finishes == 1);
            r.result = FX_STATE; /* beta.3 reserves FINISH for APP owners */
        } else if (q->arg[0] == FX_BIND_OPEN) {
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
            } else if (op == FX_Z63_GATE_PERSIST) {
                assert(menu[0] == gate && (unsupported || menu[1] == gate));
                ++saves;
            }
            else {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(lookups >= 5 && g.id_code == 39);
                if (op == FX_Z63_GATE_GET) r.value[0] = gate;
                else {
                    assert(op == FX_Z63_GATE_SET && rows && g.value != gate);
                    if (stop == 1 && !rejected) {
                        rejected = 1;
                        r.result = FX_INTERRUPTED;
                    } else {
                        if (rejected) assert(resynced == 3);
                        gate = g.value;
                    }
                }
            }
        } else if (q->arg[1] == 2) {
            if (op == 512 + FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                memcpy(&row, q->data, sizeof(row));
                assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE && row.value == gate);
                assert(row.visible && row.enabled && row.help_zh[0] && row.help_en[0]);
                if (!rows) {
                    assert(!strcmp(row.id, "rawprec.gate") && row.place == FX_Z63_MENU_PLACE_CAT_PHOTO);
                    r.value[0] = 5;
                    ++rows;
                } else {
                    assert(!strcmp(row.id, "rawprec.photo"));
                    assert(row.place == FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x02Eu));
                    ++photo_attempts;
                    if (unsupported) r.result = FX_CAPABILITY;
                    else if (photo_attempts == 1 && stop == 2) r.result = FX_BUSY;
                    else {
                        assert(rows == 1);
                        /* A delayed reply must leave the single request slot intact. */
                        assert(fenestra_module_entry(&api.base) == FX_OK && q->sequence == sequence);
                        menu[1] = row.value;
                        r.value[0] = 6;
                        ++rows;
                    }
                }
            } else if (op == 512 + FX_Z63_MENU2_EVENT) {
                uint32_t handle;
                memcpy(&handle, q->data, sizeof(handle));
                assert(handle == 5 || (rows == 2 && handle == 6));
                if ((!gate && !saves && handle == 5 + on) ||
                    (gate && !closed && status >= 2 && handle == 5 + off)) {
                    assert(menu[0] == gate && (unsupported || menu[1] == gate));
                    FxZ63Menu2Event ev = {handle, FX_Z63_MENU2_CONTROL_TOGGLE, !gate, 0};
                    menu[handle - 5] = ev.value; /* Port optimistically flips the clicked row. */
                    memcpy(r.data, &ev, sizeof(ev));
                    r.bytes = sizeof(ev);
                } else r.result = FX_EMPTY;
            } else {
                assert(op == 512 + FX_Z63_MENU2_UPDATE);
                FxZ63Menu2Update upd;
                memcpy(&upd, q->data, sizeof(upd));
                assert(upd.handle == 5 || (rows == 2 && upd.handle == 6));
                assert(upd.value == gate && upd.visible && upd.enabled);
                menu[upd.handle - 5] = upd.value;
                if (rejected && !saves && !gate) resynced |= 1u << (upd.handle - 5);
            }
        } else {
            assert(q->arg[1] == 3);
            if (op == FX_Z63_RAW_PRECAPTURE_SNAPSHOT) {
                assert(gate);
                FxZ63RawPrecaptureInputs in = {1, 1, 0, RAW_PC_C30, RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, 2, 0};
                ++snapshots;
                if (snapshots == 2) {
                    in.quality = RAW_PC_TYPE_JPEG;
                    if (c120) in.release = RAW_PC_C120;
                }
                if (snapshots > 2) in.quality = RAW_PC_TYPE_RAWJPEG;
                memcpy(r.data, &in, sizeof(in));
                r.bytes = sizeof(in);
            } else if (op == FX_Z63_RAW_PRECAPTURE_CONFIGURE) {
                FxZ63RawPrecapturePlan plan;
                memcpy(&plan, q->data, sizeof(plan));
                if (plan.valid && plan.quality == RAW_PC_TYPE_JPEG) {
                    assert(c120 && snapshots == 2 && gate && plan.control_on);
                    assert(!plan.combo_enabled && !plan.selected && plan.release == RAW_PC_C120);
                    assert(plan.selected_mode == RAW_PC_FRAME_MODE_JPEG && plan.status_frame_mode == RAW_PC_FRAME_MODE_JPEG);
                    ++standby;
                    if (c120 == 2) r.result = FX_ARGUMENT;
                } else if (plan.valid) {
                    assert(gate && plan.control_on && plan.combo_enabled && plan.selected);
                    assert(snapshots != 2 && (snapshots == 1 || clears == 1u + closed));
                    assert(plan.selected_mode == (snapshots == 1 ? RAW_PC_FRAME_MODE_RAW : RAW_PC_FRAME_MODE_RAWJPEG));
                    assert(plan.display_quality == (snapshots == 1 ? RAW_PC_EFF_RAW : 2u));
                } else {
                    assert(!plan.control_on && !plan.selected && !plan.combo_enabled);
                    if (active) ++clears;
                }
                active = plan.valid && r.result == FX_OK;
            } else {
                assert(op == FX_Z63_RAW_PRECAPTURE_STATUS && active);
                FxZ63RawPrecaptureStatus s = {.allowed = 1, .release = RAW_PC_C30, .hsfc = 1,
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
    assert(rows == 2 - unsupported && photo_attempts == 1u + (stop == 2));
    assert(menu[0] == gate && (unsupported || menu[1] == gate));
    assert(standby == !!c120);
    assert(saves == 2 && status >= 2 && clears == 2 && !active);
    assert(closed == 1u + !!stop && gate == !!stop);
    assert(finishes == !!stop);
    assert(rejected == (stop == 1));
    if (!stop) {
        api.event = FX_EVENT_STOP;
        assert(fenestra_module_entry(&api.base) == FX_OK && ex.request.operation == FX_S_LIFECYCLE);
        assert(ex.request.arg[0] == FX_LIFE_FINISH && ex.request.sequence == ++sequence);
        ex.reply = (FxServiceReply){.sequence = sequence, .result = FX_OK};
        assert(fenestra_module_entry(&api.base) == FX_OK && ex.request.sequence == sequence);
    }
}

int main(void) {
    for (unsigned stop = 0; stop < 3; ++stop) scenario(stop, 0, 0);
    scenario(0, 1, 0);
    scenario(0, 0, 1);
    scenario(0, 0, 2);
    return 0;
}
