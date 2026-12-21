#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "nraw_tier_policy.h"

#include <stdio.h>
#include <string.h>

int fenestra_module_entry(const FxModuleServices *);

enum {
    MODE_LEGACY = 0,
    MODE_MODERN = 1,
    MODE_CODEC = 2,
    MODE_DISABLE = 3,
};
enum {
    KIND_MODERN = 1,
    KIND_TIER = 2,
    KIND_CODEC = 3,
};
enum {
    BINDING_CTRL_MODERN = 0x1001u,
    BINDING_CTRL_TIER = 0x1002u,
    BINDING_CTRL_CODEC = 0x1003u,
    BINDING_WINDOW = 0x2001u,
    BINDING_CARD = 0x3001u,
    BINDING_FILE = 0x4001u,
};

typedef struct {
    FxServiceModule api;
    FxServiceExchange exchange;
    int allow_modern;
    int allow_tier;
    int allow_codec;
    int allow_window;
    int window_status_ok;
    int codec_wide;
    int config_valid;
    int disable_set;
    int disable_restore;
    uint32_t config_tier;
    uint32_t active_tier;
    uint32_t goal_sets;
    uint32_t busy_set_left;
    uint32_t busy_restore_left;
    uint64_t ctrl_binding;
    uint64_t window_binding;
    uint64_t card_binding;
    int ctrl_kind;
    uint32_t open_modern_tries;
    uint32_t open_tier_tries;
    uint32_t open_codec_tries;
    uint32_t open_window_tries;
    uint32_t open_card_tries;
    uint32_t codec_status_tries;
    uint32_t window_status_tries;
    uint32_t set_attempts;
    uint32_t set_ok;
    uint32_t restore_attempts;
    uint32_t restore_ok;
    uint32_t file_opens;
    uint32_t file_reads;
    uint32_t file_closes;
    uint32_t last_set_tier;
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
} Test;

static void put32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static uint32_t checksum(uint32_t tier)
{
    return NRAW_TIER_CONFIG_MAGIC ^ 1u ^ tier ^ UINT32_C(0xa5c35a3c);
}

static void make_config(Test *test, uint8_t record[NRAW_TIER_CONFIG_BYTES])
{
    memset(record, 0, NRAW_TIER_CONFIG_BYTES);
    put32(record + 0u, NRAW_TIER_CONFIG_MAGIC);
    put32(record + 4u, 1u);
    put32(record + 8u, test->config_tier);
    put32(record + 12u, 0u);
    put32(record + 16u, checksum(test->config_tier));
}

static int name_is(const FxServiceRequest *request, const char *name)
{
    char copy[64];
    memcpy(copy, request->data, sizeof(copy));
    return copy[sizeof(copy) - 1u] == 0 && strcmp(copy, name) == 0;
}

static void reply_base(FxServiceReply *reply, uint32_t sequence,
                       FxResult result)
{
    memset(reply, 0, sizeof(*reply));
    reply->sequence = sequence;
    reply->result = (uint32_t)result;
}

static void open_reply(FxServiceReply *reply, int *allowed,
                       uint32_t *tries, uint64_t binding)
{
    ++*tries;
    if (*allowed) {
        reply->result = (uint32_t)FX_OK;
        reply->value[0] = binding;
    } else {
        reply->result = (uint32_t)FX_CAPABILITY;
    }
}

