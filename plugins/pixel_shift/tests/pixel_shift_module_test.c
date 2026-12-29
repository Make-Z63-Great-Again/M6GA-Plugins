/* pixel_shift against stand-ins for the gate, menu and pixel shift services:
 * it follows the switch, scans only on explicit menu input. */
#include "menu2_fake_host.h"
#include "pixel_shift_file.h"
#include "pixel_shift_menu.h"
#include "pixel_shift_nef_fixture.h"

#include <stdio.h>
#include <string.h>

#define GATE_BINDING UINT64_C(0x2222)
#define PIXEL_BINDING UINT64_C(0x3333)
#define FEATURE_ID 25u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on, gate_sets, gate_saves, no_card;
static uint32_t menu_opens, pixel_opens, pixel_closes, scans, scan_ends, statuses;
static uint32_t scanning, running, steps;
static uint32_t preference, frames, cursor, duplicate, bad_count, invalid_busy, runs, selections;
static uint32_t done, incomplete, empty_file, wrong_type;
static uint32_t reads, completed_inputs, old_port, short_reply, mixed, ordinary, runner_flag;
static uint32_t cancel_fail, cancels_since_open;
static FxZ63PixelShiftSelection selected;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

/* In-memory callbacks only. A failed begin is followed by abort. */
static int temp_exists;
static unsigned opened, removed;
static int file_exists(void *ctx, const char *path) {
    (void)ctx;
    return strstr(path, PXS_NEFX_TEMP_SUFFIX) ? temp_exists : 0;
}
static int file_open(void *ctx, const char *path) {
    (void)ctx; (void)path; ++opened; return 7;
}
static int file_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length) {
    (void)ctx; (void)fd; (void)bytes; (void)length; return 0;
}
static int file_close(void *ctx, int fd) { (void)ctx; (void)fd; return 0; }
static int file_rename(void *ctx, const char *from, const char *to) {
    (void)ctx; (void)from; (void)to; return -1;
}
static int file_remove(void *ctx, const char *path) {
    (void)ctx; (void)path; ++removed; return 0;
}
static void test_private_staging(void) {
    const FxPixelNefxFileOps ops = {NULL, file_open, file_write, file_close,
                                    file_exists, file_rename, file_remove};
    FxPixelNefxFileSink file;
    nefx_sink sink;
    const nefx_output out = {.width = 2u, .height = 2u, .sample_bits = 14u,
                             .channels = 1u, .byte_count = 8u};
    CHECK(!fx_pixel_nefx_file_sink_prepare(&file, &ops, "X.NEF", 4u));
    CHECK(!fx_pixel_nefx_file_sink_prepare(&file, &ops, "X_MERGED.NEFX", 4u));
    CHECK(fx_pixel_nefx_file_sink_prepare(&file, &ops, "X_MERGED.FNX1", 4u));
    fx_pixel_nefx_file_sink_bind(&file, &sink);
    for (temp_exists = -1; temp_exists <= 1; temp_exists += 2) {
        CHECK(sink.begin(sink.ctx, &out) != 0);
        sink.abort(sink.ctx);
        CHECK(!opened && !removed);
    }
    temp_exists = 0;
    CHECK(sink.begin(sink.ctx, &out) == 0);
    sink.abort(sink.ctx);
    CHECK(opened == 1u && removed == 1u);
}

/* The production module sees only one asynchronous reply at a time. */
static uint8_t encoded[LENGTH], history[PXS_MAX_FRAMES][FX_Z63_PIXEL_SHIFT_HISTORY];
static uint32_t pipeline, previous, history_bytes, slices, staged, commits, cancelled;

static uint32_t expected_size(void) {
    uint32_t width = frames < 16u ? 6063u : 12126u;
    uint32_t height = frames == 4u ? 4039u : frames == 8u ? 4037u : frames == 16u ? 8078u : 8074u;
    return 512u + width * height * 6u;
}

