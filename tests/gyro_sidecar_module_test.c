/* gyro_sidecar against stand-ins for the gate, menu, card and motion services:
 * it has to finish its start-up, read the status, follow the switch and write
 * one file for each recording the Port hands out. */
#include "menu2_fake_host.h"
#include "gyro_status_record.h"

#include <stdio.h>

#define GATE_BINDING UINT64_C(0x2222)
#define CARD_BINDING UINT64_C(0x3333)
#define MOTION_BINDING UINT64_C(0x4444)
#define FEATURE_ID 5u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on, gate_sets, gate_saves;
static uint32_t card_opens, motion_opens, motion_closes, status_calls;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

/* Recordings the Port has ready, and the card. */
typedef struct {
    char path[64];
    uint32_t samples, read;
} Clip;
typedef struct {
    char path[64], text[16384];
    uint32_t bytes, used, open;
} CardFile;
static Clip clips[4];
static CardFile card[8];
static uint32_t clip_count, clip_first, touched_while_open;
static uint32_t busy_every, motion_calls;
static FxZ63GyroTrace trace;
static uint32_t trace_calls, trace_missing;
#define RECORD "A:\\FENESTRA\\GYROSTAT.TXT"

static void copy_name(char out[64], const char *name) {
    size_t n = strlen(name);
    CHECK(n < 64u);
    memcpy(out, name, n < 64u ? n + 1u : 0u);
}

static CardFile *card_find(const char *path) {
    for (uint32_t i = 0u; i < 8u; ++i)
        if (card[i].used && strcmp(card[i].path, path) == 0) return &card[i];
    return 0;
}

static void clip_add(const char *path, uint32_t samples) {
    Clip *clip = &clips[clip_count++];
    memset(clip, 0, sizeof(*clip));
    copy_name(clip->path, path);
    clip->samples = samples;
}

static CardFile *card_open(void) {
    for (uint32_t i = 0u; i < 8u; ++i)
        if (card[i].used && card[i].open) return &card[i];
    return 0;
}

static void clip_answer(const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63GyroClipRequest wanted;
    int have = clip_first < clip_count;
    Clip *clip = &clips[have ? clip_first : 0u];
    if (q->arg[2] == FX_Z63_GYRO_CLIP_GET) {
        FxZ63GyroClip out;
        if (!have) return;
        memset(&out, 0, sizeof(out));
        out.id = clip_first + 100u;
        out.samples = clip->samples;
        out.start_ticks = 5000u;
        out.tick_hz = 24000000u;
        memcpy(out.path, clip->path, sizeof(clip->path));
        memcpy(a->data, &out, sizeof(out));
        a->bytes = (uint32_t)sizeof(out);
        a->value[0] = 1u;
        return;
    }
    memcpy(&wanted, q->data, sizeof(wanted));
    if (!have || wanted.id != clip_first + 100u) {
        a->result = (uint32_t)FX_STALE;
    } else if (q->arg[2] == FX_Z63_GYRO_CLIP_RELEASE) {
        ++clip_first;
    } else {
        uint32_t n = 0u;
        for (; n < wanted.max_samples && clip->read < clip->samples; ++n) {
            FxZ63GyroSampleWire wire;
            memset(&wire, 0, sizeof(wire));
            wire.ticks = 5000u + clip->read++;
            wire.v[0] = (int16_t)(clip_first + 1u);
            memcpy(a->data + n * sizeof(wire), &wire, sizeof(wire));
        }
        a->value[0] = n;
        a->bytes = n * (uint32_t)sizeof(FxZ63GyroSampleWire);
    }
}

static uint32_t video_open;    /* the camera has the next video open: files of ours are not found */

