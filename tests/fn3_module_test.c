/* fn3 against a stand-in for camera.controls.fn3 with a small fake memory:
 * what an install writes, in which order, and that a rollback undoes it;
 * and which camera settings a saved file changes. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fn3_policy.h"

#include <stdio.h>
#include <string.h>

#define CALLBACK_BINDING UINT64_C(0x2222)
#define FN3_BINDING UINT64_C(0x3333)
#define REPORT_BYTES 64u
#define HOOK 0x104u
#define HOOK_STOCK 0x11111111u
#define CAVE 0x200u
#define PATCH_SITE 0x400u
#define ENTRY_SITE 0x410u
#define PAGE 0x500u

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t memory[0x800u / 4u];
static uint32_t settings[3], settings_sets, settings_get_fails;
static uint32_t report_enabled, hook_refused, request, acked;
static uint32_t entry_before_hook, page_before_hook;
static uint8_t card[64];
static uint32_t card_bytes;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static uint32_t *word(uint64_t va) { return &memory[va / 4u]; }

static FxResult patch(const FxServiceRequest *q) {
    FxZ63Fn3Patch p[32];
    uint32_t count = q->bytes / (uint32_t)sizeof(p[0]);
    memcpy(p, q->data, q->bytes);
    for (uint32_t i = 0u; i < count; ++i) {
        if (p[i].va == HOOK && hook_refused) return FX_CAPABILITY;
        if (*word(p[i].va) != p[i].expected && *word(p[i].va) != p[i].target)
            return FX_STALE;
        if (p[i].va == HOOK && p[i].target != HOOK_STOCK) {
            entry_before_hook = *word(ENTRY_SITE) == 0x66666666u;
            page_before_hook = *word(PAGE) != 0x700u;
        }
    }
    for (uint32_t i = 0u; i < count; ++i) *word(p[i].va) = p[i].target;
    return FX_OK;
}

static FxResult block_state(const FxServiceRequest *q, FxServiceReply *a) {
    static const uint8_t blob[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    static const uint8_t zero[8];
    const uint8_t *now = (const uint8_t *)word(0x300u);
    (void)q;
    a->value[0] = (memcmp(now, zero, 8u) == 0 ? 1u : 0u) |
                  (memcmp(now, blob, 8u) == 0 ? 2u : 0u);
    return FX_OK;
}

static FxResult fn3_call(const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Fn3Range range = {0};
    FxZ63Fn3Word words[32];
    FxZ63Fn3ReportState state;
    FxZ63Fn3Setting set[3];
    if (q->bytes >= sizeof(range)) memcpy(&range, q->data, sizeof(range));
    switch (q->arg[2]) {
    case FX_Z63_FN3_READ:
        a->bytes = range.count * 4u;
        memcpy(a->data, word(range.va), a->bytes);
        return FX_OK;
    case FX_Z63_FN3_CODE_WRITABLE:
        a->value[0] = 1u;
        return FX_OK;
    case FX_Z63_FN3_CODE_WRITE:
        memcpy(word(0x300u), q->data + 16u, q->bytes - 16u);
        return FX_OK;
    case FX_Z63_FN3_INSTALL_REPORT:
        *word(CAVE) = 0x99999999u;
        a->value[0] = REPORT_BYTES;
        return FX_OK;
    case FX_Z63_FN3_REPORT_SIZE:
        a->value[0] = REPORT_BYTES;
        return FX_OK;
    case FX_Z63_FN3_REPORT_STATE:
        a->value[0] = *word(CAVE) ? 6u : 1u;
        return FX_OK;
    case FX_Z63_FN3_BLOCK_STATE:
        return block_state(q, a);
    case FX_Z63_FN3_PATCH_MANY:
        return patch(q);
    case FX_Z63_FN3_STORE_WORDS:
        memcpy(words, q->data, q->bytes);
        for (uint32_t i = 0u; i < q->bytes / sizeof(words[0]); ++i)
            *word(words[i].va) = words[i].value;
        return FX_OK;
    case FX_Z63_FN3_SET_REPORT:
        memcpy(&state, q->data, sizeof(state));
        report_enabled = state.enabled;
        return FX_OK;
    case FX_Z63_FN3_CFG_LOAD:
        if (!card_bytes) return FX_EMPTY;
        memcpy(a->data, card, card_bytes);
        a->bytes = card_bytes;
        return FX_OK;
    case FX_Z63_FN3_SETTINGS_GET:
        if (settings_get_fails) return FX_STATE;
        for (uint32_t i = 0u; i < 3u; ++i) a->value[i] = settings[i];
        return FX_OK;
    case FX_Z63_FN3_SETTINGS_SET:
        memcpy(set, q->data, sizeof(set));
        for (uint32_t i = 0u; i < 3u; ++i) settings[i] = set[i].value;
        ++settings_sets;
        return FX_OK;
    case FX_Z63_FN3_PUBLISH_STATUS:
        return FX_OK;
    default:
        return FX_ARGUMENT;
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
        a.value[0] = strcmp(name, FX_Z63_CALLBACK_BINDING) == 0 ? CALLBACK_BINDING :
                     strcmp(name, FX_Z63_FN3_BINDING) == 0 ? FN3_BINDING : 0u;
        a.result = (uint32_t)(a.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == CALLBACK_BINDING) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == FX_Z63_CB_POLL && request) {
            a.value[0] = 1u;
            a.value[1] = request;
            request = 0u;
        } else if (q->arg[2] == FX_Z63_CB_ACK) {
            ++acked;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FN3_BINDING) {
        a.result = (uint32_t)fn3_call(q, &a);
    }
    exchange.reply = a;
}

static void run(uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks; ++i) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += 10u;
    }
}

static void stock_memory(void) {
    memset(memory, 0, sizeof(memory));
    *word(0x100u) = 0x22222222u;
    *word(HOOK) = HOOK_STOCK;
    *word(PATCH_SITE) = 0x33333333u;
    *word(ENTRY_SITE) = 0x55555555u;
    *word(PAGE) = 0x700u;
    *word(PAGE + 8u) = 0x710u;
    *word(PAGE + 16u) = 3u;
    *word(0x600u) = 0x77777777u;
    *word(0x610u) = 9u;
}

static void save_card(uint32_t mask, uint32_t a, uint32_t b, uint32_t c) {
    Fn3PolicyCfg cfg;
    const uint32_t values[3] = {a, b, c};
    fn3_cfg_build(&cfg, 1u, mask, values);
    memcpy(card, &cfg, sizeof(cfg));
    card_bytes = (uint32_t)sizeof(cfg);
}

static void ask(uint32_t kind) {
    uint32_t before = acked;
    request = kind;
    run(200u);
    CHECK(acked == before + 1u);
}

int main(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING;

    /* No saved file: the menu rows are installed, the report stays off. */
    stock_memory();
    ask(FX_Z63_CB_FN3_BOOT);
    CHECK(*word(HOOK) == 0x1400003Fu); /* branch from HOOK to CAVE */
    CHECK(entry_before_hook == 1u && page_before_hook == 0u);
    CHECK(*word(PATCH_SITE) == 0x44444444u && *word(PAGE) == 0x720u);
    CHECK(report_enabled == 0u && settings_sets == 0u);

    /* A complete install is recognised, not refused as a half-done one. */
    save_card(7u, 21u, 22u, 23u);
    ask(FX_Z63_CB_FN3_ARM);
    CHECK(settings_sets == 1u && report_enabled == 1u);

    /* Everything goes back, the branch included. */
    ask(FX_Z63_CB_FN3_ROLLBACK);
    CHECK(*word(HOOK) == HOOK_STOCK && *word(PATCH_SITE) == 0x33333333u);
    CHECK(*word(ENTRY_SITE) == 0x55555555u && *word(PAGE) == 0x700u);
    CHECK(report_enabled == 0u);

    /* The branch is refused: nothing of the install stays. */
    stock_memory();
    hook_refused = 1u;
    ask(FX_Z63_CB_FN3_BOOT);
    CHECK(*word(HOOK) == HOOK_STOCK && *word(PATCH_SITE) == 0x33333333u);
    CHECK(*word(ENTRY_SITE) == 0x55555555u && *word(PAGE) == 0x700u);
    CHECK(report_enabled == 0u && settings_sets == 1u);
    hook_refused = 0u;

    /* Only the first key was ever set. The other two keep what the camera has. */
    stock_memory();
    settings[0] = 11u; settings[1] = 12u; settings[2] = 13u;
    save_card(1u, 41u, 0u, 0u);
    ask(FX_Z63_CB_FN3_BOOT);
    CHECK(settings_sets == 2u && report_enabled == 1u);
    CHECK(settings[0] == 41u && settings[1] == 12u && settings[2] == 13u);

    /* The current values cannot be read: write nothing rather than zeros. */
    settings[0] = 11u;
    settings_get_fails = 1u;
    ask(FX_Z63_CB_FN3_ARM);
    CHECK(settings_sets == 2u && settings[0] == 11u && settings[1] == 12u);
    CHECK(report_enabled == 0u);
    settings_get_fails = 0u;

    /* All three saved: all three are restored. */
    save_card(7u, 31u, 32u, 33u);
    ask(FX_Z63_CB_FN3_ARM);
    CHECK(settings[0] == 31u && settings[1] == 32u && settings[2] == 33u);

    printf("%s fn3 module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
