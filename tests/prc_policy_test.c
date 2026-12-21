#include "prc_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int checks_run;
static int checks_failed;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++checks_run;                                                       \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++checks_failed;                                                \
        }                                                                   \
    } while (0)

static prc_state base_state(void)
{
    prc_state state;
    memset(&state, 0, sizeof(state));
    state.file_type = 2u;
    state.tone = PRC_TONE_SDR;
    state.grade = PRC_GRADE_HQ;
    state.master = 1;
    state.admitted = 1;
    state.writer_ready = 1;
    state.writer_slot = PRC_SLOT_STOCK;
    return state;
}

static prc_state active_state(uint32_t grade)
{
    prc_state state = base_state();
    state.file_type = PRC_FILE_TYPE_PRO_RES;
    state.tone = PRC_TONE_NLOG;
    state.grade = grade;
    state.writer_slot = PRC_SLOT_OWN;
    state.writer_active = 1;
    state.captured = 1;
    state.saved_type = 2u;
    state.saved_tone = PRC_TONE_SDR;
    state.owner = 7u;
    state.token = 9u;
    return state;
}

static void stock_template(uint8_t out[PRC_TEMPLATE_LEN])
{
    memset(out, 0, PRC_TEMPLATE_LEN);
    memcpy(out + 4, "apch", 4);
    out[PRC_TEMPLATE_NAME_LEN_OFF] = 19u;
    memcpy(out + PRC_TEMPLATE_NAME_OFF, "Apple ProRes 422 HQ", 19u);
}

static void expect_name(const uint8_t *out, const char *name, uint8_t length,
                        char tail)
{
    CHECK(out[4] == 'a' && out[5] == 'p' && out[6] == 'c' &&
          out[7] == (uint8_t)tail);
    CHECK(out[PRC_TEMPLATE_NAME_LEN_OFF] == length);
    CHECK(memcmp(out + PRC_TEMPLATE_NAME_OFF, name, length) == 0);
    CHECK(out[PRC_TEMPLATE_NAME_OFF + length] == 0u);
    CHECK(out[PRC_TEMPLATE_NAME_OFF + PRC_TEMPLATE_NAME_BYTES - 1u] == 0u);
}

static void test_grades_and_row(void)
{
    CHECK(prc_grade_valid(0u));
    CHECK(prc_grade_valid(3u));
    CHECK(!prc_grade_valid(4u));
    CHECK(!prc_grade_valid(0xffffffffu));

    CHECK(prc_prores_selection_active(4u, 0u));
    CHECK(prc_prores_selection_active(4u, 2u));
    CHECK(!prc_prores_selection_active(4u, 3u));
    CHECK(!prc_prores_selection_active(2u, 0u));

    CHECK(prc_writer_type_value(0u) == 0u);
    CHECK(prc_writer_type_value(2u) == 2u);
    CHECK(prc_writer_type_value(4u) == 0u);
    CHECK(prc_writer_type_value(99u) == 0u);

    prc_state state = active_state(PRC_GRADE_LT);
    CHECK(prc_effective_grade(&state) == PRC_GRADE_LT);
    state.master = 0;
    CHECK(prc_effective_grade(&state) == PRC_GRADE_HQ);
    state = active_state(PRC_GRADE_LT);
    state.file_type = 2u;
    CHECK(prc_effective_grade(&state) == PRC_GRADE_HQ);
    state = active_state(PRC_GRADE_LT);
    state.tone = 3u;
    CHECK(prc_effective_grade(&state) == PRC_GRADE_HQ);
    state = active_state(7u);
    CHECK(prc_effective_grade(&state) == PRC_GRADE_HQ);
    CHECK(prc_effective_grade(NULL) == PRC_GRADE_HQ);

    state = base_state();
    prc_row_status row = prc_read_row(&state);
    CHECK(row.readable == 1);
    CHECK(row.value == PRC_GRADE_HQ);
    CHECK(row.writable == 1);
    state.master = 0;
    row = prc_read_row(&state);
    CHECK(row.readable == 1 && row.value == PRC_GRADE_HQ && row.writable == 0);
    state = base_state();
    state.admitted = 0;
    CHECK(prc_read_row(&state).writable == 0);
    state = base_state();
    state.movie = 1u;
    CHECK(prc_read_row(&state).writable == 0);
    state = active_state(PRC_GRADE_422);
    row = prc_read_row(&state);
    CHECK(row.value == PRC_GRADE_422 && row.writable == 1);
    state.writer_slot = PRC_SLOT_FOREIGN;
    row = prc_read_row(&state);
    CHECK(row.value == PRC_GRADE_422 && row.writable == 0);
    state = active_state(PRC_GRADE_422);
    state.writer_ready = 0;
    CHECK(prc_read_row(&state).writable == 0);
    state.master = 0;
    row = prc_read_row(&state);
    CHECK(row.value == PRC_GRADE_HQ && row.writable == 0);
    row = prc_read_row(NULL);
    CHECK(row.readable == 0 && row.value == 0u && row.writable == 0);
}