static void transfer(const FxServiceRequest *q, FxServiceReply *a) {
    if (q->arg[2] == FX_Z63_PIXEL_SHIFT_RUN) {
        FxZ63PixelShiftRun r;
        memcpy(&r, q->data, sizeof(r));
        CHECK(r.count == frames && r.number == 101u && r.output_bytes == expected_size());
        CHECK(r.history_bytes && r.history_bytes <= sizeof(history[0]));
        previous = UINT32_MAX;
        history_bytes = r.history_bytes;
        slices = staged = 0;
        ++runs;
        a->value[0] = FX_Z63_PIXEL_SHIFT_IO;
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SLICE) {
        FxZ63PixelShiftSlice r;
        memcpy(&r, q->data, sizeof(r));
        CHECK(r.scan_index == slices % frames && r.offset >= FIX_STRIP &&
              r.offset + r.bytes <= FIX_STRIP + LENGTH && !r.reserved);
        void *state = (void *)(uintptr_t)r.history;
        if (previous != UINT32_MAX) memcpy(history[previous], state, history_bytes);
        if (slices >= frames) memcpy(state, history[r.scan_index], history_bytes);
        previous = r.scan_index;
        memcpy((void *)(uintptr_t)r.input, encoded + (r.offset - FIX_STRIP), r.bytes);
        ++slices;
        a->value[0] = r.bytes;
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_STAGE) {
        FxZ63PixelShiftStage r;
        memcpy(&r, q->data, sizeof(r));
        CHECK(r.offset == staged && r.bytes && r.bytes <= FX_Z63_PIXEL_SHIFT_WINDOW);
        const uint8_t *data = (const uint8_t *)(uintptr_t)r.address;
        if (!staged) CHECK(r.bytes == 512u && !memcmp(data, "II*\0\x08\0\0\0", 8u));
        else {
            uint32_t i = 0;
            while (i < r.bytes && data[i] == (2734u & 255u) && data[i+1] == (2734u >> 8)) i += 2u;
            CHECK(i == r.bytes);
        }
        staged += r.bytes;
        a->value[0] = r.bytes;
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_COMMIT) {
        CHECK(staged == expected_size() && slices == frames * (frames < 16u ? 506u : frames == 16u ? 2020u : 2019u));
        a->value[0] = staged;
        ++commits;
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_CANCEL) {
        ++cancelled;
        ++cancels_since_open;
        if (cancel_fail) a->result = FX_IO;
    }
    else CHECK(0);
}

