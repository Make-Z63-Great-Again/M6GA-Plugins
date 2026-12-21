#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "nraw_tier_policy.h"

#include <stdio.h>
#include <string.h>

int fenestra_module_entry(const FxModuleServices *);

enum { MODE_DISABLE = 1u };
enum {
    BINDING_CTRL = 0x1001u,
    BINDING_WINDOW = 0x2001u,
    BINDING_CARD = 0x3001u,
    BINDING_FILE = 0x4001u,
};

typedef struct {
    FxServiceModule api;
    FxServiceExchange exchange;
    uint32_t revision;
    uint32_t active_tier;
    uint32_t config_tier;
    uint32_t busy_set_left;
    uint32_t busy_restore_left;
    uint32_t open_ctrl_tries;
    uint32_t open_window_tries;
    uint32_t open_card_tries;
    uint32_t status_tries;
    uint32_t set_attempts;
    uint32_t set_ok;
    uint32_t restore_attempts;
    uint32_t restore_ok;
    uint32_t file_opens;
    uint32_t file_reads;
    uint32_t file_closes;
    uint32_t last_set_tier;
    uint32_t last_set_revision;
    int policy_ok;
    int allow_window;
    int config_valid;
    int disable_set;
    int disable_restore;
    uint64_t ctrl_binding;
    uint64_t window_binding;
    uint64_t card_binding;
    uint32_t ui_revision;
    uint32_t option_revision;
    uint32_t action_revision;
    uint32_t option_value;
    uint64_t event_serial;
    int ui_ready;
    int event_pending;
    FxUiEvent event;
    int action_served;
    int order_violation;
    uint32_t steps;
    uint32_t goal_sets;
} Test;

static void put32(uint8_t *out, uint32_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static uint32_t checksum(uint32_t tier) {
    return NRAW_TIER_CONFIG_MAGIC ^ 1u ^ tier ^ UINT32_C(0xa5c35a3c);
}

static void make_config(Test *test, uint8_t record[NRAW_TIER_CONFIG_BYTES]) {
    memset(record, 0, NRAW_TIER_CONFIG_BYTES);
    put32(record + 0u, NRAW_TIER_CONFIG_MAGIC);
    put32(record + 4u, 1u);
    put32(record + 8u, test->config_tier);
    put32(record + 12u, 0u);
    put32(record + 16u, checksum(test->config_tier));
}

static int name_is(const FxServiceRequest *request, const char *name) {
    char copy[64];
    memcpy(copy, request->data, sizeof(copy));
    return copy[sizeof(copy) - 1u] == 0 && strcmp(copy, name) == 0;
}

static void reply_base(FxServiceReply *reply, uint32_t sequence, FxResult result) {
    memset(reply, 0, sizeof(*reply));
    reply->sequence = sequence;
    reply->result = (uint32_t)result;
}

static void answer_open(FxServiceReply *reply, uint32_t *tries, uint64_t binding) {
    ++*tries;
    reply->result = (uint32_t)FX_OK;
    reply->value[0] = binding;
}

static int policy_matches(const FxZ63NrawPolicySet *set) {
    nraw_tier_policy_config_t config;
    if (!nraw_tier_policy_config(&config))
        return 0;
    if (set->type != config.type || set->index_count != config.index_count ||
        set->factor_den != config.factor_den ||
        set->bytes_align != config.bytes_align ||
        set->open_rows != config.open_rows ||
        set->open_width_min != config.open_width_min ||
        set->open_width_max != config.open_width_max ||
        set->open_usable_bytes != config.open_usable_bytes ||
        set->cap_index != config.cap_index ||
        set->row_count != config.row_count || set->row_pair != config.row_pair ||
        set->row_high_index != config.row_high_index ||
        set->row_norm_index != config.row_norm_index ||
        set->row_bias != config.row_bias || set->row_den != config.row_den)
        return 0;
    for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i)
        if (set->factor10[i] != config.factor10[i])
            return 0;
    for (uint32_t t = 0u; t < NRAW_TIER_TIER_COUNT; ++t) {
        for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i) {
            if (set->lease_map[t][i] != config.lease_map[t][i] ||
                set->open_lease_map[t][i] != config.open_lease_map[t][i])
                return 0;
        }
    }
    return 1;
}