static void test_apply_plan(void)
{
    prc_state state = base_state();
    prc_apply_plan plan = prc_plan_apply(&state, 4u);
    CHECK(plan.result == PRC_ERR_ARGUMENT);
    CHECK(!plan.capture && !plan.set_type && !plan.writer_restore);
    CHECK(prc_plan_apply(NULL, 0u).result == PRC_ERR_ARGUMENT);

    state.master = 0;
    CHECK(prc_plan_apply(&state, 0u).result == PRC_ERR_CAPABILITY);
    state = base_state();
    state.movie = 1u;
    CHECK(prc_plan_apply(&state, 0u).result == PRC_ERR_BUSY);
    state = base_state();
    state.admitted = 0;
    CHECK(prc_plan_apply(&state, 0u).result == PRC_ERR_INTERRUPTED);

    state = base_state();
    state.writer_ready = 0;
    CHECK(prc_plan_apply(&state, PRC_GRADE_422).result == PRC_ERR_CAPABILITY);
    plan = prc_plan_apply(&state, PRC_GRADE_HQ);
    CHECK(plan.result == PRC_OK);
    CHECK(plan.capture == 1 && plan.set_type == 1 && plan.reset_tone == 0);
    CHECK(plan.writer_install == 0 && plan.writer_restore == 1);

    state = base_state();
    plan = prc_plan_apply(&state, PRC_GRADE_422);
    CHECK(plan.result == PRC_OK);
    CHECK(plan.capture == 1 && plan.set_type == 1 && plan.reset_tone == 0);
    CHECK(plan.writer_install == 1 && plan.writer_restore == 0);

    state.file_type = PRC_FILE_TYPE_PRO_RES;
    state.captured = 1;
    state.tone = 2u;
    plan = prc_plan_apply(&state, PRC_GRADE_PROXY);
    CHECK(plan.result == PRC_OK);
    CHECK(plan.capture == 0 && plan.set_type == 0 && plan.reset_tone == 0);
    state.tone = 5u;
    plan = prc_plan_apply(&state, PRC_GRADE_LT);
    CHECK(plan.result == PRC_OK && plan.reset_tone == 1);
}

static void test_capture_commit_verify(void)
{
    prc_state state = base_state();
    prc_capture_before_apply(&state);
    CHECK(state.captured == 1);
    CHECK(state.saved_type == 2u && state.saved_tone == 0u);
    state.file_type = 9u;
    state.tone = 2u;
    prc_capture_before_apply(&state);
    CHECK(state.saved_type == 2u && state.saved_tone == 0u);
    prc_capture_before_apply(NULL);

    state = base_state();
    state.pending = 1;
    prc_commit_apply(&state, PRC_GRADE_LT);
    CHECK(state.file_type == PRC_FILE_TYPE_PRO_RES);
    CHECK(state.tone == PRC_TONE_SDR);
    CHECK(state.grade == PRC_GRADE_LT);
    CHECK(state.pending == 0);
    state.tone = 2u;
    prc_commit_apply(&state, PRC_GRADE_422);
    CHECK(state.tone == PRC_TONE_NLOG && state.grade == PRC_GRADE_422);
    state.tone = 5u;
    prc_commit_apply(&state, PRC_GRADE_HQ);
    CHECK(state.tone == PRC_TONE_SDR);
    state = base_state();
    prc_commit_apply(&state, 4u);
    CHECK(state.grade == PRC_GRADE_HQ && state.file_type == 2u);
    prc_commit_apply(NULL, 1u);

    CHECK(prc_verify_after_apply(4u, 0u) == PRC_OK);
    CHECK(prc_verify_after_apply(4u, 2u) == PRC_OK);
    CHECK(prc_verify_after_apply(4u, 3u) == PRC_ERR_INTEGRITY);
    CHECK(prc_verify_after_apply(2u, 0u) == PRC_ERR_INTEGRITY);

    state = base_state();
    state.captured = 1;
    prc_fail_apply(&state);
    CHECK(state.pending == 1 && state.captured == 1);
    state = base_state();
    prc_fail_apply(&state);
    CHECK(state.pending == 0);
    prc_fail_apply(NULL);
}

