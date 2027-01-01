/* Exercise the actual module entry and SDK exchange with memory-only providers. */
#include "fenestra_z63_sdk.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

enum { GATE = 1, MENU, CARD, MOTION };
enum { EXPORT = 1, RETRY, UNSUPPORTED, WRONG_FORMAT, BAD_META, BAD_COUNT, BAD_LOSS,
       NO_OP20, READ_FAILURE, SHORT, EXTRA, BAD_SIZE, BAD_VALUE, BAD_HIGH_COUNT,
       FAILED_OPEN, FAILED_HEADER, FAILED_WRITE, FAILED_CLOSE, FAILED_RENAME,
       STOP_OPEN, LOST_OPEN, STOP_ATTACH, STOP_WRITE, BUSY_STOP };

static void run(unsigned scenario) {
    const int restart = scenario < STOP_OPEN;
    const int success = scenario == EXPORT || scenario == RETRY;
    const unsigned kept = scenario == FAILED_CLOSE || scenario == FAILED_RENAME;
    unsigned attempts = 0;
    unsigned read_busy = 0, write_busy = 0, eof = 0;
    unsigned char data[5][176];
    for (size_t i = 0; i < sizeof(data); ++i)
        ((unsigned char *)data)[i] = (unsigned char)(43u*i + scenario);
    const char *grt = "A:\\DCIM\\100NV\\DSC_0001.grt";
    const FxZ63GyroClipMeta meta = {.version = 1, .id = 8, .tick_hz = 24000000,
        .samples = 5, .start_ticks = 1000, .duration_ticks = 48000, .rec_size = 12,
        .rec_file_type = 2, .sample_rate_hz = 1000, .gscale_ppb = 1000000,
        .fps_num = 30000, .fps_den = 1001, .fps_source = FX_Z63_GYRO_FPS_SRC_SETTING};
    const FxZ63GyroClipTiming timing = {500, 1000, 49000, 51000, 1, 8, 24000000, 7};
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .owner = 2, .generation = scenario,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_FILES,
        .event = FX_EVENT_TICK, .exchange = &ex};
    unsigned gate = 0, checked = 0, queried = 0, card = 0, motion = 0, opens = 0;
    unsigned samples = 0, fd = 0, closes = 0, removed = 0, renamed = 0, released = 0;
    unsigned finished = 0, stop_calls = 0, drained = 0, closed_menu = 0, closed_gate = 0;
    unsigned published = 0, detached = 0, seq = 0, close_busy = 0;
    unsigned written = 0;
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
                if (scenario == BUSY_STOP && !close_busy) {
                    assert(fd && !closes && !removed && !renamed);
                    fd = 0; /* DETACH discards the outstanding temporary. */
                }
                assert(motion && !fd);
                if (!close_busy++) r.result = FX_BUSY;
                else { motion = 0; ++detached; }
            } else if (q->arg[1] == CARD) {
                assert(!motion && card);
                checked = card = 0;
                if (restart && detached == 1) gate = 1;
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
                FxZ63GyroClip clip = {.id = 8, .tick_hz = 24000000, .samples = 5,
                    .start_ticks = 1000, .path = "A:\\DCIM\\100NV\\DSC_0001.NEV"};
                r.bytes = sizeof(clip);
                r.value[0] = 1;
                memcpy(r.data, &clip, sizeof(clip));
                break;
            }
            case FX_Z63_GYRO_CLIP_META:
                if (scenario == UNSUPPORTED) r.result = FX_ARGUMENT;
                else {
                    memcpy(r.data, &meta, sizeof(meta));
                    r.bytes = sizeof(meta) - (scenario == BAD_META);
                    r.value[0] = 1;
                }
                break;
            case FX_Z63_GYRO_CLIP_TIMING:
                memcpy(r.data, &timing, sizeof(timing));
                r.value[1] = scenario == WRONG_FORMAT ? 2 : 3;
                r.value[2] = scenario == BAD_COUNT ? 6 : meta.samples;
                r.value[3] = scenario == BAD_LOSS;
                r.bytes = sizeof(timing);
                r.value[0] = 1;
                break;
            case FX_Z63_GYRO_FILE_OPEN: {
                FxZ63GyroFileOpen file;
                memcpy(&file, q->data, sizeof(file));
                assert(gate && !opens && !fd && !strcmp(file.path,grt));
                if (scenario == FAILED_OPEN) { r.result = FX_IO; break; }
                r.value[0] = fd = 7;
                ++opens;
                if (scenario == STOP_OPEN || scenario == LOST_OPEN) api.event = FX_EVENT_STOP;
                if (scenario == LOST_OPEN) r = (FxServiceReply){0};
                break;
            }
            case FX_Z63_GYRO_CLIP_PACKETS: {
                FxZ63GyroClipRequest read;
                memcpy(&read, q->data, sizeof(read));
                assert(fd && read.id == 8 && read.max_samples == 4 && !eof);
                if (scenario == NO_OP20) { r.result = FX_ARGUMENT; break; }
                if (scenario == READ_FAILURE) { r.result = FX_IO; break; }
                if (scenario == RETRY && !read_busy++) { r.result = FX_BUSY; break; }
                unsigned n = samples ? meta.samples - samples : 4;
                if (samples && scenario == SHORT) n = 0;
                if (samples == meta.samples && scenario == EXTRA) {
                    r.value[0] = 1;
                    r.bytes = 176;
                    break;
                }
                r.value[0] = n;
                if (scenario == BAD_VALUE) ++r.value[0];
                if (scenario == BAD_HIGH_COUNT) r.value[0] |= UINT64_C(1) << 32;
                r.bytes = n * 176u;
                memcpy(r.data, data + samples, r.bytes);
                if (scenario == BAD_SIZE) --r.bytes;
                samples += n;
                if (!n) eof = 1;
                break;
            }
            case FX_Z63_GYRO_FILE_WRITE: {
                FxZ63GyroFileWrite write;
                memcpy(&write, q->data, sizeof(write));
                assert(write.handle == fd && fd);
                if (!written) {
                    assert(write.bytes == 144 && !memcmp(write.data,"M6GAGRY2",8));
                    assert(!memcmp(write.data+8,&meta,88) && !memcmp(write.data+96,&timing,48));
                    if (scenario == FAILED_HEADER) r.value[0] = FX_IO;
                } else {
                    assert(write.bytes == (samples == 4 ? 704u : 176u));
                    assert(!memcmp(write.data,(const unsigned char *)data + written - 144,write.bytes));
                    if (scenario == RETRY && !write_busy++) { r.result = FX_BUSY; break; }
                    if (scenario == FAILED_WRITE) r.value[0] = FX_IO;
                    if (scenario == STOP_WRITE || scenario == BUSY_STOP) api.event = FX_EVENT_STOP;
                }
                written += write.bytes;
                break;
            }
            case FX_Z63_GYRO_FILE_CLOSE: {
                if (scenario == BUSY_STOP) { r.result = FX_BUSY; break; }
                FxZ63GyroFileHandle h;
                memcpy(&h, q->data, sizeof(h));
                assert(fd && h.handle == (scenario == LOST_OPEN ? FX_Z63_GYRO_HANDLE_ANY : fd));
                fd = 0;
                if (scenario == FAILED_CLOSE) r.value[0] = FX_IO;
                ++closes;
                break;
            }
            case FX_Z63_GYRO_FILE_RENAME: {
                FxZ63GyroFileRename paths;
                memcpy(&paths, q->data, sizeof(paths));
                assert(!fd && eof && !renamed && written == 144+sizeof(data));
                assert(!strcmp(paths.from,grt) && !strcmp(paths.to,"A:\\DCIM\\100NV\\DSC_0001.graw"));
                ++attempts;
                if (scenario == FAILED_RENAME) r.value[0] = FX_IO;
                else ++renamed;
                break;
            }
            case FX_Z63_GYRO_FILE_REMOVE:
                assert(!fd && !renamed && !removed);
                assert(!strcmp((const char *)q->data,grt));
                ++removed;
                break;
            case FX_Z63_GYRO_CLIP_RELEASE:
                assert(!fd && opens == removed + renamed + kept);
                ++released;
                break;
            case FX_Z63_GYRO_PUBLISH: {
                FxZ63GyroPublish p;
                memcpy(&p, q->data, sizeof(p));
                assert(released && p.clips_done == (unsigned)success);
                if (success) assert(p.rows == 5 && !p.last_error);
                else if (scenario == NO_OP20 || scenario == UNSUPPORTED) assert(p.last_error == FX_ARGUMENT);
                else if (scenario == READ_FAILURE || scenario >= FAILED_OPEN) assert(p.last_error == FX_IO);
                else assert(p.last_error == FX_INTEGRITY);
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
    assert(finished == 2u && detached == 1u + restart);
    assert(closed_menu == 1 && closed_gate == 1 && drained == 2u * (scenario == EXPORT));
    if (scenario == BUSY_STOP) {
        assert(opens == 1 && !released && !published && !renamed);
        return;
    }
    if (scenario == RETRY) assert(read_busy == 4 && write_busy == 3);
    const int rejected = (scenario >= UNSUPPORTED && scenario <= BAD_LOSS) ||
                         scenario == FAILED_OPEN || scenario == STOP_ATTACH;
    assert(opens == (unsigned)!rejected && closes == opens);
    assert(released == (scenario != STOP_ATTACH) && removed + renamed + kept == opens);
    if (kept) assert(!removed && !renamed && attempts == (scenario == FAILED_CLOSE ? 0u : 3u));
    assert(renamed == (unsigned)success && published == (unsigned)restart);
}

int main(void) {
    for (unsigned scenario = EXPORT; scenario <= BUSY_STOP; ++scenario) run(scenario);
    return 0;
}