static void pixel_call(const FxServiceRequest *q, FxServiceReply *a) {
    a->result = (uint32_t)FX_OK;
    if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SCAN_BEGIN) {
        ++scans;
        cursor = 0u;
        if (no_card) {
            a->result = (uint32_t)FX_IO;
            return;
        }
        FxZ63PixelShiftScanBegin begin = {preference, 0u};
        memcpy(a->data, &begin, sizeof(begin));
        a->bytes = (uint32_t)sizeof(begin);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        FxZ63PixelShiftScanEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.index = UINT32_MAX;
        if (cursor < frames) {
            entry.index = cursor++;
            entry.has_entry = 1u;
            entry.bytes_low = empty_file ? 0u : pipeline ? FIX_STRIP + LENGTH : FIX_SIZE;
            snprintf(entry.path, sizeof(entry.path), "A:\\DCIM\\DSC_%04u.%s",
                     duplicate ? 1u : frames - cursor, wrong_type ? "jpg" : "nef");
        }
        entry.count = cursor + bad_count;
        entry.done = !scanning && cursor == frames;
        memcpy(a->data, &entry, sizeof(entry));
        a->bytes = (uint32_t)sizeof(entry);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_STATUS || q->arg[2] == FX_Z63_PIXEL_SHIFT_STEP) {
        FxZ63PixelShiftStatus status = {0};
        if (q->arg[2] == FX_Z63_PIXEL_SHIFT_STEP) ++steps;
        else ++statuses;
        status.busy = running;
        status.runner_present = running || runner_flag;
        if (pipeline) a->value[0] = FX_Z63_PIXEL_SHIFT_IO;
        if (invalid_busy) status.runner_present = 0u;
        status.merge_state = running ? FX_Z63_PIXEL_SHIFT_RUNNING : FX_Z63_PIXEL_SHIFT_IDLE;
        if (done) {
            status.merge_state = FX_Z63_PIXEL_SHIFT_DONE;
            status.runner_present = incomplete;
            status.progress_total = 8u;
            status.progress_staged = 8u - incomplete;
        }
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SELECT) {
        ++selections;
        CHECK(q->bytes == sizeof(selected));
        memcpy(&selected, q->data, sizeof(selected));
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_READ) {
        FxZ63PixelShiftRead r;
        CHECK(q->bytes == sizeof(r) && !scanning);
        if (!gate_on) { a->result = FX_INTERRUPTED; return; }
        memcpy(&r, q->data, sizeof(r));
        if (pipeline) {
            make_nef(frames, r.scan_index + 1u);
            word(FIX_CFA + 118u, LENGTH);
            if (r.offset >= FIX_STRIP) {
                memcpy(a->data, encoded + (r.offset - FIX_STRIP), r.bytes);
                if (r.offset == FIX_STRIP + LENGTH - 2u) ++completed_inputs;
            } else memcpy(a->data, nef + r.offset, r.bytes);
            a->bytes = r.bytes;
            return;
        }
        CHECK(!r.reserved && r.bytes && r.bytes <= sizeof(a->data) && r.offset <= FIX_SIZE - r.bytes);
        CHECK(r.scan_index == selected.scan_index[completed_inputs]);
        ++reads;
        if (old_port) { a->result = FX_ARGUMENT; return; }
        make_nef(selected.count, selected.count - completed_inputs);
        if (ordinary) word(FIX_DATA + 1764, 0u);
        if (mixed && completed_inputs == 1u) word(FIX_DATA + 1604, 124u);
        memcpy(a->data, nef + r.offset, r.bytes);
        a->bytes = r.bytes - short_reply;
        if (r.offset == FIX_SIZE - 2u) ++completed_inputs;
    } else if (pipeline && q->arg[2] >= FX_Z63_PIXEL_SHIFT_RUN) {
        transfer(q, a);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_RUN) {
        ++runs;
        a->result = (uint32_t)FX_CAPABILITY;
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SCAN_END) {
        ++scan_ends;
    }
}

static void answer(void) {
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof(a));
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_EVENT) {
        CHECK(api.event == FX_EVENT_STOP && !fake_menu_handle(&menu, "pxshift.retouch"));
        a.result = FX_EMPTY;
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        a.result = (uint32_t)FX_OK;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
        if (strcmp(name, FX_Z63_GATE_BINDING) == 0) {
            a.value[0] = GATE_BINDING;
        } else if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
            a.value[0] = FAKE_MENU_BINDING;
            ++menu_opens;
        } else if (strcmp(name, FX_Z63_PIXEL_SHIFT_BINDING) == 0 && gate_on) {
            a.value[0] = PIXEL_BINDING;
            ++pixel_opens;
            cancels_since_open = 0u;
        } else {
            a.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[1] == PIXEL_BINDING) {
            CHECK(cancels_since_open > 0u);
            ++pixel_closes;
            cancels_since_open = 0u;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == GATE_BINDING) {
        FxZ63GateRequest gate;
        memcpy(&gate, q->data, sizeof(gate));
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == FX_Z63_GATE_GET) {
            CHECK(gate.id_code == FEATURE_ID);
            a.value[0] = gate_on;
        } else if (q->arg[2] == FX_Z63_GATE_LOOKUP) {
            a.value[0] = FEATURE_ID;
        } else if (q->arg[2] == FX_Z63_GATE_SET) {
            gate_on = gate.value;
            ++gate_sets;
        } else {
            ++gate_saves;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == PIXEL_BINDING) {
        pixel_call(q, &a);
    }
    exchange.reply = a;
}

static uint32_t step_ms = 10u;
static void run(uint32_t ms) {
    for (uint32_t i = 0u; i < ms; i += step_ms) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += step_ms;
    }
}

static void act(uint32_t value) {
    api.event = FX_EVENT_ACTION;
    api.event_value = value;
    run(step_ms);
    api.event = 0u;
    run(500u);
}