static void test_restore(void)
{
    prc_state state = active_state(PRC_GRADE_422);
    state.movie = 1u;
    prc_restore_plan plan = prc_plan_restore(&state);
    CHECK(plan.result == PRC_ERR_BUSY && plan.writer_restore == 0);

    state = base_state();
    plan = prc_plan_restore(&state);
    CHECK(plan.result == PRC_OK && plan.writer_restore == 1);
    CHECK(!plan.restore_type && !plan.restore_tone);
    CHECK(!plan.clear_capture && !plan.reset_grade);

    state = active_state(PRC_GRADE_422);
    state.tone = 2u;
    plan = prc_plan_restore(&state);
    CHECK(plan.result == PRC_OK);
    CHECK(plan.restore_type == 1 && plan.restore_tone == 1);
    CHECK(plan.clear_capture == 1 && plan.reset_grade == 1);
    CHECK(plan.writer_restore == 1);

    state.saved_type = 4u;
    state.saved_tone = 2u;
    plan = prc_plan_restore(&state);
    CHECK(plan.restore_type == 0 && plan.restore_tone == 0);
    state.saved_type = 16u;
    state.saved_tone = 3u;
    plan = prc_plan_restore(&state);
    CHECK(plan.restore_type == 0 && plan.restore_tone == 0);
    CHECK(plan.clear_capture == 1);
    CHECK(prc_plan_restore(NULL).result == PRC_OK);

    state = active_state(PRC_GRADE_422);
    state.tone = 2u;
    state.pending = 1;
    prc_commit_restore(&state, PRC_OK);
    CHECK(state.file_type == 2u && state.tone == 0u);
    CHECK(state.captured == 0 && state.pending == 0);
    CHECK(state.owner == 0u && state.token == 0u);
    CHECK(state.grade == PRC_GRADE_HQ);

    state = active_state(PRC_GRADE_422);
    state.saved_type = 16u;
    state.saved_tone = 3u;
    prc_commit_restore(&state, PRC_OK);
    CHECK(state.file_type == 4u && state.tone == 2u);
    CHECK(state.captured == 0 && state.grade == PRC_GRADE_HQ);

    state = active_state(PRC_GRADE_LT);
    state.pending = 1;
    prc_commit_restore(&state, PRC_ERR_IO);
    CHECK(state.captured == 1 && state.pending == 1);
    CHECK(state.grade == PRC_GRADE_LT && state.file_type == 4u);
    CHECK(state.owner == 7u && state.token == 9u);
    prc_commit_restore(NULL, PRC_OK);

    state = base_state();
    prc_master_off_plan off = prc_plan_master_off(&state);
    CHECK(off.settings_restore == 1 && off.writer_restore == 1 && off.defer == 0);
    state.movie = 1u;
    state.captured = 1;
    off = prc_plan_master_off(&state);
    CHECK(off.settings_restore == 0 && off.writer_restore == 1 && off.defer == 1);
    state.captured = 0;
    off = prc_plan_master_off(&state);
    CHECK(off.defer == 0 && off.writer_restore == 1);
    off = prc_plan_master_off(NULL);
    CHECK(!off.settings_restore && !off.defer && !off.writer_restore);
}

