/* wav_shutter against stand-ins for its three services: it starts, shows its
 * page and publishes the sound file that the user picks. */
#include "menu2_fake_host.h"

#include <stdio.h>

#define FILE_BINDING UINT64_C(0x2222)
#define WAV_BINDING UINT64_C(0x3333)
#define FILE_HANDLE UINT64_C(0x44)
#define PCM_BYTES 1600u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t file_open_refusals, file_binds, configures, opens, closes, publishes, clears;
static uint32_t file_missing, open_files;
static uint64_t position;
static FxZ63WavPublish published;
static uint8_t wav[44u + PCM_BYTES];
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        } else {                                                          \
            printf("PASS line %u\n", (unsigned)__LINE__);                 \
        }                                                                 \
    } while (0)

static void put32(uint32_t at, uint32_t value) {
    for (uint32_t i = 0u; i < 4u; ++i) wav[at + i] = (uint8_t)(value >> (8u * i));
}

static void make_wav(void) {
    memcpy(wav, "RIFF", 4u);
    put32(4u, 36u + PCM_BYTES);
    memcpy(wav + 8u, "WAVEfmt ", 8u);
    put32(16u, 16u);
    put32(20u, 0x00010001u); /* PCM, one channel */
    put32(24u, 48000u);
    put32(28u, 96000u);
    put32(32u, 0x00100002u); /* 2 bytes a frame, 16 bits */
    memcpy(wav + 36u, "data", 4u);
    put32(40u, PCM_BYTES);
}

static void file_call(const FxServiceRequest *request, FxServiceReply *reply) {
    uint32_t op = (uint32_t)request->arg[2];
    reply->result = (uint32_t)FX_OK;
    if (op == FX_FILE_OPEN) {
        ++opens;
        position = 0u;
        if (file_missing) {
            reply->result = (uint32_t)FX_IO;
        } else {
            ++open_files;
            reply->value[0] = FILE_HANDLE;
        }
    } else if (op == FX_FILE_SEEK) {
        FxFileSeekRequest seek;
        memcpy(&seek, request->data, sizeof(seek));
        position = seek.whence == FX_SEEK_END ? sizeof(wav) : 0u;
        reply->value[0] = position;
    } else if (op == FX_FILE_READ_MODULE) {
        FxFileModuleRequest read;
        memcpy(&read, request->data, sizeof(read));
        if (read.bytes == sizeof(wav) && !position)
            memcpy((void *)(uintptr_t)read.address, wav, sizeof(wav));
        reply->value[0] = read.bytes;
    } else if (op == FX_FILE_CLOSE) {
        ++closes;
        --open_files;
    } else {
        reply->result = (uint32_t)FX_ARGUMENT;
    }
}

static void wav_call(const FxServiceRequest *request, FxServiceReply *reply) {
    uint32_t op = (uint32_t)request->arg[2];
    reply->result = (uint32_t)FX_OK;
    if (op == FX_Z63_WAV_OP_QUERY) {
        FxZ63WavStatus status = {1u, 1u, 0u, 0u};
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
    } else if (op == FX_Z63_WAV_OP_CONFIGURE) {
        ++configures;
    } else if (op == FX_Z63_WAV_OP_NEXT_EVENT) {
        reply->result = (uint32_t)FX_EMPTY;
    } else if (op == FX_Z63_WAV_OP_PUBLISH) {
        memcpy(&published, request->data, sizeof(published));
        ++publishes;
    } else if (op == FX_Z63_WAV_OP_CLEAR) {
        ++clears;
    }
}

static void answer(void) {
    const FxServiceRequest *request = &exchange.request;
    FxServiceReply reply;
    if (request->sequence == exchange.reply.sequence) return;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    reply.result = (uint32_t)FX_ARGUMENT;
    if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
            reply.value[0] = FAKE_MENU_BINDING;
        } else if (strcmp(name, FX_Z63_WAV_SHUTTER_BINDING) == 0) {
            reply.value[0] = WAV_BINDING;
        } else if (strcmp(name, FX_Z63_FILE_BINDING) == 0) {
            ++file_binds;
            if (file_open_refusals) --file_open_refusals;
            else reply.value[0] = FILE_BINDING;
        }
        reply.result = (uint32_t)(reply.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == FAKE_MENU_BINDING)
            fake_menu_call(&menu, request, &reply);
        else if (request->arg[1] == FILE_BINDING)
            file_call(request, &reply);
        else if (request->arg[1] == WAV_BINDING)
            wav_call(request, &reply);
    }
    exchange.reply = reply;
}

static void run(uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks; ++i) {
        if (fenestra_module_entry(&api.base) != 0) ++failures;
        answer();
        api.time_ms += 10u;
    }
}

static uint32_t shown(const char *id) {
    const FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, id));
    return row ? row->value : UINT32_MAX;
}

int main(void) {
    make_wav();
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = 1u;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;

    /* The file service refuses once; one more request is enough. */
    file_open_refusals = 1u;
    run(2000u);
    CHECK(file_binds == 2u);
    CHECK(configures == 1u && menu.live_count == 6u);
    CHECK(shown("wavshut.off") == 1u && shown("wavshut.2") == 0u);
    CHECK(opens == 0u && publishes == 0u);

    CHECK(fake_menu_press(&menu, "wavshut.2", 1u));
    run(1000u);
    CHECK(opens == 1u && closes == 1u && open_files == 0u && publishes == 1u);
    CHECK(published.preset == 2u && published.sample_rate_hz == 48000u &&
          published.channels == 1u && published.pcm_bytes == PCM_BYTES);
    CHECK(shown("wavshut.2") == 1u && shown("wavshut.off") == 0u);

    /* A missing file falls back to the stock sound. */
    file_missing = 1u;
    CHECK(fake_menu_press(&menu, "wavshut.3", 1u));
    run(1000u);
    CHECK(publishes == 1u && clears == 1u && open_files == 0u);
    CHECK(shown("wavshut.off") == 1u && shown("wavshut.3") == 0u);
    CHECK(menu.bad_requests == 0u);

    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