static void press(uint32_t item) {
    uint32_t h = fake_menu_handle(&menu, "pxshift.retouch");
    CHECK(h && fake_menu_row(&menu, h)->enabled);
    CHECK(fake_menu_press(&menu, "pxshift.retouch", item));
    run(650u);
    CHECK(!menu.press_ready);
}

static void select_four(void) {
    for (uint32_t i = 0; i < 4; ++i) press(5u + i);
    CHECK(selected.count == 4u);
    completed_inputs = 0;
    press(3u);
}

static void check_merge(void) {
    const uint32_t cancel_base = cancelled;
    ++api.generation;
    api.capabilities |= FX_SDK_MEMORY | FX_SDK_FILES;
    api.event = 0u;
    menu = (FakeMenu){0};
    exchange = (FxServiceExchange){0};
    pipeline = gate_on = runner_flag = 1u;
    frames = 4;
    he_stream_fixture(encoded);
    run(4000u);
    CHECK(menu.live_count == 2u && menu.list_sets);
    CHECK(fake_menu_enter_list(&menu, "pxshift.retouch"));
    press(2u); /* Explicit scan from the native list. */
    /* Keep the open list across a same-size scan, including an armed save. */
    uint32_t handle = menu.open_list, before = scans;
    select_four();
    scanning = 1u;
    press(2u);
    CHECK(scans == before + 1u && menu.open_list == handle);
    CHECK(!fake_menu_press(&menu, "pxshift.retouch", 4u));
    CHECK(!fake_menu_press(&menu, "pxshift.retouch", 5u));
    scanning = 0u;
    /* The scan has finished, but the first status reply has not been taken.
     * Even a generic action in this window must not select a new frame. */
    before = statuses;
    for (unsigned i = 0; i < 100 && before == statuses; ++i) run(step_ms);
    CHECK(statuses == before + 1u);
    before = selections;
    act(16u);
    CHECK(selections == before);
    CHECK(menu.open_list == handle && fake_menu_handle(&menu, "pxshift.retouch") == handle);
    if (failures) return;
    press(4u);
    CHECK(!runs && !completed_inputs);
    select_four();
    CHECK(!runs);
    press(4u);
    run(1800u);
    CHECK(runs == 1u && slices && !commits);
    press(3u); /* Cancel after the DNG header was staged. */
    CHECK(cancelled == cancel_base + 1u && !commits);
    press(2u);
    run(1000u);
    select_four();
    press(4u);
    step_ms = 1u;
    for (unsigned n = 0; n < 22000u && !commits; ++n) run(1u);
    CHECK(runs == 2u && commits == 1u && cancelled == cancel_base + 1u);
    step_ms = 10u;
    run(2000u);
    CHECK(!menu.bad_requests && commits == 1u);
    api.event = FX_EVENT_STOP;
    run(400u);
    CHECK(!fake_menu_handle(&menu, "pxshift.retouch"));
    for (preference = 1; preference <= 3; ++preference) {
        ++api.generation;
        api.event = FX_EVENT_TICK;
        menu = (FakeMenu){0};
        exchange = (FxServiceExchange){0};
        frames = 4u << preference;
        run(5500u);
        CHECK(fake_menu_enter_list(&menu, "pxshift.retouch"));
        press(2u);
        run(3000u);
        for (unsigned i = 0; i < frames; ++i) {
            if (i && !(i % 4u)) press(9u);
            press(5u + i % 4u);
        }
        CHECK(selected.count == frames);
        press(3u);
        CHECK(commits == preference);
        uint32_t merge_cancels = cancelled;
        press(4u);
        step_ms = 1u;
        for (unsigned n = 0; n < 130000u && commits == preference && !failures; ++n) run(1u);
        CHECK(commits == preference + 1u && cancelled == merge_cancels && !menu.bad_requests);
        run(20u);
        api.event = FX_EVENT_STOP;
        run(50u);
        CHECK(!fake_menu_handle(&menu, "pxshift.retouch"));
        step_ms = 10u;
        if (failures) break;
    }
}