static void test_writer_edits(void)
{
    uint32_t field = 0u;
    CHECK(prc_writer_type_rewrite(&field, PRC_GRADE_422) == 1 && field == 1u);
    field = 0u;
    CHECK(prc_writer_type_rewrite(&field, PRC_GRADE_PROXY) == 1 && field == 3u);
    field = 0u;
    CHECK(prc_writer_type_rewrite(&field, PRC_GRADE_HQ) == 0 && field == 0u);
    CHECK(prc_writer_type_rewrite(&field, 4u) == 0 && field == 0u);
    field = 5u;
    CHECK(prc_writer_type_rewrite(&field, PRC_GRADE_LT) == 0 && field == 5u);
    CHECK(prc_writer_type_rewrite(NULL, PRC_GRADE_422) == 0);

    uint8_t stock[PRC_TEMPLATE_LEN];
    uint8_t out[PRC_TEMPLATE_LEN];
    stock_template(stock);
    stock[0] = 0x5au;
    stock[82] = 0xa5u;
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN, PRC_GRADE_HQ) == 0);
    CHECK(memcmp(stock, out, PRC_TEMPLATE_LEN) == 0);
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN, PRC_GRADE_422) == 1);
    expect_name(out, "Apple ProRes 422", 16u, 'n');
    CHECK(out[0] == 0x5au && out[82] == 0xa5u);
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN, PRC_GRADE_LT) == 1);
    expect_name(out, "Apple ProRes 422 LT", 19u, 's');
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN, PRC_GRADE_PROXY) ==
          1);
    expect_name(out, "Apple ProRes 422 Proxy", 22u, 'o');
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN - 1u,
                              PRC_GRADE_422) == 0);
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN + 1u,
                              PRC_GRADE_422) == 0);
    CHECK(prc_writer_template(stock, out, PRC_TEMPLATE_LEN, 4u) == 0);
    CHECK(prc_writer_template(NULL, out, PRC_TEMPLATE_LEN, PRC_GRADE_422) == 0);
    CHECK(prc_writer_template(stock, NULL, PRC_TEMPLATE_LEN,
                              PRC_GRADE_422) == 0);

    CHECK(prc_writer_nctg(0u, 4u, 0u) == 1u);
    CHECK(prc_writer_nctg(0u, 4u, 1u) == 1u);
    CHECK(prc_writer_nctg(0u, 3u, 0u) == 0u);
    CHECK(prc_writer_nctg(1u, 4u, 0u) == 0u);
    CHECK(prc_writer_nctg(3u, 4u, 1u) == 1u);

    CHECK(prc_writer_fourcc(0x6170636eu) == 0x61706368u);
    CHECK(prc_writer_fourcc(0x61706373u) == 0x61706368u);
    CHECK(prc_writer_fourcc(0x6170636fu) == 0x61706368u);
    CHECK(prc_writer_fourcc(0x61706368u) == 0x61706368u);
    CHECK(prc_writer_fourcc(0x4e524157u) == 0x4e524157u);
}