static void make_platform_reply(Test *test, const FxServiceRequest *request,
                                FxServiceReply *reply)
{
    if (request->arg[0] == (uint64_t)FX_BIND_OPEN) {
        if (name_is(request, "z63.nraw")) {
            open_reply(reply, &test->allow_modern, &test->open_modern_tries,
                       BINDING_CTRL_MODERN);
            if (reply->result == (uint32_t)FX_OK) {
                test->ctrl_binding = BINDING_CTRL_MODERN;
                test->ctrl_kind = KIND_MODERN;
            }
        } else if (name_is(request, NRAW_TIER_BINDING)) {
            open_reply(reply, &test->allow_tier, &test->open_tier_tries,
                       BINDING_CTRL_TIER);
            if (reply->result == (uint32_t)FX_OK) {
                test->ctrl_binding = BINDING_CTRL_TIER;
                test->ctrl_kind = KIND_TIER;
            }
        } else if (name_is(request, "camera.video.codec_nraw")) {
            open_reply(reply, &test->allow_codec, &test->open_codec_tries,
                       BINDING_CTRL_CODEC);
            if (reply->result == (uint32_t)FX_OK) {
                test->ctrl_binding = BINDING_CTRL_CODEC;
                test->ctrl_kind = KIND_CODEC;
            }
        } else if (name_is(request, "camera.sensor.window")) {
            open_reply(reply, &test->allow_window, &test->open_window_tries,
                       BINDING_WINDOW);
            if (reply->result == (uint32_t)FX_OK)
                test->window_binding = BINDING_WINDOW;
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

    uint64_t binding = request->arg[1];
    uint32_t operation = (uint32_t)request->arg[2];
    if (binding == test->ctrl_binding && binding) {
        if (test->ctrl_kind == KIND_MODERN) {
            if (request->bytes == sizeof(FxZ63NrawRequest)) {
                uint32_t tier = (uint32_t)request->data[0] |
                                (uint32_t)request->data[1] << 8 |
                                (uint32_t)request->data[2] << 16 |
                                (uint32_t)request->data[3] << 24;
                ++test->set_attempts;
                if (test->disable_set) {
                    reply->result = (uint32_t)FX_CAPABILITY;
                } else if (test->busy_set_left) {
                    --test->busy_set_left;
                    reply->result = (uint32_t)FX_BUSY;
                } else {
                    test->active_tier = tier;
                    test->last_set_tier = tier;
                    ++test->set_ok;
                    reply->result = (uint32_t)FX_OK;
                }
            } else if (!request->bytes &&
                       operation == (uint32_t)FX_Z63_NRAW_RESTORE) {
                ++test->restore_attempts;
                if (test->disable_restore) {
                    test->active_tier = NRAW_TIER_NONE;
                    reply->result = (uint32_t)FX_CAPABILITY;
                } else if (test->busy_restore_left) {
                    --test->busy_restore_left;
                    reply->result = (uint32_t)FX_BUSY;
                } else {
                    test->active_tier = NRAW_TIER_NONE;
                    ++test->restore_ok;
                    reply->result = (uint32_t)FX_OK;
                }
            } else {
                reply->result = (uint32_t)FX_ARGUMENT;
            }
            return;
        }
        if (operation == (uint32_t)NRAW_TIER_OP_STATUS && !request->bytes) {
            ++test->codec_status_tries;
            memset(reply->data, 0, NRAW_TIER_CODEC_STATUS_BYTES);
            if (test->codec_wide) {
                put32(reply->data + 0u, 7u);
                put32(reply->data + 4u, 1u);
                put32(reply->data + 8u, 1u);
                put32(reply->data + 12u, test->active_tier);
                reply->bytes = NRAW_TIER_CODEC_STATUS_BYTES;
            } else {
                put32(reply->data + 0u, NRAW_TIER_PHASE_ACTIVE);
                put32(reply->data + 4u, test->active_tier);
                put32(reply->data + 8u, 1u);
                put32(reply->data + 12u, 1u);
                put32(reply->data + 16u, 1u);
                reply->bytes = 48u;
            }
            reply->result = (uint32_t)FX_OK;
            return;
        }
        if (operation == (uint32_t)NRAW_TIER_OP_SET && !request->bytes) {
            uint32_t tier = (uint32_t)request->arg[3];
            ++test->set_attempts;
            if (test->disable_set) {
                reply->result = (uint32_t)FX_CAPABILITY;
            } else if (test->busy_set_left) {
                --test->busy_set_left;
                reply->result = (uint32_t)FX_BUSY;
            } else {
                test->active_tier = tier;
                test->last_set_tier = tier;
                ++test->set_ok;
                reply->result = (uint32_t)FX_OK;
            }
            return;
        }
        if (operation == (uint32_t)NRAW_TIER_OP_CLEAR && !request->bytes) {
            ++test->restore_attempts;
            if (test->disable_restore) {
                test->active_tier = NRAW_TIER_NONE;
                reply->result = (uint32_t)FX_CAPABILITY;
            } else if (test->busy_restore_left) {
                --test->busy_restore_left;
                reply->result = (uint32_t)FX_BUSY;
            } else {
                test->active_tier = NRAW_TIER_NONE;
                ++test->restore_ok;
                reply->result = (uint32_t)FX_OK;
            }
            return;
        }
        reply->result = (uint32_t)FX_ARGUMENT;
        return;
    }
    if (binding == test->window_binding && binding) {
        ++test->window_status_tries;
        if (test->window_status_ok) {
            memset(reply->data, 0, NRAW_TIER_WINDOW_STATUS_BYTES);
            put32(reply->data + 0u, 3u);
            put32(reply->data + 4u, 1u);
            put32(reply->data + 16u, 6060u);
            put32(reply->data + 20u, 4040u);
            put32(reply->data + 24u, 1u);
            reply->bytes = NRAW_TIER_WINDOW_STATUS_BYTES;
            reply->result = (uint32_t)FX_OK;
        } else {
            reply->result = (uint32_t)FX_CAPABILITY;
        }
        return;
    }
    if (binding == test->card_binding && binding) {
        if (!test->action_served)
            test->order_violation = 1;
        if (operation == (uint32_t)FX_FILE_OPEN) {
            FxFileRequest file;
            memcpy(&file, request->data, sizeof(file));
            ++test->file_opens;
            if (file.mode != FX_FILE_READ_ONLY ||
                strcmp(file.name, NRAW_TIER_CONFIG_PATH) != 0) {
                reply->result = (uint32_t)FX_ARGUMENT;
            } else {
                reply->result = (uint32_t)FX_OK;
                reply->value[0] = BINDING_FILE;
            }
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
                          FxServiceReply *reply)
{
    uint64_t operation = request->arg[0];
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
        if (event.control == 3u &&
            event.event == (uint32_t)FX_INPUT_ACTIVATE)
            test->action_served = 1;
        memcpy(reply->data, &event, sizeof(event));
        reply->bytes = (uint32_t)sizeof(event);
        reply->result = (uint32_t)FX_OK;
        return;
    }
    reply->result = (uint32_t)FX_CAPABILITY;
}

static void make_reply(Test *test, const FxServiceRequest *request,
                       FxServiceReply *reply)
{
    reply_base(reply, request->sequence, FX_CAPABILITY);
    if (request->operation == (uint32_t)FX_S_PLATFORM)
        make_platform_reply(test, request, reply);
    else if (request->operation == (uint32_t)FX_S_UI)
        make_ui_reply(test, request, reply);
}

static int poll_pending(const Test *test)
{
    return test->exchange.request.sequence != test->exchange.reply.sequence &&
           test->exchange.request.operation == (uint32_t)FX_S_UI &&
           test->exchange.request.arg[0] == (uint64_t)FX_UI_POLL;
}

static int goal_met(const Test *test)
{
    if (!test->ui_ready || !poll_pending(test) || test->set_ok < test->goal_sets)
        return 0;
    return 1;
}

static int pump_until(Test *test, uint32_t limit)
{
    for (uint32_t i = 0u; i < limit; ++i) {
        if (goal_met(test))
            return 1;
        if (test->exchange.request.sequence !=
            test->exchange.reply.sequence) {
            FxServiceReply reply;
            make_reply(test, &test->exchange.request, &reply);
            test->exchange.reply = reply;
        }
        int result = fenestra_module_entry(&test->api.base);
        ++test->steps;
        if (result != 0) {
            printf("entry returned %d at step %u\n", result, test->steps);
            return 0;
        }
    }
    return goal_met(test);
}

static int pump_idle(Test *test, uint32_t limit)
{
    for (uint32_t i = 0u; i < limit; ++i) {
        if (test->exchange.request.sequence ==
            test->exchange.reply.sequence)
            return 1;
        FxServiceReply reply;
        make_reply(test, &test->exchange.request, &reply);
        test->exchange.reply = reply;
        if (fenestra_module_entry(&test->api.base) != 0)
            return 0;
    }
    return 0;
}

static int deliver_stop(Test *test)
{
    if (!test->exchange.request.sequence ||
        test->exchange.request.sequence == test->exchange.reply.sequence)
        return 0;
    FxServiceReply reply;
    reply_base(&reply, test->exchange.request.sequence, FX_EMPTY);
    test->exchange.reply = reply;
    test->api.event = (uint32_t)FX_EVENT_STOP;
    int result = fenestra_module_entry(&test->api.base);
    test->api.event = 0u;
    return result == 0;
}

static int finish_stop(Test *test)
{
    for (uint32_t i = 0u; i < 16u; ++i) {
        if (test->exchange.request.sequence ==
            test->exchange.reply.sequence) {
            FxServiceRequest before = test->exchange.request;
            if (fenestra_module_entry(&test->api.base) != 0)
                return 0;
            return test->exchange.request.sequence == before.sequence &&
                   test->restore_attempts > 0u &&
                   test->restore_ok > 0u;
        }
        FxServiceReply reply;
        make_reply(test, &test->exchange.request, &reply);
        test->exchange.reply = reply;
        if (fenestra_module_entry(&test->api.base) != 0)
            return 0;
    }
    return 0;
}

static void queue_event(Test *test, uint32_t control, uint32_t event,
                        uint32_t value)
{
    memset(&test->event, 0, sizeof(test->event));
    test->event.control = control;
    test->event.event = event;
    test->event.value = value;
    test->event_pending = 1;
    test->ui_ready = 0;
}

static int fail(const char *name, const char *what)
{
    printf("FAIL %s: %s\n", name, what);
    return 0;
}

static int run_mode(int mode)
{
    Test test;
    memset(&test, 0, sizeof(test));
    test.api.base.abi = FX_ABI;
    test.api.base.bytes = (uint32_t)sizeof(FxServiceModule);
    test.api.service_abi = FX_SERVICE_ABI;
    test.api.capabilities = (uint32_t)FX_SDK_QUERY | (uint32_t)FX_SDK_FILES |
                            (uint32_t)FX_SDK_MENU |
                            (uint32_t)FX_SDK_BINDING;
    test.api.exchange = &test.exchange;
    test.active_tier = NRAW_TIER_NONE;
    test.allow_window = 1;
    test.window_status_ok = 1;
    test.allow_modern = mode == MODE_MODERN;
    test.allow_tier = mode == MODE_LEGACY;
    test.allow_codec = mode == MODE_CODEC;
    test.codec_wide = mode == MODE_CODEC;
    if (mode == MODE_DISABLE) {
        test.allow_tier = 1;
        test.disable_set = 1;
        test.disable_restore = 1;
    }
    test.config_valid = 1;
    test.config_tier = NRAW_TIER_NORMAL;
    if (mode == MODE_CODEC)
        test.active_tier = NRAW_TIER_NORMAL;

    if (!pump_until(&test, 80u))
        return fail("bootstrap", "did not reach ready UI");
    if (test.set_attempts || test.restore_attempts ||
        test.open_card_tries || test.file_opens)
        return fail("default-off", "runtime changed state or touched card");
    if (mode == MODE_LEGACY &&
        (!test.open_modern_tries || !test.open_tier_tries ||
         test.open_codec_tries))
        return fail("fallback", "legacy alias order wrong");
    if (mode == MODE_CODEC &&
        (!test.open_modern_tries || !test.open_tier_tries ||
         !test.open_codec_tries || test.option_value != NRAW_TIER_NORMAL))
        return fail("codec", "wide status or fallback wrong");
    if (mode == MODE_MODERN && !test.open_modern_tries)
        return fail("modern", "z63.nraw was not opened");

    if (mode == MODE_CODEC) {
        printf("PASS module-%s: steps=%u\n",
               mode == MODE_MODERN ? "modern" : "codec", test.steps);
        return 1;
    }
    if (mode == MODE_DISABLE) {
        queue_event(&test, NRAW_TIER_UI_OPTION_ID, FX_INPUT_CHANGE,
                    NRAW_TIER_FINE);
        if (!pump_idle(&test, 80u) || test.set_attempts != 1u ||
            test.restore_attempts != 1u ||
            test.active_tier != NRAW_TIER_NONE || test.open_card_tries)
            return fail("disable", "capability rollback did not restore stock");
        printf("PASS module-disable: steps=%u\n", test.steps);
        return 1;
    }

    test.busy_set_left = mode == MODE_LEGACY ? 2u : 0u;
    test.goal_sets = 1u;
    queue_event(&test, NRAW_TIER_UI_OPTION_ID, FX_INPUT_CHANGE,
                NRAW_TIER_FINE);
    if (!pump_until(&test, 160u))
        return fail("select", "tier selection did not complete");
    if (test.set_attempts != (mode == MODE_LEGACY ? 3u : 1u) ||
        test.last_set_tier != NRAW_TIER_FINE)
        return fail("select", "SET payload or retry count wrong");

    test.goal_sets = 2u;
    queue_event(&test, 3u, FX_INPUT_ACTIVATE, 0u);
    if (!pump_until(&test, 180u))
        return fail("config", "saved tier restore did not complete");
    if (test.order_violation || !test.action_served ||
        test.file_opens != 1u || test.file_reads != 1u ||
        test.file_closes != 1u || test.last_set_tier != NRAW_TIER_NORMAL)
        return fail("config", "card order or saved tier wrong");

    test.busy_restore_left = 1u;
    if (!deliver_stop(&test) || !finish_stop(&test))
        return fail("stop", "restore did not finish");
    if (test.active_tier != NRAW_TIER_NONE ||
        test.restore_attempts != 2u || test.restore_ok != 1u)
        return fail("stop", "stock restore not recorded");

    printf("PASS module-%s: steps=%u\n",
           mode == MODE_MODERN ? "modern" : "legacy", test.steps);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    if (strcmp(argv[1], "legacy") == 0)
        return run_mode(MODE_LEGACY) ? 0 : 1;
    if (strcmp(argv[1], "modern") == 0)
        return run_mode(MODE_MODERN) ? 0 : 1;
    if (strcmp(argv[1], "codec") == 0)
        return run_mode(MODE_CODEC) ? 0 : 1;
    if (strcmp(argv[1], "disable") == 0)
        return run_mode(MODE_DISABLE) ? 0 : 1;
    return 2;
}