static void make_platform_reply(Test *test, const FxServiceRequest *request,
                                FxServiceReply *reply) {
    if (request->arg[0] == (uint64_t)FX_BIND_OPEN) {
        if (name_is(request, FX_Z63_NRAW_BINDING)) {
            if (request->arg[1] != FX_Z63_NRAW_VERSION)
                reply->result = (uint32_t)FX_CAPABILITY;
            else {
                answer_open(reply, &test->open_ctrl_tries, BINDING_CTRL);
                test->ctrl_binding = BINDING_CTRL;
            }
        } else if (name_is(request, "camera.sensor.window")) {
            if (!test->allow_window)
                reply->result = (uint32_t)FX_CAPABILITY;
            else {
                answer_open(reply, &test->open_window_tries, BINDING_WINDOW);
                test->window_binding = BINDING_WINDOW;
            }
        } else if (name_is(request, "card.files")) {
            ++test->open_card_tries;
            if (!test->action_served)
                test->order_violation = 1;
            reply->result = (uint32_t)FX_OK;
            reply->value[0] = BINDING_CARD;
            test->card_binding = BINDING_CARD;
        } else {
            reply->result = (uint32_t)FX_CAPABILITY;
        }
        return;
    }
    if (request->arg[0] != (uint64_t)FX_BIND_CALL) {
        reply->result = (uint32_t)FX_ARGUMENT;
        return;
    }
    const uint64_t binding = request->arg[1];
    const uint32_t operation = (uint32_t)request->arg[2];
    if (binding == test->ctrl_binding && binding) {
        if (operation == FX_Z63_NRAW_STATUS) {
            ++test->status_tries;
            FxZ63NrawStatus status = {0};
            status.revision = test->revision;
            status.readable = 1u;
            status.writable = 1u;
            status.tier = test->active_tier;
            status.active = test->active_tier < FX_Z63_NRAW_TIER_COUNT ? 1u : 0u;
            memcpy(reply->data, &status, sizeof(status));
            reply->bytes = (uint32_t)sizeof(status);
            reply->result = (uint32_t)FX_OK;
        } else if (operation == FX_Z63_NRAW_SET) {
            ++test->set_attempts;
            if (request->bytes != (uint32_t)sizeof(FxZ63NrawPolicySet)) {
                reply->result = (uint32_t)FX_ARGUMENT;
            } else {
                FxZ63NrawPolicySet set;
                memcpy(&set, request->data, sizeof(set));
                if (set.reserved || set.tier >= FX_Z63_NRAW_TIER_COUNT ||
                    set.expected_revision != test->revision ||
                    !policy_matches(&set)) {
                    reply->result = (uint32_t)FX_STALE;
                } else if (test->disable_set) {
                    reply->result = (uint32_t)FX_CAPABILITY;
                } else if (test->busy_set_left) {
                    --test->busy_set_left;
                    reply->result = (uint32_t)FX_BUSY;
                } else {
                    test->active_tier = set.tier;
                    test->last_set_tier = set.tier;
                    test->last_set_revision = set.expected_revision;
                    test->policy_ok = 1;
                    ++test->set_ok;
                    ++test->revision;
                    reply->result = (uint32_t)FX_OK;
                }
            }
        } else if (operation == FX_Z63_NRAW_CLEAR) {
            ++test->restore_attempts;
            if (request->bytes) {
                reply->result = (uint32_t)FX_ARGUMENT;
            } else if (test->disable_restore) {
                test->active_tier = NRAW_TIER_NONE;
                reply->result = (uint32_t)FX_CAPABILITY;
            } else if (test->busy_restore_left) {
                --test->busy_restore_left;
                reply->result = (uint32_t)FX_BUSY;
            } else {
                test->active_tier = NRAW_TIER_NONE;
                ++test->restore_ok;
                ++test->revision;
                reply->result = (uint32_t)FX_OK;
            }
        } else {
            reply->result = (uint32_t)FX_ARGUMENT;
        }
        return;
    }
    if (binding == test->window_binding && binding) {
        memset(reply->data, 0, NRAW_TIER_WINDOW_STATUS_BYTES);
        put32(reply->data + 0u, 3u);
        put32(reply->data + 4u, 1u);
        put32(reply->data + 16u, 6060u);
        put32(reply->data + 20u, 4040u);
        put32(reply->data + 24u, 1u);
        reply->bytes = NRAW_TIER_WINDOW_STATUS_BYTES;
        reply->result = (uint32_t)FX_OK;
        return;
    }
    if (binding == test->card_binding && binding) {
        if (!test->action_served)
            test->order_violation = 1;
        if (operation == (uint32_t)FX_FILE_OPEN) {
            FxFileRequest file;
            memcpy(&file, request->data, sizeof(file));
            ++test->file_opens;
            reply->result = (file.mode == FX_FILE_READ_ONLY &&
                             strcmp(file.name, NRAW_TIER_CONFIG_PATH) == 0) ?
                            (uint32_t)FX_OK : (uint32_t)FX_ARGUMENT;
            reply->value[0] = BINDING_FILE;
        } else if (operation == (uint32_t)FX_FILE_READ) {
            ++test->file_reads;
            if (test->config_valid) {
                make_config(test, reply->data);
                reply->bytes = NRAW_TIER_CONFIG_BYTES;
                reply->result = (uint32_t)FX_OK;
            } else {
                reply->result = (uint32_t)FX_EMPTY;
            }
        } else if (operation == (uint32_t)FX_FILE_CLOSE) {
            ++test->file_closes;
            reply->result = (uint32_t)FX_OK;
        } else {
            reply->result = (uint32_t)FX_ARGUMENT;
        }
        return;
    }
    reply->result = (uint32_t)FX_CAPABILITY;
}