static void test_writer_state_and_gates(void)
{
    prc_state state = base_state();
    CHECK(!prc_writer_active(&state));
    state.writer_active = 1;
    CHECK(prc_writer_active(&state));
    state.master = 0;
    CHECK(!prc_writer_active(&state));
    state = base_state();
    state.writer_active = 1;
    state.writer_ready = 0;
    CHECK(!prc_writer_active(&state));
    CHECK(!prc_writer_active(NULL));

    prc_writer_probe(&state, PRC_SLOT_STOCK);
    CHECK(state.writer_ready == 1 && state.writer_active == 0);
    state.writer_active = 1;
    prc_writer_probe(&state, PRC_SLOT_FOREIGN);
    CHECK(state.writer_ready == 0 && state.writer_active == 0);
    prc_writer_probe(&state, PRC_SLOT_OWN);
    CHECK(state.writer_ready == 1 && state.writer_active == 0);
    prc_writer_probe(NULL, PRC_SLOT_STOCK);

    state = base_state();
    CHECK(prc_writer_route_available(&state) == 1);
    state.writer_slot = PRC_SLOT_OWN;
    CHECK(prc_writer_route_available(&state) == 1);
    state.writer_slot = PRC_SLOT_FOREIGN;
    CHECK(prc_writer_route_available(&state) == 0);
    state.writer_slot = PRC_SLOT_STOCK;
    state.writer_ready = 0;
    CHECK(prc_writer_route_available(&state) == 0);
    CHECK(prc_writer_route_available(NULL) == 0);

    state = base_state();
    int need_swap = 0;
    CHECK(prc_writer_install(&state, &need_swap) == PRC_OK && need_swap == 1);
    CHECK(prc_writer_install_verify(&state, PRC_SLOT_OWN) == PRC_OK);
    CHECK(state.writer_slot == PRC_SLOT_OWN);
    CHECK(state.writer_ready == 1 && state.writer_active == 1);
    CHECK(prc_writer_install(&state, &need_swap) == PRC_OK && need_swap == 0);
    CHECK(prc_writer_install_verify(&state, PRC_SLOT_FOREIGN) ==
          PRC_ERR_INTEGRITY);
    CHECK(state.writer_ready == 0 && state.writer_active == 0);
    CHECK(prc_writer_install(&state, &need_swap) == PRC_ERR_CAPABILITY);
    CHECK(need_swap == 0 && state.writer_ready == 0 &&
          state.writer_active == 0);
    CHECK(prc_writer_install(NULL, &need_swap) == PRC_ERR_ARGUMENT);
    CHECK(prc_writer_install_verify(NULL, PRC_SLOT_OWN) == PRC_ERR_ARGUMENT);

    state = base_state();
    state.writer_slot = PRC_SLOT_OWN;
    state.writer_active = 1;
    int need_restore = 0;
    prc_writer_restore(&state, &need_restore);
    CHECK(need_restore == 1 && state.writer_slot == PRC_SLOT_STOCK);
    CHECK(state.writer_active == 0 && state.writer_ready == 1);
    prc_writer_restore(&state, &need_restore);
    CHECK(need_restore == 0 && state.writer_ready == 1);
    prc_writer_restore(NULL, &need_restore);

    prc_type_gate gate;
    memset(&gate, 0, sizeof(gate));
    gate.writer_active = 1;
    gate.grade = PRC_GRADE_LT;
    gate.range1 = 1u;
    gate.range2 = 3u;
    gate.x8 = 0x55u;
    gate.passed = 0x55u;
    CHECK(prc_type_gate_should_write(&gate) == 1);
    CHECK(!prc_type_gate_should_write(NULL));
    gate.writer_active = 0;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.writer_active = 1;
    gate.grade = PRC_GRADE_HQ;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.grade = 4u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.grade = PRC_GRADE_422;
    gate.mode = 1u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.mode = 0u;
    gate.range1 = 0u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.range1 = 4u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.range1 = 1u;
    gate.range2 = 0u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.range2 = 4u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.range2 = 3u;
    gate.value = 1u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.value = 0u;
    gate.x8 = 0x56u;
    CHECK(!prc_type_gate_should_write(&gate));
    gate.x8 = 0x55u;
    gate.out = 1u;
    CHECK(!prc_type_gate_should_write(&gate));

    CHECK(prc_template_gate_should_rewrite(1, PRC_GRADE_422, 1, 86u) == 1);
    CHECK(prc_template_gate_should_rewrite(0, PRC_GRADE_422, 1, 86u) == 0);
    CHECK(prc_template_gate_should_rewrite(1, PRC_GRADE_HQ, 1, 86u) == 0);
    CHECK(prc_template_gate_should_rewrite(1, 4u, 1, 86u) == 0);
    CHECK(prc_template_gate_should_rewrite(1, PRC_GRADE_422, 0, 86u) == 0);
    CHECK(prc_template_gate_should_rewrite(1, PRC_GRADE_422, 1, 85u) == 0);

    prc_nctg_gate nctg;
    memset(&nctg, 0, sizeof(nctg));
    nctg.writer_active = 1;
    nctg.grade = PRC_GRADE_HQ;
    nctg.stock_result = 1u;
    nctg.in_range = 1;
    nctg.request_type = PRC_FILE_TYPE_PRO_RES;
    CHECK(prc_nctg_gate_should_set_class(&nctg) == 1);
    CHECK(!prc_nctg_gate_should_set_class(NULL));
    nctg.writer_active = 0;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.writer_active = 1;
    nctg.grade = PRC_GRADE_422;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.grade = PRC_GRADE_HQ;
    nctg.stock_result = 2u;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.stock_result = 1u;
    nctg.in_range = 0;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.in_range = 1;
    nctg.guard = 1u;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.guard = 0u;
    nctg.request_type = 3u;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));
    nctg.request_type = PRC_FILE_TYPE_PRO_RES;
    nctg.current_class = 1u;
    CHECK(!prc_nctg_gate_should_set_class(&nctg));

    state = base_state();
    need_swap = 0;
    need_restore = 0;
    prc_apply_plan plan = prc_plan_apply(&state, PRC_GRADE_422);
    CHECK(plan.result == PRC_OK && plan.writer_install == 1);
    CHECK(prc_writer_install(&state, &need_swap) == PRC_OK && need_swap == 1);
    CHECK(prc_writer_install_verify(&state, PRC_SLOT_OWN) == PRC_OK);
    CHECK(prc_writer_route_available(&state) == 1);
    prc_state edited = state;
    edited.file_type = PRC_FILE_TYPE_PRO_RES;
    edited.tone = PRC_TONE_NLOG;
    edited.grade = PRC_GRADE_422;
    CHECK(prc_writer_active(&edited) == 1);
    CHECK(prc_row_bps_eligible(&edited, 1) == 1);
    plan = prc_plan_apply(&state, PRC_GRADE_HQ);
    CHECK(plan.result == PRC_OK && plan.writer_restore == 1);
    prc_writer_restore(&state, &need_restore);
    CHECK(need_restore == 1 && state.writer_slot == PRC_SLOT_STOCK);
    CHECK(state.writer_active == 0 && prc_writer_route_available(&state) == 1);
    CHECK(prc_writer_install(&state, &need_swap) == PRC_OK && need_swap == 1);
    CHECK(prc_writer_install_verify(&state, PRC_SLOT_OWN) == PRC_OK);
    CHECK(state.writer_active == 1);
}

