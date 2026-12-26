/* pixel_shift against stand-ins for the gate, menu and pixel shift services:
 * it follows the switch, opens the service once and scans the card once. */
#include "menu2_fake_host.h"
#include "pixel_shift_file.h"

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
    CHECK(fx_pixel_nefx_file_sink_prepare(&file, &ops, "X.NEFX", 4u));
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

static void pixel_call(const FxServiceRequest *q, FxServiceReply *a) {
    /* The Port checks the master switch, not this plugin's gate. */
    a->result = (uint32_t)FX_OK;
    if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SCAN_BEGIN) {
        ++scans;
        if (no_card) {
            a->result = (uint32_t)FX_IO;
            return;
        }
        a->bytes = (uint32_t)sizeof(FxZ63PixelShiftScanBegin);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        FxZ63PixelShiftScanEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.done = !scanning;
        memcpy(a->data, &entry, sizeof(entry));
        a->bytes = (uint32_t)sizeof(entry);
    } else if (q->arg[2] == FX_Z63_PIXEL_SHIFT_STATUS || q->arg[2] == FX_Z63_PIXEL_SHIFT_STEP) {
        FxZ63PixelShiftStatus status = {0};
        if (q->arg[2] == FX_Z63_PIXEL_SHIFT_STEP) ++steps;
        else ++statuses;
        status.runner_present = status.busy = running;
        status.merge_state = running ? FX_Z63_PIXEL_SHIFT_RUNNING : FX_Z63_PIXEL_SHIFT_IDLE;
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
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
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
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
        } else {
            a.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[1] == PIXEL_BINDING) ++pixel_closes;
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

    /* On: one binding, one scan, then only the status. */
    gate_on = 1u;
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
    scanning = gate_on = 1u;
    run(3000u);
    CHECK(scans == 2u);
    gate_on = 0u;
    run(3000u);
    CHECK(pixel_closes == 2u);
    scanning = 0u;

    /* A card that cannot be read is tried again about once a second. */
    no_card = 1u;
    scans = 0u;
    gate_on = 1u;
    run(10000u);
    CHECK(scans >= 5u && scans <= 12u && pixel_opens == 3u && gate_on == 1u);
    no_card = 0u;
    run(3000u);
    CHECK(statuses > 2u);

    /* STOP closes the service and leaves the user's switch alone. */
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
    CHECK(pixel_closes == 3u && scan_ends >= 1u);
    CHECK(gate_on == 1u && gate_sets == 0u && gate_saves == 0u);

    printf("%s pixel_shift module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