static void file_answer(const FxServiceRequest *q, FxServiceReply *a) {
    const char *name = (const char *)q->data;
    CardFile *file = card_open();
    if (q->arg[2] == FX_Z63_GYRO_FILE_OPEN) {
        CardFile *slot = card;
        while (slot->used) ++slot;
        if (file) ++touched_while_open;
        memset(slot, 0, sizeof(*slot));
        copy_name(slot->path, name);
        slot->used = slot->open = 1u;
        a->value[0] = 9u;
    } else if (q->arg[2] == FX_Z63_GYRO_FILE_WRITE) {
        FxZ63GyroFileWrite write;
        memcpy(&write, q->data, sizeof(write));
        if (!file || write.handle != 9u) {
            a->result = (uint32_t)FX_STALE;
            return;
        }
        CHECK(file->bytes + write.bytes < sizeof(file->text));
        memcpy(file->text + file->bytes, write.data, write.bytes);
        file->bytes += write.bytes;
    } else if (q->arg[2] == FX_Z63_GYRO_FILE_CLOSE) {
        if (file) file->open = 0u;
        else a->result = (uint32_t)FX_STALE;
    } else if (q->arg[2] == FX_Z63_GYRO_FILE_REMOVE) {
        CardFile *old = card_find(name);
        if (old && old->open) ++touched_while_open;
        if (video_open) old = 0;
        if (old) old->used = 0u;
        else a->value[0] = 2u;
    } else {
        CardFile *from = card_find(name);
        const char *to = name + FX_Z63_GYRO_PATH_BYTES;
        if (!from || card_find(to)) a->value[0] = 3u;
        else if (video_open) a->value[0] = 0x80000010u;
        else copy_name(from->path, to);
    }
}

/* Rows in the finished file of recording `mark`; 0 if anything in it is wrong. */
static uint32_t rows_of(const char *path, uint32_t mark) {
    const CardFile *file = card_find(path);
    const char *at = file ? strstr(file->text, "t,gx,gy,gz\n") : 0;
    uint32_t rows = 0u;
    if (!at || file->open || strncmp(file->text, "GYROFLOW IMU LOG\n", 17u)) return 0u;
    for (at += 11; *at; ++rows) {
        char want[64];
        int n = snprintf(want, sizeof(want), "%u,%u,0,0\n", rows, mark);
        if (strncmp(at, want, (size_t)n)) return 0u;
        at += n;
    }
    return rows;
}

static uint32_t unfinished_files(void) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < 8u; ++i)
        n += card[i].used && (card[i].open || strstr(card[i].path, ".tmp"));
    return n;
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
        } else if (strcmp(name, "card.files") == 0) {
            a.value[0] = CARD_BINDING;
            ++card_opens;
        } else if (strcmp(name, "camera.motion.gyro") == 0 && gate_on) {
            a.value[0] = MOTION_BINDING;
            ++motion_opens;
        } else {
            a.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[1] == MOTION_BINDING) {
            ++motion_closes;
            if (card_open()) card_open()->open = 0u;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == GATE_BINDING) {
        FxZ63GateRequest gate;
        memcpy(&gate, q->data, sizeof(gate));
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == FX_Z63_GATE_GET) {
            a.value[0] = gate_on;
        } else if (q->arg[2] == FX_Z63_GATE_LOOKUP) {
            a.value[0] = FEATURE_ID;
        } else if (q->arg[2] == FX_Z63_GATE_SET) {
            gate_on = gate.value;
            ++gate_sets;
        } else {
            ++gate_saves;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == MOTION_BINDING) {
        a.result = (uint32_t)FX_OK;
        if (busy_every && ++motion_calls % busy_every == 0u) a.result = (uint32_t)FX_BUSY;
        else if (q->arg[2] == FX_Z63_GYRO_STATUS) ++status_calls;
        else if (q->arg[2] == FX_Z63_GYRO_TRACE) {
            ++trace_calls;
            if (trace_missing) a.result = (uint32_t)FX_ARGUMENT;
            else {
                memcpy(a.data, &trace, sizeof(trace));
                a.bytes = (uint32_t)sizeof(trace);
            }
        } else if (q->arg[2] >= FX_Z63_GYRO_CLIP_GET) clip_answer(q, &a);
        else if (q->arg[2] >= FX_Z63_GYRO_FILE_OPEN) file_answer(q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == CARD_BINDING) {
        a.result = (uint32_t)FX_OK;
    }
    exchange.reply = a;
}

static void run(uint32_t ms) {
    for (uint32_t i = 0u; i < ms; i += 10u) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += 10u;
    }
}

/* A new run of the plugin with one recording of 200 samples ready. */
static void start_with_clip(void) {
    memset(&exchange, 0, sizeof(exchange));
    memset(&menu, 0, sizeof(menu));
    memset(card, 0, sizeof(card));
    clip_first = clip_count = touched_while_open = motion_calls = 0u;
    ++api.generation;
    api.event = 0u;
    gate_on = 1u;
    clip_add("A:\\DCIM\\100NZ6_3\\DSC_0001.~OV", 200u);
}