static void test_row_bps(void)
{
    const uint64_t stock_220 = (uint64_t)PRC_RATE_DEN << 20;
    CHECK(prc_scale_row_bps(stock_220, PRC_GRADE_HQ) == stock_220);
    CHECK(prc_scale_row_bps(stock_220, PRC_GRADE_422) == UINT64_C(0x9300000));
    CHECK(prc_scale_row_bps(stock_220, PRC_GRADE_LT) == UINT64_C(0x6600000));
    CHECK(prc_scale_row_bps(stock_220, PRC_GRADE_PROXY) == UINT64_C(0x2d00000));
    CHECK(prc_scale_row_bps(UINT64_C(0x78000000), PRC_GRADE_422) ==
          UINT64_C(0x50300000));
    CHECK(prc_scale_row_bps(UINT64_C(0x64000000), PRC_GRADE_LT) ==
          UINT64_C(0x2e600000));
    CHECK(prc_scale_row_bps(UINT64_C(0x1d4c004380780), PRC_GRADE_PROXY) ==
          UINT64_C(0x5fe175400000));
    CHECK(prc_scale_row_bps(0u, PRC_GRADE_422) == 0u);
    CHECK(prc_scale_row_bps(stock_220, 4u) == stock_220);
    CHECK(prc_scale_row_bps(stock_220, 99u) == stock_220);

    prc_state state = active_state(PRC_GRADE_422);
    state.writer_slot = PRC_SLOT_OWN;
    state.writer_active = 1;
    CHECK(prc_row_bps_eligible(&state, 1) == 1);
    CHECK(prc_row_bps_eligible(&state, 0) == 0);
    CHECK(prc_row_bps_eligible(NULL, 1) == 0);
    state.master = 0;
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(PRC_GRADE_422);
    state.writer_active = 0;
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(PRC_GRADE_422);
    state.writer_slot = PRC_SLOT_FOREIGN;
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(PRC_GRADE_422);
    state.file_type = 2u;
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(PRC_GRADE_422);
    state.tone = 3u;
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(PRC_GRADE_HQ);
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
    state = active_state(4u);
    CHECK(prc_row_bps_eligible(&state, 1) == 0);
}

