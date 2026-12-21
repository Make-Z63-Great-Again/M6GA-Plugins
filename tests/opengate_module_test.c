#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "opengate_config.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKEN UINT64_C(0x77)

static int checks_run;
static void check(int condition, const char *expression, int line) {
    ++checks_run;
    if (!condition) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        exit(1);
    }
}
#define CHECK(condition) check((condition) ? 1 : 0, #condition, __LINE__)

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t last_sequence;

static uint32_t sim_revision;
static uint32_t open_fail_left;
static uint32_t status_busy_left;
static uint32_t stale_policy_left;
static uint32_t open_calls, close_calls, status_calls, policy_calls, af_calls;
static FxZ63OpenGatePolicySet last_policy;
static FxZ63OpenGateAfPolicySet last_af;

int fenestra_module_entry(const FxModuleServices *base);

static void reply_begin(FxServiceReply *reply, const FxServiceRequest *request,
                        FxResult result) {
    memset(reply, 0, sizeof(*reply));
    reply->sequence = request->sequence;
    reply->result = (uint32_t)result;
}

static void dispatch(const FxServiceRequest *request, FxServiceReply *reply) {
    if (request->operation != FX_S_PLATFORM) {
        reply_begin(reply, request, FX_ARGUMENT);
        return;
    }
    if (request->arg[0] == FX_BIND_OPEN) {
        char name[65];
        CHECK(request->bytes == 64u);
        memcpy(name, request->data, 64u);
        name[64] = 0;
        CHECK(strcmp(name, FX_Z63_OPENGATE_BINDING) == 0);
        CHECK(request->arg[1] == FX_Z63_OPENGATE_VERSION);
        ++open_calls;
        if (open_fail_left > 0u) {
            --open_fail_left;
            reply_begin(reply, request, FX_INTERRUPTED);
            return;
        }
        reply_begin(reply, request, FX_OK);
        reply->value[0] = TOKEN;
        return;
    }
    if (request->arg[0] == FX_BIND_CLOSE) {
        CHECK(request->arg[1] == TOKEN);
        ++close_calls;
        reply_begin(reply, request, FX_OK);
        return;
    }
    if (request->arg[0] != FX_BIND_CALL || request->arg[1] != TOKEN) {
        reply_begin(reply, request, FX_STALE);
        return;
    }
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_OPENGATE_STATUS) {
        CHECK(request->bytes == 16u);
        ++status_calls;
        if (status_busy_left > 0u) {
            --status_busy_left;
            reply_begin(reply, request, FX_BUSY);
            return;
        }
        FxZ63OpenGateStatus status;
        memset(&status, 0, sizeof(status));
        status.revision = sim_revision;
        reply_begin(reply, request, FX_OK);
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return;
    }
    if (op == FX_Z63_OPENGATE_POLICY) {
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63OpenGatePolicySet));
        ++policy_calls;
        memcpy(&last_policy, request->data, sizeof(last_policy));
        CHECK(last_policy.expected_revision == sim_revision);
        if (stale_policy_left > 0u) {
            --stale_policy_left;
            ++sim_revision;
            reply_begin(reply, request, FX_STALE);
            return;
        }
        ++sim_revision;
        reply_begin(reply, request, FX_OK);
        reply->value[0] = sim_revision;
        return;
    }
    if (op == FX_Z63_OPENGATE_AF_POLICY) {
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63OpenGateAfPolicySet));
        ++af_calls;
        memcpy(&last_af, request->data, sizeof(last_af));
        CHECK(last_af.expected_revision == sim_revision);
        ++sim_revision;
        reply_begin(reply, request, FX_OK);
        reply->value[0] = sim_revision;
        return;
    }
    reply_begin(reply, request, FX_ARGUMENT);
}

static void invoke(uint32_t event) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 7u;
    api.generation = 3u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING;
    api.time_ms += 33u;
    api.exchange = &exchange;
    api.event = event;
    api.event_value = 0u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    if (exchange.request.sequence != last_sequence) {
        dispatch(&exchange.request, &exchange.reply);
        last_sequence = exchange.request.sequence;
    }
}

static void tick(uint32_t count) {
    for (uint32_t i = 0u; i < count; ++i)
        invoke(FX_EVENT_TICK);
}

int main(void) {
    FxServiceModule invalid;
    memset(&invalid, 0, sizeof(invalid));
    invalid.base.abi = FX_ABI;
    invalid.base.bytes = (uint32_t)sizeof(invalid);
    invalid.exchange = &exchange;
    CHECK(fenestra_module_entry(NULL) == FX_ARGUMENT);
    CHECK(fenestra_module_entry(&invalid.base) == FX_ARGUMENT);
    invalid.service_abi = FX_SERVICE_ABI;
    invalid.capabilities = 0u;
    CHECK(fenestra_module_entry(&invalid.base) == FX_CAPABILITY);

    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    last_sequence = 0u;
    sim_revision = 5u;
    open_fail_left = 1u;
    status_busy_left = 1u;
    stale_policy_left = 1u;

    /* Boot retries, BUSY status and a STALE policy each recover. */
    for (uint32_t i = 0u; i < 120u && af_calls == 0u; ++i)
        invoke(FX_EVENT_TICK);
    CHECK(open_calls == 2u);
    CHECK(status_calls >= 3u);
    CHECK(policy_calls == 2u);
    CHECK(af_calls == 1u);
    CHECK(sim_revision == 8u);

    og_policy_config_t config;
    CHECK(og_policy_config(&config));
    CHECK(memcmp((const uint8_t *)&last_policy + sizeof(uint32_t), &config,
                 sizeof(config)) == 0);
    og_af_policy_config_t af_config;
    CHECK(og_af_policy_config(&af_config));
    CHECK(memcmp((const uint8_t *)&last_af + sizeof(uint32_t), &af_config,
                 sizeof(af_config)) == 0);
    CHECK(last_policy.expected_revision == 6u);
    CHECK(last_af.expected_revision == 7u);

    /* Ready is quiet: no further calls until stop. */
    const uint32_t status_before = status_calls;
    tick(20u);
    CHECK(status_calls == status_before);
    CHECK(close_calls == 0u);

    /* Stop closes the binding; the Port detaches and restores on close. */
    invoke(FX_EVENT_STOP);
    CHECK(close_calls == 1u);
    invoke(FX_EVENT_TICK);
    CHECK(close_calls == 1u);
    tick(5u);
    CHECK(close_calls == 1u && policy_calls == 2u && af_calls == 1u);

    printf("PASS opengate_module: %d checks passed\n", checks_run);
    return 0;
}