/* What may be on the card: nothing, or a file whose rows are all right. */
static int card_is_clean(void) {
    return !unfinished_files() && !touched_while_open &&
        (!card_find("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv") ||
         rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u));
}

/* Stop the plugin after each number of calls. The Port wipes the last reply
 * and leaves it 16 calls. */
static void test_stop_while_writing(void) {
    uint32_t kept = 0u;
    for (uint32_t calls = 1u; calls < 160u; ++calls) {
        start_with_clip();
        run(calls * 10u);
        api.event = FX_EVENT_STOP;
        memset(&exchange.reply, 0, sizeof(exchange.reply));
        run(160u);
        CHECK(card_is_clean());
        kept += card_find("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv") != 0;
    }
    CHECK(kept > 0u);
}

/* The user switches the feature off after each number of calls: the Port
 * closes the file and forgets the recording by itself. */
static void test_switch_off_while_writing(void) {
    for (uint32_t calls = 1u; calls < 160u; ++calls) {
        start_with_clip();
        run(calls * 10u);
        gate_on = 0u;
        clip_first = clip_count;
        if (card_open()) card_open()->open = 0u;
        run(2000u);
        CHECK(card_is_clean());
    }
}

static int record_has(const char *text) {
    const CardFile *file = card_find(RECORD);
    return file && !file->open && strstr(file->text, text) != 0;
}

/* A new video is open while the file gets its name: the name comes later, also
 * for a second file, and at the latest when the plugin stops. */
static void test_name_comes_later(void) {
    for (uint32_t stop = 0u; stop < 2u; ++stop) {
        start_with_clip();
        memset(&trace, 0, sizeof(trace));
        video_open = 1u;
        run(4000u);
        CHECK(!card_find("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv") && unfinished_files() == 1u);
        clip_add("A:\\DCIM\\100NZ6_3\\DSC_0002.MOV", 60u);
        run(9000u);
        CHECK(unfinished_files() == 2u);
        video_open = 0u;
        if (stop) {
            api.event = FX_EVENT_STOP;
            memset(&exchange.reply, 0, sizeof(exchange.reply));
            run(160u);
        } else {
            run(9000u);
            CHECK(record_has("clips ended=2 with_samples=2 with_name=2 saved=2\r\n"));
            CHECK(!record_has("rename=80000010"));
        }
        CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u) == 200u);
        CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0002.gcsv", 2u) == 60u);
        CHECK(!unfinished_files() && !touched_while_open);
    }
}

/* The status record: written when the plugin runs, not while the camera
 * records, and again once a recording has been dealt with. */
static void test_status_record(void) {
    start_with_clip();
    clip_count = 0u;
    memset(&trace, 0, sizeof(trace));
    trace.enabled = trace.app_ready = trace.route_installed = trace.hook_armed = 1u;
    trace.tick_hz = 24000000u;
    run(3000u);
    CHECK(record_has("GYROSTAT 1 ") && record_has("clips ended=0 ") && record_has("states 0\r\n"));

    card_find(RECORD)->used = 0u;
    run(5000u);
    CHECK(!card_find(RECORD));    /* nothing new, nothing written */

    trace.movie_state = 2u;
    trace.state_count = 2u;
    trace.states[0].ms = 100u;
    trace.states[0].state = 1u;
    trace.states[1].ms = 200u;
    trace.states[1].state = 2u;
    trace.open_count = 1u;
    trace.revision = 3u;
    trace.opens[0].ms = 120u;
    trace.opens[0].state = 1u;
    trace.opens[0].flags = 0x301u;
    trace.opens[0].kind = FX_Z63_GYRO_OPEN_NEW | FX_Z63_GYRO_OPEN_NAMED;
    strcpy(trace.opens[0].path, "A:\\DCIM\\100NZ6_3\\DSC_0001.NEV");
    run(5000u);
    CHECK(!card_find(RECORD));    /* the camera is recording */

    trace.movie_state = 0u;
    clip_add("A:\\DCIM\\100NZ6_3\\DSC_0001.NEV", 200u);
    clip_add("", 7u);
    clip_add("A:\\DCIM\\100NZ6_3\\DSC_0003.MOV", 0u);
    run(8000u);
    CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u) == 200u);
    CHECK(record_has("clips ended=3 with_samples=2 with_name=1 saved=1\r\n"));
    CHECK(record_has("clip 1 samples=200 lost=0 rows=200 span_ms=0 per_s=0 open=ok write=ok "
                     "close=ok rename=ok A:\\DCIM\\100NZ6_3\\DSC_0001.NEV\r\n"));
    CHECK(record_has("clip 2 samples=7 ") && record_has(" (none)\r\n"));
    CHECK(record_has("clip 3 samples=0 lost=0 rows=0 "));
    CHECK(record_has("open ms=120 state=1 flags=00000301 result=00000000 new=1 stream=0 "
                     "named=1 open_ms=- A:\\DCIM\\100NZ6_3\\DSC_0001.NEV\r\n"));
    CHECK(record_has("state ms=200 now=2\r\n"));
    CHECK(!touched_while_open && !unfinished_files());

    /* A Port that cannot answer is asked once, and recordings are still saved. */
    start_with_clip();
    trace_missing = 1u;
    trace_calls = 0u;
    run(6000u);
    CHECK(trace_calls == 1u && !card_find(RECORD));
    CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u) == 200u);
    trace_missing = 0u;
}