static void test_retire_and_menu(void)
{
    prc_state state = active_state(PRC_GRADE_422);
    CHECK(prc_retire_identity_matches(&state, 7u, 9u) == 1);
    CHECK(prc_retire_identity_matches(&state, 8u, 9u) == 0);
    CHECK(prc_retire_identity_matches(&state, 7u, 10u) == 0);
    CHECK(prc_retire_identity_matches(&state, 7u, 0u) == 1);
    state.token = 0u;
    CHECK(prc_retire_identity_matches(&state, 7u, 10u) == 1);
    state = active_state(PRC_GRADE_422);
    state.captured = 0;
    CHECK(prc_retire_identity_matches(&state, 7u, 9u) == 0);
    CHECK(prc_retire_identity_matches(NULL, 7u, 9u) == 0);

    prc_retire_queue queue;
    memset(&queue, 0, sizeof(queue));
    CHECK(prc_retire_enqueue(&queue, 1u, 1u) == 1);
    CHECK(prc_retire_enqueue(&queue, 7u, 9u) == 1);
    CHECK(prc_retire_enqueue(&queue, 8u, 9u) == 1);
    CHECK(prc_retire_enqueue(&queue, 7u, 4u) == 1);
    CHECK(prc_retire_enqueue(&queue, 9u, 9u) == 0);
    CHECK(!prc_retire_enqueue(NULL, 1u, 1u));
    state = active_state(PRC_GRADE_422);
    state.pending = 0;
    CHECK(prc_retire_process(&queue, &state) == 4);
    CHECK(state.pending == 1);
    CHECK(queue.slots[0].used == 0 && queue.slots[3].used == 0);
    CHECK(prc_retire_enqueue(&queue, 2u, 2u) == 1);
    state.pending = 0;
    CHECK(prc_retire_process(&queue, &state) == 1);
    CHECK(state.pending == 0);
    CHECK(prc_retire_enqueue(&queue, 42u, 99u) == 1);
    CHECK(prc_retire_process(&queue, NULL) == 0);
    CHECK(prc_retire_process(NULL, &state) == 0);
    CHECK(prc_retire_process(&queue, &state) == 1);
    CHECK(state.pending == 0);

    CHECK(prc_menu_select(0u, 1u, 1, 0) == PRC_MENU_SUBMIT);
    CHECK(prc_menu_select(0u, 0u, 1, 0) == PRC_MENU_REFRESH);
    CHECK(prc_menu_select(0u, 4u, 1, 0) == PRC_MENU_REFRESH);
    CHECK(prc_menu_select(0u, 4u, 0, 1) == PRC_MENU_REFRESH);
    CHECK(prc_menu_select(0u, 1u, 0, 0) == PRC_MENU_READONLY);
    CHECK(prc_menu_select(0u, 1u, 1, 1) == PRC_MENU_READONLY);
    CHECK(prc_menu_select(2u, 3u, 1, 0) == PRC_MENU_SUBMIT);

    CHECK(prc_config_restore_needed(2u, 0u, 1, 0) == 1);
    CHECK(prc_config_restore_needed(4u, 0u, 1, 0) == 0);
    CHECK(prc_config_restore_needed(0u, 0u, 1, 0) == 0);
    CHECK(prc_config_restore_needed(2u, 0u, 0, 0) == 0);
    CHECK(prc_config_restore_needed(2u, 0u, 1, 1) == 0);
}

