/* Exercise the actual module entry and SDK exchange with memory-only providers. */
#include "fenestra_z63_sdk.h"
#include <assert.h>
#include <string.h>

extern int fenestra_module_entry(const FxModuleServices *);

enum { GATE = 1, MENU, CARD, MOTION };
enum { EXPORT = 1, STOP_OPEN, LOST_OPEN, STOP_ATTACH, DUAL, LOST_RAW_OPEN, STOP_RAW, BUSY_STOP,
       RAW_BAD_SAMPLE, RAW_WRITE_ERROR, RAW_CLOSE_ERROR, RAW_RENAME_ERROR, CSV_RENAME_ERROR,
       VR_OK, VR_FULL, VR_SHORT, VR_BAD_INDEX, VR_WRITE, VR_CLOSE, VR_RENAME, VR_OPEN,
       VR_REMOVE_ERROR, VR_REMOVE_REFUSED, VR_LOST_OPEN, VR_STOP, VR_BAD_V1_RATIO,
       VR2_OK, VR2_BUSY, VR2_NO_HISTORY, VR2_NO_RESULTS, VR2_REPEAT, VR2_GAP, VR2_EMPTY,
       VR2_BAD_HEADER, VR2_BAD_RATIO, VR2_CATCHUP_RATIO, VR2_BAD_KIND, VR2_BAD_FLAGS1,
       VR2_BAD_FLAGS2, VR2_RESERVED, VR2_OBSERVED, VR2_SHORT, VR2_EXTRA, VR2_BAD_BYTES,
       VR2_READ_ERROR, VR2_WRITE_ERROR, VR2_STOP };