/* All lists full with the longest values: whole lines only, no overrun. */
static void test_longest_record(void) {
    static GyroClipWriter writer;
    static char text[GYRO_RECORD_TEXT_MAX + 1u];
    memset(&writer, 0xff, sizeof(writer));
    memset(&trace, 0xff, sizeof(trace));
    writer.ended = trace.open_count = trace.state_count = 4000000000u;
    for (uint32_t cap = 1u; cap <= GYRO_RECORD_TEXT_MAX; cap += 61u) {
        memset(text, 'x', sizeof(text));
        uint32_t n = gyro_record_format(text, cap, &trace, &writer);
        CHECK(n < cap && !text[n] && text[cap] == 'x');
        CHECK(!n || text[n - 1u] == '\n');
    }
    uint32_t n = gyro_record_format(text, GYRO_RECORD_TEXT_MAX, &trace, &writer);
    CHECK(n && strstr(text, "states 4000000000"));
    printf("longest record: %u bytes\n", n);
    memset(&trace, 0, sizeof(trace));
}

static void test_busy_port(void) {
    start_with_clip();
    busy_every = 5u;
    run(9000u);
    busy_every = 0u;
    CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u) == 200u && card_is_clean());
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.owner = 7u;
    api.generation = 1u;
    api.time_ms = 1000u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_FILES | FX_SDK_MENU | FX_SDK_BINDING;

    /* Off: one card request, and no motion service. */
    run(5000u);
    CHECK(card_opens == 1u && motion_opens == 0u && status_calls == 0u);

    /* On: the status is read, and nothing is opened again and again. */
    gate_on = 1u;
    run(20000u);
    CHECK(card_opens == 1u && motion_opens == 1u && status_calls >= 1u);

    /* Two recordings are ready: each gets its own file, with all its samples. */
    clip_add("A:\\DCIM\\100NZ6_3\\DSC_0001.~OV", 500u);
    clip_add("A:\\DCIM\\100NZ6_3\\DSC_0002.~EV", 70u);
    run(5000u);
    CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0001.gcsv", 1u) == 500u);
    CHECK(rows_of("A:\\DCIM\\100NZ6_3\\DSC_0002.gcsv", 2u) == 70u);
    CHECK(clip_first == 2u && !unfinished_files() && !touched_while_open);

    /* Off again: the motion service is given back. */
    gate_on = 0u;
    run(5000u);
    CHECK(motion_closes == 1u);

    /* STOP closes the services and leaves the user's switch alone. */
    gate_on = 1u;
    run(20000u);
    CHECK(motion_opens == 2u);
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
    CHECK(motion_closes == 2u && gate_on == 1u && gate_sets == 0u && gate_saves == 0u);

    test_stop_while_writing();
    test_switch_off_while_writing();
    test_busy_port();
    test_name_comes_later();
    test_status_record();
    test_longest_record();

    printf("%s gyro_sidecar module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