static void make_ui_reply(Test *test, const FxServiceRequest *request,
                          FxServiceReply *reply) {
    const uint64_t operation = request->arg[0];
    if (operation == (uint64_t)FX_UI_QUERY) {
        FxUiInfo info = {0};
        info.abi = 1u;
        info.bytes = (uint32_t)sizeof(info);
        info.capabilities = (uint32_t)FX_UI_CAP_ROOT |
                            (uint32_t)FX_UI_CAP_EVENT_REVISION;
        memcpy(reply->data, &info, sizeof(info));
        reply->bytes = (uint32_t)sizeof(info);
        reply->result = (uint32_t)FX_OK;
        return;
    }
    if (operation == (uint64_t)FX_UI_PUT) {
        FxUiControl control;
        memcpy(&control, request->data, sizeof(control));
        ++test->ui_revision;
        if (control.id == NRAW_TIER_UI_OPTION_ID) {
            test->option_revision = test->ui_revision;
            test->option_value = control.value;
        } else if (control.id == 3u) {
            test->action_revision = test->ui_revision;
        } else if (control.id == 4u) {
            test->ui_ready = 1;
        }
        reply->result = (uint32_t)FX_OK;
        reply->value[0] = test->ui_revision;
        return;
    }
    if (operation == (uint64_t)FX_UI_POLL) {
        if (!test->event_pending) {
            reply->result = (uint32_t)FX_EMPTY;
            return;
        }
        FxUiEvent event = test->event;
        test->event_pending = 0;
        event.serial = ++test->event_serial;
        if (event.control == NRAW_TIER_UI_OPTION_ID)
            event.reserved = test->option_revision;
        else if (event.control == 3u)
            event.reserved = test->action_revision;
        if (event.control == 3u && event.event == (uint32_t)FX_INPUT_ACTIVATE)
            test->action_served = 1;
        memcpy(reply->data, &event, sizeof(event));
        reply->bytes = (uint32_t)sizeof(event);
        reply->result = (uint32_t)FX_OK;
        return;
    }
    reply->result = (uint32_t)FX_CAPABILITY;
}

static void make_reply(Test *test, const FxServiceRequest *request,
                       FxServiceReply *reply) {
    reply_base(reply, request->sequence, FX_CAPABILITY);
    if (request->operation == (uint32_t)FX_S_PLATFORM)
        make_platform_reply(test, request, reply);
    else if (request->operation == (uint32_t)FX_S_UI)
        make_ui_reply(test, request, reply);
}

static int poll_pending(const Test *test) {
    return test->exchange.request.sequence != test->exchange.reply.sequence &&
           test->exchange.request.operation == (uint32_t)FX_S_UI &&
           test->exchange.request.arg[0] == (uint64_t)FX_UI_POLL;
}

static int pump_until(Test *test, uint32_t limit) {
    for (uint32_t i = 0u; i < limit; ++i) {
        if (test->ui_ready && poll_pending(test) &&
            test->set_ok >= test->goal_sets)
            return 1;
        if (test->exchange.request.sequence != test->exchange.reply.sequence) {
            FxServiceReply reply;
            make_reply(test, &test->exchange.request, &reply);
            test->exchange.reply = reply;
        }
        if (fenestra_module_entry(&test->api.base) != 0)
            return 0;
        ++test->steps;
    }
    return 0;
}

static int pump_idle(Test *test, uint32_t limit) {
    for (uint32_t i = 0u; i < limit; ++i) {
        if (test->exchange.request.sequence == test->exchange.reply.sequence)
            return 1;
        FxServiceReply reply;
        make_reply(test, &test->exchange.request, &reply);
        test->exchange.reply = reply;
        if (fenestra_module_entry(&test->api.base) != 0)
            return 0;
    }
    return 0;
}

static void queue_event(Test *test, uint32_t control, uint32_t event,
                        uint32_t value) {
    memset(&test->event, 0, sizeof(test->event));
    test->event.control = control;
    test->event.event = event;
    test->event.value = value;
    test->event_pending = 1;
    test->ui_ready = 0;
}