static void test_wire_policy_config(void)
{
    prc_policy_config_t config;
    memset(&config, 0xa5, sizeof(config));
    CHECK(prc_policy_config(&config) == 1);
    CHECK(sizeof(config) == 284u);
    CHECK(prc_policy_config(NULL) == 0);
    CHECK(config.grade_count == PRC_GRADE_COUNT);
    CHECK(config.file_type_prores == PRC_FILE_TYPE_PRO_RES);
    CHECK(config.file_type_max == PRC_FILE_TYPE_MAX);
    CHECK(config.tone_max == PRC_TONE_MAX);
    CHECK(config.template_len == PRC_TEMPLATE_LEN);
    CHECK(config.name_len_off == PRC_TEMPLATE_NAME_LEN_OFF);
    CHECK(config.name_off == PRC_TEMPLATE_NAME_OFF);
    CHECK(config.name_capacity == PRC_TEMPLATE_NAME_BYTES);
    CHECK(config.fourcc_tail[PRC_GRADE_HQ] == 'h');
    CHECK(config.fourcc_tail[PRC_GRADE_422] == 'n');
    CHECK(config.fourcc_tail[PRC_GRADE_LT] == 's');
    CHECK(config.fourcc_tail[PRC_GRADE_PROXY] == 'o');
    CHECK(config.type_value[PRC_GRADE_HQ] == 0u);
    CHECK(config.type_value[PRC_GRADE_422] == 1u);
    CHECK(config.type_value[PRC_GRADE_LT] == 2u);
    CHECK(config.type_value[PRC_GRADE_PROXY] == 3u);
    CHECK(config.name_len[PRC_GRADE_HQ] == 19u);
    CHECK(config.name_len[PRC_GRADE_422] == 16u);
    CHECK(config.name_len[PRC_GRADE_LT] == 19u);
    CHECK(config.name_len[PRC_GRADE_PROXY] == 22u);
    CHECK(memcmp(config.names[PRC_GRADE_HQ], "Apple ProRes 422 HQ", 19u) == 0);
    CHECK(memcmp(config.names[PRC_GRADE_422], "Apple ProRes 422", 16u) == 0);
    CHECK(memcmp(config.names[PRC_GRADE_LT], "Apple ProRes 422 LT", 19u) == 0);
    CHECK(memcmp(config.names[PRC_GRADE_PROXY], "Apple ProRes 422 Proxy",
                 22u) == 0);
    for (uint32_t g = 0u; g < PRC_GRADE_COUNT; ++g)
        CHECK(config.names[g][23] == 0u);
    CHECK(config.fourcc_count == 4u);
    CHECK(config.fourcc_from[0] == 0x61706368u);
    CHECK(config.fourcc_from[1] == 0x6170636eu);
    CHECK(config.fourcc_from[2] == 0x61706373u);
    CHECK(config.fourcc_from[3] == 0x6170636fu);
    for (uint32_t i = 0u; i < 4u; ++i)
        CHECK(config.fourcc_to[i] == 0x61706368u);
    CHECK(config.rate_rows == PRC_RATE_ROWS);
    CHECK(config.rate_den == PRC_RATE_DEN);
    CHECK(config.rate_num[0] == 220u && config.rate_num[1] == 147u);
    CHECK(config.rate_num[2] == 102u && config.rate_num[3] == 45u);
    CHECK(config.rate_round == (1u << 19));
    CHECK(config.rate_unit == (1u << 20));
    CHECK(config.nctg_grade == PRC_GRADE_HQ);
    CHECK(config.nctg_file_type == PRC_FILE_TYPE_PRO_RES);
    CHECK(config.nctg_from_class == 0u && config.nctg_to_class == 1u);
    CHECK(config.type_min_grade == PRC_GRADE_422);
    CHECK(config.type_max_grade == PRC_GRADE_PROXY);
    CHECK(config.type_stock_value == 0u);
    CHECK(config.reserved[0] == 0u && config.reserved[1] == 0u &&
          config.reserved[2] == 0u);
}

int main(void)
{
    test_grades_and_row();
    test_apply_plan();
    test_capture_commit_verify();
    test_restore();
    test_writer_edits();
    test_writer_state_and_gates();
    test_row_bps();
    test_retire_and_menu();
    test_wire_policy_config();

    if (checks_failed != 0) {
        fprintf(stderr, "prores_ctrl policy: %d of %d checks failed\n",
                checks_failed, checks_run);
        return 1;
    }
    printf("prores_ctrl policy: %d checks passed\n", checks_run);
    return 0;
}
