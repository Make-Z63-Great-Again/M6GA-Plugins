/* Exercise the actual module entry and SDK exchange with memory-only providers. */
#include "fenestra_z63_sdk.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

enum { GATE = 1, MENU, CARD, MOTION };
enum { EXPORT = 1, STOP_OPEN, LOST_OPEN, STOP_ATTACH };

static void run(unsigned scenario) {
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .owner = 2, .generation = scenario,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_FILES,
        .event = FX_EVENT_TICK, .exchange = &ex};
    unsigned gate = 0, checked = 0, queried = 0, card = 0, motion = 0, opens = 0;
    unsigned samples = 0, fd = 0, closes = 0, removed = 0, renamed = 0, released = 0;
    unsigned finished = 0, stop_calls = 0, drained = 0, closed_menu = 0, closed_gate = 0;
    unsigned published = 0, detached = 0, seq = 0, close_busy = 0;
    const char *tmp = "A:\\DCIM\\100NV\\DSC_0001.tmp";
    char output[1024] = {0};
    for (unsigned i = 0; i < 650; ++i) {
        if (i == 35) gate = 1;
        if (api.event == FX_EVENT_STOP && (finished < 2 || (scenario == EXPORT && drained < 2))) assert(++stop_calls <= 16);
        api.time_ms += 100;
        assert(fenestra_module_entry(&api.base) == FX_OK);
        const FxServiceRequest *q = &ex.request;
        if (q->sequence == seq) continue;
        assert(q->sequence == ++seq && q->generation == api.generation);
        FxServiceReply r = {.sequence = seq, .result = FX_OK};
        unsigned op = (unsigned)q->arg[2];
        if (q->operation == FX_S_LIFECYCLE) {
            assert(api.event == FX_EVENT_STOP && !motion && !fd && !card);
            assert(q->arg[0] == FX_LIFE_FINISH && !q->bytes && finished < 2);
            assert(closed_menu && closed_gate);
            if (!finished++) r.result = FX_BUSY;
            else if (scenario == EXPORT) r.result = FX_STATE;
        } else if (q->operation == FX_S_EVENT) {
            assert(scenario == EXPORT && finished == 2 && drained < 2);
            if (!drained++) r.value[0] = FX_EVENT_STOP;
            else r.result = FX_EMPTY;
        } else if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = (const char *)q->data;
            if (!strcmp(name, FX_Z63_GATE_BINDING)) r.value[0] = GATE;
            else if (!strcmp(name, FX_Z63_MENU_BINDING)) r.value[0] = MENU;
            else if (!strcmp(name, "card.files")) {
                assert(gate && !card);
                card = 1;
                r.value[0] = CARD;
            } else {
                assert(!strcmp(name, FX_Z63_GYRO_BINDING));
                assert(checked && gate && card && !motion);
                r.value[0] = MOTION;
                motion = 1;
                if (scenario == STOP_ATTACH || detached) api.event = FX_EVENT_STOP;
            }
            r.value[1] = FX_BIND_DEVICE;
            r.value[2] = FX_CALL_DEVICE;
        } else if (q->arg[0] == FX_BIND_CLOSE) {
            if (q->arg[1] == MOTION) {
                assert(motion && !fd);
                if (!close_busy++) r.result = FX_BUSY;
                else { motion = 0; ++detached; }
            } else if (q->arg[1] == CARD) {
                assert(!motion && card);
                checked = card = 0;
                if (scenario == EXPORT && detached == 1) gate = 1;
            } else if (q->arg[1] == MENU) ++closed_menu;
            else if (q->arg[1] == GATE) ++closed_gate;
            else assert(0);
        } else if (q->arg[1] == GATE) {
            if (op == FX_Z63_GATE_LOOKUP) {
                assert(!strcmp((const char *)q->data, "gyro_gcsv"));
                r.value[0] = 5;
            } else {
                FxZ63GateRequest g;
                memcpy(&g, q->data, sizeof(g));
                assert(op == FX_Z63_GATE_GET && g.id_code == 5);
                r.value[0] = gate;
            }
        } else if (q->arg[1] == MENU) {
            if (op == 512 + FX_Z63_MENU2_REGISTER) r.value[0] = 9;
            else if (op == 512 + FX_Z63_MENU2_EVENT) r.result = FX_EMPTY;
            else assert(op == 512 + FX_Z63_MENU2_UPDATE);
        } else if (q->arg[1] == CARD) {
            assert(card && op == FX_FILE_QUERY);
            FxFileInfo info = {.abi = 1, .bytes = sizeof(info), .max_chunk = 640,
                .operations = (1u << FX_FILE_OPEN) | (1u << FX_FILE_WRITE) | (1u << FX_FILE_CLOSE)};
            if (!queried++) info.operations = 0;
            else checked = 1;
            r.bytes = sizeof(info);
            memcpy(r.data, &info, sizeof(info));
        } else {
            assert(q->arg[1] == MOTION && motion && checked);
            switch (op) {
            case FX_Z63_GYRO_STATUS: r.bytes = 16; break;
            case FX_Z63_GYRO_CLIP_GET: {
                if (released) break;
                FxZ63GyroClip clip = {.id = 8, .tick_hz = 24000000, .samples = 3,
                    .start_ticks = 1000, .path = "A:\\DCIM\\100NV\\DSC_0001.NEV"};
                r.bytes = sizeof(clip);
                r.value[0] = 1;
                memcpy(r.data, &clip, sizeof(clip));
                break;
            }
            case FX_Z63_GYRO_CLIP_META: r.result = FX_ARGUMENT; break;
            case FX_Z63_GYRO_FILE_OPEN: {
                FxZ63GyroFileOpen file;
                memcpy(&file, q->data, sizeof(file));
                assert(gate && !fd && !strcmp(file.path, tmp));
                r.value[0] = fd = 7;
                ++opens;
                if (scenario == STOP_OPEN || scenario == LOST_OPEN) api.event = FX_EVENT_STOP;
                if (scenario == LOST_OPEN) r = (FxServiceReply){0};
                break;
            }
            case FX_Z63_GYRO_CLIP_SAMPLES: {
                assert(fd && scenario == EXPORT);
                if (!samples++) {
                    FxZ63GyroSampleWire data[] = {
                        {1000, {1,-2,3}}, {25000, {4,-5,6}}, {49000, {7,-8,9}}};
                    r.bytes = sizeof(data);
                    r.value[0] = 3;
                    memcpy(r.data, data, sizeof(data));
                }
                break;
            }
            case FX_Z63_GYRO_FILE_WRITE: {
                FxZ63GyroFileWrite w;
                memcpy(&w, q->data, sizeof(w));
                size_t n = strlen(output);
                assert(fd && fd == w.handle && n + w.bytes < sizeof(output));
                memcpy(output + n, w.data, w.bytes);
                break;
            }
            case FX_Z63_GYRO_FILE_CLOSE:
                assert(fd);
                fd = 0;
                ++closes;
                break;
            case FX_Z63_GYRO_FILE_RENAME: {
                FxZ63GyroFileRename paths;
                memcpy(&paths, q->data, sizeof(paths));
                assert(!fd && closes && scenario == EXPORT && !strcmp(paths.from, tmp));
                assert(!strcmp(paths.to, "A:\\DCIM\\100NV\\DSC_0001.gcsv"));
                assert(strstr(output, "t,gx,gy,gz\n0,1,-2,3\n24000,4,-5,6\n48000,7,-8,9\n"));
                ++renamed;
                break;
            }
            case FX_Z63_GYRO_FILE_REMOVE:
                assert(!fd && closes && !renamed && !strcmp((const char *)q->data, tmp));
                ++removed;
                break;
            case FX_Z63_GYRO_CLIP_RELEASE:
                assert(!fd && (removed || renamed));
                ++released;
                break;
            case FX_Z63_GYRO_PUBLISH: {
                FxZ63GyroPublish p;
                memcpy(&p, q->data, sizeof(p));
                assert(released && p.clips_done == 1 && p.rows == 3 && !p.last_error);
                ++published;
                gate = 0;
                break;
            }
            default: assert(0);
            }
        }
        ex.reply = r;
    }
    assert(!motion && !card && !fd && queried >= 2 && gate && api.event == FX_EVENT_STOP);
    assert(finished == 2u && detached == 1u + (scenario == EXPORT));
    assert(closed_menu == 1 && closed_gate == 1 && drained == 2u * (scenario == EXPORT));
    assert(opens == (scenario != STOP_ATTACH) && closes == opens && released == opens);
    assert(removed + renamed == opens && renamed == (scenario == EXPORT) && published == renamed);
}

int main(void) {
    for (unsigned scenario = EXPORT; scenario <= STOP_ATTACH; ++scenario) run(scenario);
    return 0;
}