static int deliver_stop(Test *test) {
    if (!test->exchange.request.sequence ||
        test->exchange.request.sequence == test->exchange.reply.sequence)
        return 0;
    FxServiceReply reply;
    reply_base(&reply, test->exchange.request.sequence, FX_EMPTY);
    test->exchange.reply = reply;
    test->api.event = (uint32_t)FX_EVENT_STOP;
    const int result = fenestra_module_entry(&test->api.base);
    test->api.event = 0u;
    return result == 0;
}

static int finish_stop(Test *test) {
    for (uint32_t i = 0u; i < 64u; ++i) {
        if (test->exchange.request.sequence == test->exchange.reply.sequence) {
            FxServiceRequest before = test->exchange.request;
            if (fenestra_module_entry(&test->api.base) != 0)
                return 0;
            if (test->exchange.request.sequence == before.sequence)
                return test->restore_attempts > 0u &&
                       (test->disable_restore || test->restore_ok > 0u);
            continue;
        }
        FxServiceReply reply;
        make_reply(test, &test->exchange.request, &reply);
        test->exchange.reply = reply;
        if (fenestra_module_entry(&test->api.base) != 0)
            return 0;
    }
    return 0;
}

static int run_mode(const char *mode, int disable) {
    Test test;
    memset(&test, 0, sizeof(test));
    test.api.base.abi = FX_ABI;
    test.api.base.bytes = (uint32_t)sizeof(FxServiceModule);
    test.api.service_abi = FX_SERVICE_ABI;
    test.api.capabilities = (uint32_t)FX_SDK_QUERY | (uint32_t)FX_SDK_FILES |
                            (uint32_t)FX_SDK_MENU | (uint32_t)FX_SDK_BINDING;
    test.api.exchange = &test.exchange;
    test.revision = 1u;
    test.active_tier = NRAW_TIER_NONE;
    test.allow_window = 1;
    test.config_valid = 1;
    test.config_tier = NRAW_TIER_NORMAL;
    test.busy_set_left = 1u;
    test.disable_set = disable;
    test.disable_restore = disable;

    if (!pump_until(&test, 120u)) {
        printf("FAIL %s bootstrap %u\n", mode, test.steps);
        return 0;
    }
    if (test.set_attempts || test.restore_attempts ||
        test.open_card_tries || test.file_opens ||
        test.open_ctrl_tries != 1u || test.open_window_tries != 1u) {
        printf("FAIL %s default-off\n", mode);
        return 0;
    }
    if (disable) {
        queue_event(&test, NRAW_TIER_UI_OPTION_ID, FX_INPUT_CHANGE, NRAW_TIER_FINE);
        if (!pump_idle(&test, 160u) || test.set_attempts != 1u ||
            test.restore_attempts != 1u || test.active_tier != NRAW_TIER_NONE ||
            test.open_card_tries) {
            printf("FAIL %s disable\n", mode);
            return 0;
        }
        printf("PASS module-%s: steps=%u\n", mode, test.steps);
        return 1;
    }

    test.goal_sets = 1u;
    queue_event(&test, NRAW_TIER_UI_OPTION_ID, FX_INPUT_CHANGE, NRAW_TIER_FINE);
    if (!pump_until(&test, 200u) || test.set_attempts != 2u ||
        test.last_set_tier != NRAW_TIER_FINE || !test.policy_ok ||
        test.last_set_revision != 1u) {
        printf("FAIL %s select\n", mode);
        return 0;
    }

    test.goal_sets = 2u;
    queue_event(&test, 3u, FX_INPUT_ACTIVATE, 0u);
    if (!pump_until(&test, 220u) || test.order_violation ||
        !test.action_served || test.file_opens != 1u ||
        test.file_reads != 1u || test.file_closes != 1u ||
        test.last_set_tier != NRAW_TIER_NORMAL) {
        printf("FAIL %s config\n", mode);
        return 0;
    }

    test.busy_restore_left = 1u;
    if (!deliver_stop(&test) || !finish_stop(&test) ||
        test.active_tier != NRAW_TIER_NONE || test.restore_ok != 1u) {
        printf("FAIL %s stop\n", mode);
        return 0;
    }
    printf("PASS module-%s: steps=%u\n", mode, test.steps);
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    if (strcmp(argv[1], "disable") == 0)
        return run_mode("disable", 1) ? 0 : 1;
    if (strcmp(argv[1], "modern") == 0)
        return run_mode("modern", 0) ? 0 : 1;
    if (strcmp(argv[1], "legacy") == 0)
        return run_mode("legacy", 0) ? 0 : 1;
    if (strcmp(argv[1], "codec") == 0)
        return run_mode("codec", 0) ? 0 : 1;
    return 2;
}
