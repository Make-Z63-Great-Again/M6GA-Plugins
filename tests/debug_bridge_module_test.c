/* debug_bridge against a stand-in for camera.debug.control: a repeated request
 * gets the same answer without a second call, but only in the same session. */
#include "fenestra_debug_control.h"
#include "fenestra_memory.h"
#include "fenestra_sdk.h"

#include <stdio.h>
#undef memset
#undef memcpy
#undef memcmp
#include <string.h>

/* The plugin uses the SDK's names for these. */
void *fx_memset(void *to, int value, size_t bytes) { return memset(to, value, bytes); }
void *fx_memcpy(void *to, const void *from, size_t bytes) { return memcpy(to, from, bytes); }
int fx_memcmp(const void *a, const void *b, size_t bytes) { return memcmp(a, b, bytes); }

#define DEBUG_BINDING UINT64_C(0x2222)

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63DebugControlPtpRequest queued;
static FxZ63DebugControlPtpCommit commit;
static uint32_t waiting, reads, commits, enables;
static uint32_t send_ui_event, ui_event_control;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static void answer(void) {
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof(a));
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_CAPABILITY;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        a.result = (uint32_t)FX_OK;
        a.value[0] = DEBUG_BINDING;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == DEBUG_BINDING) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == FX_Z63_DEBUG_CONTROL_PTP_NEXT) {
            a.value[0] = waiting ? 0u : 7u; /* the queue is empty */
            memcpy(a.data, &queued, sizeof(queued));
            a.bytes = (uint32_t)sizeof(queued);
            waiting = 0u;
        } else if (q->arg[2] == FX_Z63_DEBUG_CONTROL_READ_MEMORY) {
            /* Every read sees another value, so an old answer shows. */
            ++reads;
            memcpy(a.data, &reads, sizeof(reads));
            a.bytes = (uint32_t)sizeof(reads);
        } else if (q->arg[2] == FX_Z63_DEBUG_CONTROL_PTP_COMMIT) {
            memcpy(&commit, q->data, sizeof(commit));
            ++commits;
        } else if (q->arg[2] == FX_Z63_DEBUG_CONTROL_STATUS) {
            FxZ63DebugStatus st;
            memset(&st, 0, sizeof(st));
            a.value[0] = FX_Z63_DEBUG_OK;
            memcpy(a.data, &st, sizeof(st));
            a.bytes = (uint32_t)sizeof(st);
        } else if (q->arg[2] == FX_Z63_DEBUG_CONTROL_ENABLE) {
            ++enables;
        }
    } else if (q->operation == FX_S_UI) {
        if (q->arg[0] == FX_UI_POLL && send_ui_event) {
            FxUiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.event = FX_INPUT_ACTIVATE;
            ev.control = ui_event_control;
            ev.reserved = 0u;
            a.result = (uint32_t)FX_OK;
            memcpy(a.data, &ev, sizeof(ev));
            a.bytes = (uint32_t)sizeof(ev);
            send_ui_event = 0u;
        } else if (q->arg[0] == FX_UI_POLL) {
            a.result = (uint32_t)FX_EMPTY;
        } else {
            a.result = (uint32_t)FX_OK;
            a.value[0] = 1u;
        }
    }
    exchange.reply = a;
}

/* Send one memory read and return the value of its answer. */
static uint32_t read_memory(uint64_t session, uint32_t address) {
    uint16_t version = FX_Z63_DEBUG_PROTOCOL_VERSION, opcode = FX_Z63_DEBUG_READ_MEMORY;
    uint32_t magic = UINT32_C(0x47424446), id = 1u, bytes = 4u, value = 0u, before = commits;
    memset(&queued, 0, sizeof(queued));
    queued.session = session;
    queued.generation = 1u;
    queued.request_id = 1u;
    queued.frame_bytes = FX_Z63_DEBUG_HEADER;
    memcpy(queued.frame, &magic, 4u);
    memcpy(queued.frame + 4, &version, 2u);
    memcpy(queued.frame + 6, &opcode, 2u);
    memcpy(queued.frame + 8, &id, 4u);
    memcpy(queued.frame + 16, &address, 4u);
    memcpy(queued.frame + 24, &bytes, 4u);
    waiting = 1u;
    for (uint32_t i = 0u; i < 100u && commits == before; ++i) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += 10u;
    }
    CHECK(commits == before + 1u && commit.session == session);
    memcpy(&value, commit.payload + FX_Z63_DEBUG_HEADER, sizeof(value));
    return value;
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    CHECK(read_memory(1u, 0x1000u) == 1u && reads == 1u);
    /* The same request again in the same session: the same answer. */
    CHECK(read_memory(1u, 0x1000u) == 1u && reads == 1u);
    /* After a reconnect the numbers start again: a new read. */
    CHECK(read_memory(2u, 0x1000u) == 2u && reads == 2u);
    /* Another request with the old number is not a conflict there either. */
    CHECK(read_memory(3u, 0x2000u) == 3u && reads == 3u);
    CHECK(read_memory(3u, 0x2000u) == 3u && reads == 3u);

    /* Out-of-bounds event.control must not read past ui_revision[] or trigger enable. */
    api.time_ms += 2500u; /* leave hot polling window so UI events run */
    static const uint32_t bad_controls[2] = { 6u, 0xFFFFFFFFu };
    for (unsigned k = 0u; k < 2u; ++k) {
        ui_event_control = bad_controls[k];
        send_ui_event = 1u;
        for (uint32_t i = 0u; i < 400u && send_ui_event; ++i) {
            CHECK(fenestra_module_entry(&api.base) == 0);
            answer();
            api.time_ms += 1u;
        }
        CHECK(send_ui_event == 0u);
        for (uint32_t i = 0u; i < 20u; ++i) {
            CHECK(fenestra_module_entry(&api.base) == 0);
            answer();
            api.time_ms += 1u;
        }
    }
    CHECK(enables == 0u);

    printf("%s debug_bridge module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
