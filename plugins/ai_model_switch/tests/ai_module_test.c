#include <assert.h>
#include <string.h>
#include "module.c"

static void test_stop_and_fail_label(void)
{
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .capabilities = FX_SDK_CAPS};
    /* Failure hint shows on stock row 0 when no custom model is active. */
    memset(&g, 0, sizeof(g));
    g.list_handle = 8u;
    g.last_result = FX_IO;
    FxZ63Menu2ListChunk list;
    build_af_list(&list);
    assert(list.selected == 0u && list.labels[0][0] == '*');
    const uint16_t *want = u"原厂模型(加载失败)";
    for (unsigned i = 0; want[i]; ++i) assert(list.labels[0][1u + i] == want[i]);
    /* FX_EVENT_STOP restores active models, detaches callback, and sends FX_LIFE_FINISH. */
    memset(&g, 0, sizeof(g));
    g.ai_binding = 2u;
    g.callback_binding = 1u;
    g.active_mask = UINT32_C(1) << FX_Z63_AI_SLOT_BIRD;
    g.variants[FX_Z63_AI_SLOT_BIRD] = FX_Z63_AI_VARIANT_BIRD_V3;
    api.event = FX_EVENT_STOP;
    unsigned restored = 0, detached = 0, finished = 0;
    for (unsigned tick = 0; tick < 20 && g.stopping != 2u; ++tick) {
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        if (q->operation == FX_S_PLATFORM && q->arg[1] == 2 && q->arg[2] == FX_Z63_AI_RESTORE_ALL)
            ++restored;
        else if (q->operation == FX_S_PLATFORM && q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_DETACH)
            ++detached;
        else if (q->operation == FX_S_LIFECYCLE && q->arg[0] == FX_LIFE_FINISH)
            ++finished;
        ex.reply = (FxServiceReply){.sequence = q->sequence, .result = FX_OK};
    }
    assert(g.stopping == 2u && restored == (unsigned)ai_models_layout_present());
    assert(detached == 1u && finished == 1u && !g.callback_binding);
    assert((!g.active_mask) == (unsigned)ai_models_layout_present());
    assert(fenestra_module_entry(&api.base) == 0);
}

/* Exercise the real SDK exchange, including idle polls and delayed replies. */
int main(void)
{
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .capabilities = FX_SDK_CAPS};
    unsigned polls = 0, events = 0, restores = 0, applies = 0, acks = 0, attempts = 0, m2_reg = 0;
    unsigned selections = 0;
#ifdef TEST_BIRDFIND
    assert(ai_uses_birdfind() && ai_models_layout_present());
    assert(ai_next_variant(FX_Z63_AI_SLOT_BIRD, 0u) == FX_Z63_AI_VARIANT_BIRD_V3);
    assert(!ai_next_variant(FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V3));
    assert(!ai_variant_valid(FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4));
    FxZ63AiApply req;
    assert(!ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V3, 1));
#else
    assert(!ai_uses_birdfind());