static void run(unsigned scenario) {
    const int raw = scenario >= DUAL;
    const int vr = scenario >= VR_OK;
    const int v2 = scenario >= VR2_OK;
    const int vr_stop = scenario == VR_LOST_OPEN || scenario == VR_STOP || scenario == VR2_STOP;
    const int refused = scenario == VR_REMOVE_REFUSED;
    const int restart = scenario == EXPORT || scenario == DUAL ||
                        (scenario >= RAW_BAD_SAMPLE && !vr_stop);
    const int success = scenario == EXPORT || scenario == DUAL || scenario == VR_OK ||
                        scenario == VR_FULL || (v2 && scenario <= VR2_EMPTY);
    const int malformed = scenario == RAW_BAD_SAMPLE || scenario == VR_SHORT ||
                          scenario == VR_BAD_INDEX || scenario == VR_BAD_V1_RATIO ||
                          (scenario >= VR2_BAD_HEADER && scenario <= VR2_BAD_BYTES);
    const char *gvt = "A:\\DCIM\\100NV\\DSC_0001.gvt";
    unsigned vr_bytes = 0, vr_rows = 0, vr_fd = 0, vr_commit = 0, vr_attempted = 0;
    const unsigned total = scenario == VR_FULL || scenario == VR2_NO_HISTORY || scenario == VR2_EMPTY ? 0 : 8;
    const unsigned overflow = total ? 0 : 3;
    const unsigned header = v2 ? 176u : 160u;
    const unsigned count = !v2 || scenario == VR2_NO_RESULTS || scenario == VR2_EMPTY ? 0 : 5;
    const unsigned result_lost = scenario == VR2_EMPTY ? UINT32_MAX : 0;
    unsigned result_rows = 0, history_eof = 0, results_eof = 0, read_busy = 0, write_busy = 0;
    const char *grt = "A:\\DCIM\\100NV\\DSC_0001.grt";
    const FxZ63GyroClipMeta meta = {.version = 1, .id = 8, .tick_hz = 24000000,
        .samples = 3, .start_ticks = 1000, .duration_ticks = 48000, .rec_size = 12,
        .rec_file_type = 2, .sample_rate_hz = 1000, .gscale_ppb = 1000000,
        .fps_num = 30000, .fps_den = 1001, .fps_source = FX_Z63_GYRO_FPS_SRC_SETTING};
    const FxZ63GyroClipTiming timing = {500, 1000, 49000, 51000, 1, 8, 24000000, 7};
    FxZ63GyroRawWire data[] = {
        {1000, {1,-2,3,-32768,5,32767}, 0}, {25000, {4,-5,6,7,8,9}, 0},
        {49000, {7,-8,9,10,-11,12}, 0}};
    if (scenario == VR2_REPEAT) {
        memcpy(data[1].v, data[0].v, sizeof(data[0].v));
        memcpy(data[2].v, data[0].v, sizeof(data[0].v));
    }
    FxZ63GyroMotionWire packets[8] = {0};
    for (unsigned i = 0; i < 8; ++i) {
        FxZ63GyroMotionWire *row = &packets[i];
        row->index = i < 1 ? 0 : i < 7 ? 1 : 2;
        row->ticks = data[row->index].ticks;
        memcpy(row->v, data[row->index].v, sizeof(row->v));
        row->stamp = (i + 1) * 40000;
        row->previous = i * 40000;
        row->count = 5;
        row->flags = GYRO_M_HISTORY;
        row->history[0][2] = (int16_t)(i - 100);
        if (i == 0 || i >= 6) {
            row->flags |= GYRO_M_PRIMARY | GYRO_M_MATCH | GYRO_M_AUX | GYRO_M_PROFILE;
            memcpy(row->history[4], row->v + 3, 6);
            row->weight = 255;
            row->aux[0] = -32768;
            row->aux[1] = 32767;
            row->mode = 1;
            row->profile[2] = 4242;
            if (v2) row->flags |= (i == 0 ? 6u : 1u) << 8;
        }
    }
    if (scenario == VR2_REPEAT) {
        packets[7].stamp = packets[6].stamp;
        packets[7].previous = packets[7].count = 0;
        packets[7].flags = GYRO_M_PRIMARY | GYRO_M_REPEAT;
        memset(packets[7].history, 0, sizeof(packets[7].history));
    }
    if (scenario == VR2_GAP) packets[1].flags |= GYRO_M_GAP;
    if (scenario == VR_BAD_V1_RATIO) packets[0].flags |= 1u << 8;
    if (scenario == VR2_BAD_RATIO) packets[0].flags |= 7u << 8;
    if (scenario == VR2_CATCHUP_RATIO) packets[1].flags |= 1u << 8;
    FxZ63GyroResultWire results[5] = {0};
    for (unsigned i = 0; i < 5; ++i) {
        FxZ63GyroResultWire *r = results + i;
        r->ticks = 600u + 12500u * i; /* independent observations bracket the EVR samples */
        r->observed = i > 3 ? 3 : i;
        r->kind = 1u + i % 3u;
        r->flags = r->kind == 1 ? 11u : 7u;
        memcpy(r->v, data[i % 3].v, sizeof(r->v));
        memset(r->context, 0xb0 + i, sizeof(r->context));
        memset(r->data, 0xc0 + i, sizeof(r->data));
    }
    if (scenario == VR2_BAD_KIND) results[4].kind = 0;
    if (scenario == VR2_BAD_FLAGS1) results[0].flags = 4;
    if (scenario == VR2_BAD_FLAGS2) results[1].flags = 8;
    if (scenario == VR2_RESERVED) results[4].reserved = 1;
    if (scenario == VR2_OBSERVED) results[4].observed = 4;
    unsigned raw_fd = 0, raw_bytes = 0;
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
                if (refused && !close_busy) {
                    assert(opens == 1 && !removed && !renamed && !released);
                    ++removed; /* DETACH owns any temporary rejected by the service. */
                }
                if (scenario == BUSY_STOP && !close_busy) {
                    /* The real Port's shutdown discards both outstanding files on DETACH. */
                    assert(fd && raw_fd && !closes && !removed && !renamed);
                    fd = raw_fd = 0;
                }
                assert(motion && !fd && !raw_fd && !vr_fd);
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
                FxZ63GyroClip clip = {.id = 8, .tick_hz = 24000000, .samples = 3,
                    .start_ticks = 1000, .path = "A:\\DCIM\\100NV\\DSC_0001.NEV"};
                r.bytes = sizeof(clip);
                r.value[0] = 1;
                memcpy(r.data, &clip, sizeof(clip));
                break;
            }
            case FX_Z63_GYRO_CLIP_META:
                if (!raw) r.result = FX_ARGUMENT;
                else {
                    memcpy(r.data, &meta, sizeof(meta));
                    r.bytes = sizeof(meta);
                    r.value[0] = 1;
                }
                break;
            case FX_Z63_GYRO_CLIP_TIMING:
                assert(raw);
                memcpy(r.data, &timing, sizeof(timing));
                if (vr) {
                    r.value[1] = v2 ? 2 : 1;
                    r.value[2] = total | ((uint64_t)(scenario == VR2_BAD_HEADER ? 16384u : count) << 32);
                    r.value[3] = overflow | ((uint64_t)result_lost << 32);
                }
                r.bytes = sizeof(timing);
                r.value[0] = 1;
                break;
            case FX_Z63_GYRO_FILE_OPEN: {
                FxZ63GyroFileOpen file;
                memcpy(&file, q->data, sizeof(file));
                if (vr && !vr_attempted && scenario != VR2_BAD_HEADER) {
                    vr_attempted = 1;
                    assert(!fd && !raw_fd && !strcmp(file.path, gvt));
                    if (scenario == VR_OPEN) { r.result = FX_IO; break; }
                    r.value[0] = vr_fd = 9;
                    ++opens;
                    if (scenario == VR_LOST_OPEN) {
                        api.event = FX_EVENT_STOP;
                        r = (FxServiceReply){0};
                    }
                    break;
                }
                assert(!vr_fd && (!vr || vr_commit || removed || scenario == VR_OPEN || scenario == VR2_BAD_HEADER));
                if (raw && fd) {
                    assert(gate && !raw_fd && !strcmp(file.path, grt));
                    r.value[0] = raw_fd = 8;
                    ++opens;
                    if (scenario == LOST_RAW_OPEN) {
                        api.event = FX_EVENT_STOP;
                        r = (FxServiceReply){0};
                    }
                    break;
                }
                assert(gate && !fd && !strcmp(file.path, tmp));
                r.value[0] = fd = 7;
                ++opens;
                if (scenario == STOP_OPEN || scenario == LOST_OPEN) api.event = FX_EVENT_STOP;
                if (scenario == LOST_OPEN) r = (FxServiceReply){0};
                break;
            }
            case FX_Z63_GYRO_CLIP_MOTION: {
                FxZ63GyroClipRequest read;
                memcpy(&read, q->data, sizeof(read));
                assert(vr_fd && !raw_fd && !fd && read.id == 8 && read.max_samples == 7);
                assert(!history_eof);
                unsigned n = total - vr_rows;
                if (n > 7) n = 7;
                if (scenario == VR_SHORT && vr_rows) n = 0;
                if (scenario == VR_BAD_INDEX) packets[0].index = 3;
                r.value[0] = n;
                r.bytes = n * sizeof(*packets);
                memcpy(r.data, packets + vr_rows, r.bytes);
                vr_rows += n;
                if (!n) history_eof = 1u;
                break;
            }
            case FX_Z63_GYRO_CLIP_RESULTS: {
                FxZ63GyroClipRequest read;
                memcpy(&read, q->data, sizeof(read));
                assert(v2 && vr_fd && !raw_fd && !fd && history_eof && !results_eof);
                assert(vr_rows == total && read.id == 8 && read.max_samples == 4);
                if (scenario == VR2_BUSY && !read_busy++) { r.result = FX_BUSY; break; }
                if (scenario == VR2_READ_ERROR && result_rows) { r.result = FX_IO; break; }
                unsigned n = count - result_rows;
                if (n > 4) n = 4;
                if (scenario == VR2_SHORT && result_rows) n = 0;
                if (scenario == VR2_EXTRA && !n) {
                    r.bytes = sizeof(*results);
                    r.value[0] = 1;
                    memcpy(r.data, results, r.bytes);
                    break;
                }
                r.bytes = n * sizeof(*results);
                r.value[0] = n;
                memcpy(r.data, results + result_rows, r.bytes);
                if (scenario == VR2_BAD_BYTES) --r.bytes;
                result_rows += n;
                if (!n) results_eof = 1u;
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
            case FX_Z63_GYRO_CLIP_RAW_SAMPLES: {
                FxZ63GyroClipRequest read;
                memcpy(&read, q->data, sizeof(read));
                assert(raw && fd && raw_fd && read.id == 8 && read.max_samples == 31);
                if (samples < 3) {
                    FxZ63GyroRawWire row = data[samples++];
                    if (scenario == RAW_BAD_SAMPLE) row.reserved = 1;
                    memcpy(r.data, &row, sizeof(row));
                    r.bytes = sizeof(row);
                    r.value[0] = 1;
                }
                break;
            }
            case FX_Z63_GYRO_FILE_WRITE: {
                FxZ63GyroFileWrite w;
                memcpy(&w, q->data, sizeof(w));
                if (vr_fd) {
                    assert(vr_fd == w.handle && !fd && !raw_fd);
                    if (!vr_bytes) {
                        const uint32_t trailer[] = {v2 ? 2u : 1u, 96, total, overflow, 1, 176, count, result_lost};
                        assert(w.bytes == header && !memcmp(w.data, v2 ? "M6GAVR02" : "M6GAVR01", 8));
                        assert(!memcmp(w.data + 8, &meta, 88) && !memcmp(w.data + 96, &timing, 48));
                        assert(!memcmp(w.data + 144, trailer, header - 144));
                    } else if (!history_eof) {
                        assert(w.bytes == (vr_rows == 7 ? 7u : 1u) * 96u);
                        assert(!memcmp(w.data, (const char *)packets + vr_bytes - header, w.bytes));
                        if (scenario == VR_WRITE) r.value[0] = FX_IO;
                        if (scenario == VR_STOP) api.event = FX_EVENT_STOP;
                    } else {
                        unsigned offset = vr_bytes - header - total * 96;
                        assert(v2 && w.bytes == (result_rows == 4 ? 4u : 1u) * 176);
                        assert(offset + w.bytes == result_rows * 176);
                        assert(!memcmp(w.data, (const char *)results + offset, w.bytes));
                        if (scenario == VR2_BUSY && !write_busy++) { r.result = FX_BUSY; break; }
                        if (scenario == VR2_WRITE_ERROR) r.value[0] = FX_IO;
                        if (scenario == VR2_STOP) api.event = FX_EVENT_STOP;
                    }
                    vr_bytes += w.bytes;
                    break;
                }
                if (raw_fd && w.handle == raw_fd) {
                    if (raw_bytes == 0) {
                        assert(w.bytes == 144 && !memcmp(w.data, "M6GAGRY1", 8));
                        assert(!memcmp(w.data + 8, &meta, 88) && !memcmp(w.data + 96, &timing, 48));
                    } else {
                        assert(w.bytes == 24 && raw_bytes == 144 + (samples - 1) * 24);
                        assert(!memcmp(w.data, &data[samples - 1], 24));
                        if (scenario == STOP_RAW || scenario == BUSY_STOP) api.event = FX_EVENT_STOP;
                        if (scenario == RAW_WRITE_ERROR) r.value[0] = FX_IO;
                    }
                    raw_bytes += w.bytes;
                    break;
                }
                size_t n = strlen(output);
                assert(fd && fd == w.handle && n + w.bytes < sizeof(output));
                memcpy(output + n, w.data, w.bytes);
                break;
            }
            case FX_Z63_GYRO_FILE_CLOSE: {
                if (scenario == BUSY_STOP) {
                    r.result = FX_BUSY;
                    break;
                }
                FxZ63GyroFileHandle h;
                memcpy(&h, q->data, sizeof(h));
                if (vr_fd) {
                    assert(!fd && !raw_fd);
                    assert(h.handle == vr_fd || (scenario == VR_LOST_OPEN && h.handle == FX_Z63_GYRO_HANDLE_ANY));
                    if (scenario == VR_CLOSE) r.value[0] = FX_IO;
                    vr_fd = 0;
                } else if (fd) {
                    assert(h.handle == fd || (!raw_fd && h.handle == FX_Z63_GYRO_HANDLE_ANY));
                    fd = 0;
                } else {
                    assert(raw_fd && (h.handle == raw_fd || h.handle == FX_Z63_GYRO_HANDLE_ANY));
                    raw_fd = 0;
                    if (scenario == RAW_CLOSE_ERROR) r.value[0] = FX_IO;
                }
                ++closes;
                break;
            }
            case FX_Z63_GYRO_FILE_RENAME: {
                FxZ63GyroFileRename paths;
                memcpy(&paths, q->data, sizeof(paths));
                assert(!fd && !raw_fd && opens == closes);
                if (vr && !strcmp(paths.from, gvt)) {
                    assert(!vr_fd && !renamed && history_eof && (results_eof == (unsigned)v2));
                    assert(vr_bytes == header + total * 96 + count * 176);
                    assert(!strcmp(paths.to, "A:\\DCIM\\100NV\\DSC_0001.gvr"));
                    if (scenario == VR_RENAME || scenario == VR_REMOVE_ERROR || refused) r.value[0] = FX_IO;
                    else { ++vr_commit; ++renamed; }
                    break;
                }
                if (raw && renamed == vr_commit) {
                    assert(raw_bytes == 144 + sizeof(data) && !strcmp(paths.from, grt));
                    assert(!strcmp(paths.to, "A:\\DCIM\\100NV\\DSC_0001.graw"));
                    if (scenario == RAW_RENAME_ERROR) r.value[0] = FX_IO;
                    else ++renamed;
                    break;
                }
                assert(!strcmp(paths.from, tmp));
                if (scenario == CSV_RENAME_ERROR) {
                    r.value[0] = FX_IO;
                    break;
                }
                assert(!strcmp(paths.to, "A:\\DCIM\\100NV\\DSC_0001.gcsv"));
                if (raw) assert(strstr(output, "# fps,30000/1001\n") && strstr(output, ",uncalibrated\n"));
                if (raw) assert(strstr(output, "# sample_rate_hz,1000\n# rate_basis,observation_rows\n"));
                if (!vr_commit) assert(!strstr(output, "# matched_packet_hz,"));
                else if (!total || scenario == VR2_GAP) assert(strstr(output, "# matched_packet_hz,unknown\n"));
                else if (scenario == VR2_REPEAT) {
                    assert(strstr(output, "# fresh_matches,2\n# repeated_packets,1\n# usable_history_points,35\n"));
                    assert(strstr(output, "# matched_packet_hz,4.167\n"));
                } else {
                    assert(strstr(output, "# fresh_matches,3\n# repeated_packets,0\n# usable_history_points,40\n"));
                    assert(strstr(output, "# matched_packet_hz,7.143\n"));
                }
                assert(strstr(output, scenario == VR2_REPEAT ?
                    "t,gx,gy,gz\n0,1,-2,3\n24000,1,-2,3\n48000,1,-2,3\n" :
                    "t,gx,gy,gz\n0,1,-2,3\n24000,4,-5,6\n48000,7,-8,9\n"));
                ++renamed;
                break;
            }
            case FX_Z63_GYRO_FILE_REMOVE:
                assert(!fd && !raw_fd && opens == closes);
                assert(!strcmp((const char *)q->data, vr ? gvt : raw && !removed && !renamed ? grt : tmp));
                if (refused) { r.result = FX_INTERRUPTED; break; }
                if (scenario == VR_REMOVE_ERROR) r.value[0] = FX_STATE;
                ++removed;
                break;
            case FX_Z63_GYRO_CLIP_RELEASE:
                if (refused) { r.result = FX_STATE; break; }
                assert(!fd && !raw_fd && opens == removed + renamed);
                ++released;
                break;
            case FX_Z63_GYRO_PUBLISH: {
                FxZ63GyroPublish p;
                memcpy(&p, q->data, sizeof(p));
                assert(released == !refused && p.clips_done == (unsigned)success);
                if (scenario == VR_REMOVE_ERROR) assert(samples == 3 && p.commit_rc == FX_STATE);
                if (refused) assert(!samples && p.commit_rc == FX_STATE);
                if (success) assert(p.rows == 3 && !p.last_error);
                else assert(p.last_error == (malformed ? FX_INTEGRITY : FX_IO));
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
        assert(opens == 2 && !released && !published && !renamed);
        return;
    }
    if (vr) {
        assert(opens == (vr_stop || refused ? 1u : scenario == VR_OPEN || scenario == VR2_BAD_HEADER ? 2u : 3u)
               && closes == opens);
        if (scenario == VR2_BUSY) assert(read_busy == 4 && write_busy == 3);
        assert(released == !refused && published == (unsigned)restart);
        assert(renamed == (success ? 3u : vr_stop || refused ? 0u : 2u) && removed + renamed == opens);
        return;
    }
    assert(opens == (unsigned)(scenario != STOP_ATTACH) + raw && closes == opens);
    assert(released == (scenario != STOP_ATTACH) && removed + renamed == opens);
    assert(renamed == (success ? opens : (scenario == CSV_RENAME_ERROR)));
    assert(published == (unsigned)restart);
}

int main(void) {
    for (unsigned scenario = EXPORT; scenario <= VR2_STOP; ++scenario) run(scenario);
    return 0;
}