int main(void) {
    test_private_staging();
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.owner = 7u;
    api.generation = 1u;
    api.time_ms = 1000u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    /* Off: one menu row, and nothing asked from the pixel shift service. */
    run(5000u);
    CHECK(menu.live_count == 1u && menu_opens == 1u && pixel_opens == 0u);

    /* Only an explicit scan action may enumerate files. */
    gate_on = 1u;
    run(5000u);
    CHECK(scans == 0u);
    act(4u);
    run(5000u);
    CHECK(pixel_opens == 1u && scans == 1u && statuses > 2u && menu_opens == 1u);
    running = 1u;
    run(1000u);
    CHECK(steps > 0u);
    /* A gate check must allow progress even if replies come slowly. */
    step_ms = 200u;
    uint32_t before = steps;
    run(12000u);
    CHECK(steps > before + 1u);
    step_ms = 10u;

    /* Off: the binding is given back; the switch is not written. */
    gate_on = 0u;
    run(5000u);
    CHECK(pixel_closes == 1u && pixel_opens == 1u && gate_sets == 0u);
    running = 0u;
    gate_on = 1u;
    run(3000u);
    CHECK(fake_menu_enter_list(&menu, "pxshift.retouch"));
    scanning = 1u;
    act(4u);
    run(3000u);
    CHECK(scans == 2u);
    CHECK(!fake_menu_press(&menu, "pxshift.retouch", 5u));
    CHECK(!selections && !reads && !runs);
    gate_on = 0u;
    run(3000u);
    CHECK(pixel_closes == 2u && !menu.open_list && !menu.press_ready);
    scanning = 0u;

    /* A failed scan waits for another explicit request. */
    no_card = 1u;
    scans = 0u;
    gate_on = 1u;
    run(2000u);
    act(4u);
    run(10000u);
    CHECK(scans == 1u && pixel_opens == 3u && gate_on == 1u);
    CHECK(fake_menu_enter_list(&menu, "pxshift.retouch"));
    CHECK(fake_menu_press(&menu, "pxshift.retouch", 5u));
    no_card = 0u;
    frames = 1u;
    act(4u);
    run(3000u);
    CHECK(statuses > 2u && menu.open_list && !menu.press_ready && !selections);
    press(5u);
    CHECK(selected.count == 1u && selected.scan_index[0] == 0u);

    /* Exercise the real client against paged, reverse-order wire entries. */
    frames = 32u;
    act(4u);
    run(2000u);
    for (uint32_t group = 4u; group <= 32u; group *= 2u) {
        if (group == 16u) {
            preference = 2u; /* Adopt the stock camera setting on a fresh scan. */
            act(4u);
            run(2000u);
            preference = 0u;
        } else if (group > 4u) act(PXM_ACTION_CYCLE_SIZE);
        for (uint32_t i = 0u; i < group; ++i) act(16u + i);
        CHECK(selected.count == group);
        for (uint32_t i = 0u; i < group; ++i) CHECK(selected.scan_index[i] == 31u - i);
        CHECK(!reads);
        if (group == 4u) {
            /* The scan and selection remain available without file access. */
            act(PXM_ACTION_MERGE);
            CHECK(!reads && !runs);
            api.capabilities |= FX_SDK_FILES;
        }
        completed_inputs = 0;
        act(PXM_ACTION_MERGE);
        run(12000u);
        CHECK(!runs && completed_inputs == group && reads == group * 9u);
        reads = 0;
    }
    /* A runner bit is not evidence of group membership or displacement. */
    runner_flag = ordinary = 1u;
    completed_inputs = 0;
    act(PXM_ACTION_MERGE);
    run(1500u);
    CHECK(completed_inputs == 1u && reads == 9u && !runs);
    ordinary = reads = 0;
    runner_flag = mixed = 1u;
    completed_inputs = 0;
    act(PXM_ACTION_MERGE);
    run(1500u);
    CHECK(completed_inputs == 2u && reads == 18u && !runs);
    runner_flag = mixed = reads = completed_inputs = 0;
    old_port = 1;
    act(PXM_ACTION_MERGE);
    CHECK(reads == 1 && !runs);
    old_port = 0;
    short_reply = 1;
    act(PXM_ACTION_MERGE);
    CHECK(reads == 2 && !runs);
    short_reply = 0;
    uint32_t prior = steps;
    invalid_busy = running = 1u;
    run(2000u);
    CHECK(steps == prior);
    invalid_busy = running = 0u;
    run(2000u);
    /* A full count without a runner and a partial count with one both fail. */
    /* The idle reply is waiting when the action arrives. It must not authorize it. */
    before = statuses;
    for (unsigned i = 0; i < 100 && statuses == before; ++i) run(step_ms);
    CHECK(statuses == before + 1u);
    uint32_t last = selections;
    done = 1u;
    act(PXM_ACTION_CLEAR);
    run(1500u);
    CHECK(selections == last);
    incomplete = 1u;
    act(PXM_ACTION_CLEAR);
    run(1500u);
    CHECK(selections == last);
    done = incomplete = 0u;
    run(2000u);
    running = 1u;
    act(PXM_ACTION_CLEAR);
    running = 0u;
    run(1500u);
    CHECK(selections == last); /* Do not replay the rejected clear when idle. */
    frames = 4u;
    duplicate = 1u;
    act(4u);
    run(2500u);
    act(16u);
    CHECK(selections == last);
    duplicate = 0u;
    empty_file = 1u;
    before = scans;
    act(4u);
    run(3500u);
    CHECK(scans == before + 1u);
    empty_file = 0u;
    wrong_type = 1u;
    before = scans;
    act(4u);
    run(3500u);
    CHECK(scans == before + 1u);
    wrong_type = 0u;
    frames = 0u;
    bad_count = 1u;
    before = scans;
    act(4u);
    run(3500u);
    CHECK(scans == before + 1u);
    bad_count = 0u;
    run(2000u);

    frames = 4;
    act(4u);
    for (uint32_t i = 0; i < 4; ++i) act(16u + i);
    reads = completed_inputs = 0;
    api.event = FX_EVENT_ACTION;
    api.event_value = PXM_ACTION_MERGE;
    run(step_ms);
    api.event = 0;
    run(120u);
    CHECK(reads && !completed_inputs);
    before = reads;
    uint32_t close_before_gate_off = pixel_closes;
    uint32_t cancel_before_gate_off = cancelled;
    cancel_fail = 1u;
    CHECK(fake_menu_press(&menu, "pxshift.gate", 0u));
    run(1500u);
    CHECK(cancelled > cancel_before_gate_off && pixel_closes == close_before_gate_off);
    cancel_fail = 0u;
    run(2000u);
    CHECK(pixel_closes == close_before_gate_off + 1u && !runs && reads == before);
    gate_on = 1;
    run(2000u);
    CHECK(reads == before);
    act(4u);
    for (uint32_t i = 0; i < 4; ++i) act(16u + i);
    api.event = FX_EVENT_ACTION;
    api.event_value = PXM_ACTION_MERGE;
    run(step_ms);
    api.event = 0;
    run(110u);
    CHECK(reads > before && !completed_inputs);
    before = reads;

    /* STOP cancels service-side scan/job state even outside a merge run. */
    uint32_t stop_cancels = cancelled, stop_scan_ends = scan_ends;
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
    (void)stop_cancels;
    CHECK(scan_ends == stop_scan_ends + 1u);
    CHECK(pixel_closes == 4u && scan_ends >= 1u && reads == before && !runs);
    CHECK(gate_on == 1u && gate_sets == 0u && gate_saves == 0u);

    check_merge();

    /* Use the real switch event path. An outstanding retry must not hold the row open. */
    ++api.generation;
    api.event = FX_EVENT_TICK;
    menu = (FakeMenu){0};
    exchange = (FxServiceExchange){0};
    gate_on = 0u;
    no_card = 1u;
    run(500u);
    CHECK(fake_menu_press(&menu, "pxshift.gate", 1u));
    run(500u);
    CHECK(gate_on && fake_menu_enter_list(&menu, "pxshift.retouch"));
    CHECK(fake_menu_press(&menu, "pxshift.gate", 0u));
    run(500u);
    CHECK(!gate_on && !menu.open_list && menu.live_count == 1u && gate_sets == 2u && gate_saves == 2u);
    printf("%s pixel_shift module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