#endif
    for (unsigned tick = 0; tick < 120; ++tick) {
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        ex.reply = (FxServiceReply){.sequence = q->sequence, .result = FX_OK};
        if (q->operation == FX_S_UI) {
            if (q->arg[0] != FX_UI_POLL) continue;
            if (ai_uses_birdfind()) { ex.reply.result = FX_EMPTY; continue; }
            FxUiEvent ev = {.control = UI_CHOICE_ID, .event = FX_INPUT_CHANGE,
                            .value = FX_Z63_AI_AIRPLANE};
            if (events++ == 1) ev = (FxUiEvent){.control = UI_ACTION_ID, .event = FX_INPUT_ACTIVATE};
            memcpy(ex.reply.data, &ev, sizeof(ev));
            ex.reply.bytes = sizeof(ev);
        } else if (q->arg[0] == FX_BIND_OPEN) {
            if (!strcmp((const char *)q->data, FX_Z63_CALLBACK_BINDING)) ex.reply.value[0] = 1;
            else if (!strcmp((const char *)q->data, FX_Z63_MENU_BINDING)) ex.reply.value[0] = 3;
            else ex.reply.value[0] = 2;
        } else if (q->arg[1] == 3) {
            if (q->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                assert(q->bytes == sizeof(row));
                memcpy(&row, q->data, sizeof(row));
                if (row.place == FX_Z63_MENU_PLACE_NATIVE_AF_ROW) {
                    assert(m2_reg && ai_models_layout_present());
                    assert(row.control == FX_Z63_MENU2_CONTROL_LIST);
                    ex.reply.value[0] = 8;
                    continue;
                }
                assert(!strcmp(row.id, "ai_model.gate"));
                assert(row.place == FX_Z63_MENU_PLACE_CAT_FOCUS);
                assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
                m2_reg = 1;
                ex.reply.value[0] = 7;
            } else if (q->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_LIST_SET) {
                FxZ63Menu2ListChunk list;
                assert(q->bytes == sizeof(list));
                memcpy(&list, q->data, sizeof(list));
                assert(list.handle == 8 && list.count == list.total);
                assert(list.count == (ai_uses_birdfind() ? 6u : 9u));
                assert(list.labels[list.selected][0] == '*');
                if (ai_uses_birdfind()) {
                    assert(list.selected == (applies && restores == 1 ? 3u : 0u));
                    if (restores == 2) {
                        assert(selections == 4 && applies == 1 && !g.active_mask);
                        test_stop_and_fail_label();
                        return 0;
                    }
                }
            } else if (q->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE) {
                assert(g.list_handle == 8);
            } else if (ai_uses_birdfind() && q->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT &&
                       q->data[0] == 8) {
                /* Stale handle, out of range, bird from Auto, restore stock. */
                FxZ63Menu2Event e = {.handle = selections ? 8u : 9u, .event = 1u,
                    .value = selections == 1 ? 6u : selections == 3 ? 0u : 3u};
                ++selections;
                memcpy(ex.reply.data, &e, sizeof(e));
                ex.reply.bytes = sizeof(e);
            } else {
                ex.reply.result = FX_EMPTY;
            }
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_POLL) {
            if (ai_uses_birdfind() || ++polls <= 2) {
                ex.reply.result = FX_EMPTY;
            } else {
                assert(events == 2);
                if (polls == 3) {
                    assert(applies == (unsigned)ai_models_layout_present());
                    assert(restores == 2u * applies);
                    assert(strstr(g.status, applies ? "优化" : "未内置布局表"));
                }
                ex.reply.value[0] = polls;
                ex.reply.value[1] = polls == 3 ? 99u : FX_Z63_CB_AI_ROLLBACK;
            }
        } else if (q->arg[1] == 1 && q->arg[2] == FX_Z63_CB_ACK) {
            FxZ63CallbackAck ack;
            memcpy(&ack, q->data, sizeof(ack));
            assert(ack.sequence == polls && ack.result != FX_OK);
            if (++acks == 1) {
                assert(ack.result == FX_ARGUMENT && restores == 2u * applies);
            } else {
                assert(ack.result == (applies ? FX_IO : FX_CAPABILITY));
                assert(fenestra_module_entry(&api.base) == 0);
                assert(strstr(g.status, applies ? "恢复原厂失败" : "未内置布局表"));
                assert(m2_reg == 1);
                assert(g.active_mask == (applies << FX_Z63_AI_SLOT_AIRPLANE));
                test_stop_and_fail_label();
                return 0;
            }
        } else if (q->arg[1] == 2) {
            assert(ai_models_layout_present());
            if (q->arg[2] == FX_Z63_AI_RESTORE_ALL) {
                if (++restores == 3) ex.reply.result = FX_IO;
            } else {
                assert(q->arg[2] == FX_Z63_AI_APPLY);
                FxZ63AiApply attempt;
                assert(q->bytes == sizeof(attempt));
                memcpy(&attempt, q->data, sizeof(attempt));
                assert(attempt.path[0] == (attempts == 0 ? 'A' : 'B'));
                if (ai_uses_birdfind()) {
                    assert(selections == 3 && attempt.spec.slot == FX_Z63_AI_SLOT_BIRD);
                    assert(attempt.variant == FX_Z63_AI_VARIANT_BIRD_V3 && attempt.version == 3);
                    assert(attempt.payload_crc == attempt.spec.alt_crc);
                    assert(!strcmp(attempt.path + 1, ":\\FENESTRA\\MODELS\\BIRDFIND.BIN"));
                } else {
                    assert(attempt.spec.slot == FX_Z63_AI_SLOT_AIRPLANE);
                    assert(attempt.payload_crc == attempt.spec.opt_crc);
                }
                if (++attempts == 1) ex.reply.result = FX_IO;
                else { assert(attempts == 2); ++applies; }
            }
        }
    }
    assert(0 && "callback or UI stalled");
}
