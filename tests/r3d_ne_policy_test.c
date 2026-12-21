#include "r3d_ne_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int total;
static int failed;

static void check_true(const char *name, int ok)
{
    ++total;
    if (ok) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s\n", name);
}

static void check_u32(const char *name, uint32_t actual, uint32_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got 0x%08x, want 0x%08x\n", name, actual, expected);
}

static r3d_ne_observation_t obs(int stock, int target, int cave_zero, int cave_expected)
{
    r3d_ne_observation_t o = {stock, target, cave_zero, cave_expected};
    return o;
}

int main(void)
{
    r3d_ne_observation_t o;
    r3d_ne_status_t status;
    r3d_ne_set_t set;
    uint8_t tpl[0x56];
    uint8_t record[R3D_NE_CONFIG_BYTES];
    uint8_t bad[R3D_NE_CONFIG_BYTES];
    uint32_t out0 = 0x11111111u, out1 = 0x22222222u;
    uint32_t attempts;

    check_true("constants: file types and service ops",
               R3D_NE_FILE_TYPE_NRAW == 6u &&
               R3D_NE_FILE_TYPE_NEV == 7u &&
               R3D_NE_DCF_TYPE_STOCK_MAX == 12u &&
               R3D_NE_DCF_TYPE_R3D == 13u &&
               R3D_NE_SERVICE_STATUS == 0u &&
               R3D_NE_SERVICE_SET == 1u &&
               R3D_NE_SERVICE_CLEAR == 2u);
    check_true("constants: naming and descriptor metadata",
               R3D_NE_NAME_COUNT == 8u &&
               R3D_NE_DESC_ID == 5u &&
               R3D_NE_DESC_COUNT == 2u &&
               strcmp(R3D_NE_NAME_TEXT, "R3D NE") == 0 &&
               strcmp(R3D_NE_DCF_TEXT, "R3D") == 0);
    check_true("constants: binding and config metadata",
               strcmp(R3D_NE_BINDING, "camera.video.r3d_ne") == 0 &&
               R3D_NE_BINDING_VERSION == 1u &&
               strcmp(R3D_NE_CONFIG_PATH, "A:/DCIM/100NCZ63/b_r3d.cfg") == 0 &&
               R3D_NE_CONFIG_BYTES == 20u &&
               R3D_NE_CONFIG_MAGIC == UINT32_C(0x52334431));
    check_true("constants: retry and invalid-mode sentinels",
               R3D_NE_OPEN_RETRY_MS == 5000u &&
               R3D_NE_BUSY_RETRY_LIMIT == 16u &&
               R3D_NE_MODE_INVALID == UINT32_MAX);
    check_true("ABI: SET 16 bytes and STATUS 24 bytes",
               sizeof(r3d_ne_set_t) == 16u && sizeof(r3d_ne_status_t) == 24u);

    check_u32("tenc fmt 7", r3d_ne_tenc_action(7u), R3D_NE_TENC_R3D_RETURN_2);
    check_u32("tenc fmt 6", r3d_ne_tenc_action(6u), R3D_NE_TENC_NRAW_CONTINUE);
    check_u32("tenc other fmt", r3d_ne_tenc_action(5u), R3D_NE_TENC_STOCK_FALLBACK);
    check_u32("name selector fmt 7", r3d_ne_ne_name_selector(7u, 8u), 13u);
    check_u32("name selector other fmt", r3d_ne_ne_name_selector(6u, 8u), 8u);
    check_true("flag selector fmt 7 vs other",
               r3d_ne_ne_flag_selector(7u, 0u) == 1u &&
               r3d_ne_ne_flag_selector(5u, 0x17u) == 0x17u);
    check_u32("dcf type 13", r3d_ne_dcf_action(13u), R3D_NE_DCF_NAME_R3D);
    check_u32("dcf type >12 joins", r3d_ne_dcf_action(14u), R3D_NE_DCF_NAME_STOCK_JOIN);
    check_u32("dcf type 12 is none", r3d_ne_dcf_action(12u), R3D_NE_DCF_NAME_NONE);
    check_true("service route 3/0/other",
               r3d_ne_service_route(3u) == R3D_NE_SVC_THREE_PATH &&
               r3d_ne_service_route(0u) == R3D_NE_SVC_ZERO_PATH &&
               r3d_ne_service_route(1u) == R3D_NE_SVC_STOCK);
    check_true("container rewrite selector 5",
               r3d_ne_container_rewrite(5u, 0u) == 0x17u &&
               r3d_ne_container_rewrite(6u, 0x23u) == 0x23u);
    check_true("template selection mode 3",
               r3d_ne_select_nr3d_template(3u) == 1 &&
               r3d_ne_select_nr3d_template(2u) == 0);
    check_u32("fourcc NRAW", r3d_ne_fourcc_kind((const uint8_t *)"NRAW"),
              R3D_NE_FOURCC_NRAW);
    check_u32("fourcc NR3D", r3d_ne_fourcc_kind((const uint8_t *)"NR3D"),
              R3D_NE_FOURCC_NR3D);
    check_true("fourcc other and null",
               r3d_ne_fourcc_kind((const uint8_t *)"WARN") == R3D_NE_FOURCC_OTHER &&
               r3d_ne_fourcc_kind(NULL) == R3D_NE_FOURCC_OTHER);

    memset(tpl, 0xA5, sizeof(tpl));
    memcpy(tpl + 4u, "NRAW", 4u);
    check_true("template magic rewrite succeeds",
               r3d_ne_rewrite_template_magic(tpl, sizeof(tpl)) == 0 &&
               memcmp(tpl + 4u, "NR3D", 4u) == 0 &&
               tpl[0] == 0xA5 && tpl[8] == 0xA5 && tpl[sizeof(tpl) - 1u] == 0xA5);

    memset(tpl, 0xA5, sizeof(tpl));
    memcpy(tpl + 4u, "XXXX", 4u);
    check_true("template magic rejects non-NRAW unchanged",
               r3d_ne_rewrite_template_magic(tpl, sizeof(tpl)) == -1 &&
               memcmp(tpl + 4u, "XXXX", 4u) == 0 &&
               r3d_ne_rewrite_template_magic(NULL, sizeof(tpl)) == -1 &&
               r3d_ne_rewrite_template_magic(tpl, 7u) == -1);

    o = obs(1, 0, 1, 0);
    check_u32("classify stock", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_STOCK);
    o = obs(1, 0, 0, 1);
    check_u32("classify cave", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_CAVE);
    o = obs(0, 1, 0, 1);
    check_u32("classify armed", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_ARMED);
    o = obs(0, 1, 1, 0);
    check_u32("classify target with zero cave is foreign",
              (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_FOREIGN);
    o = obs(0, 0, 1, 0);
    check_u32("classify mixed sites is foreign",
              (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_FOREIGN);
    o = obs(1, 1, 0, 1);
    check_u32("classify contradictory site flags is foreign",
              (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_FOREIGN);
    check_u32("classify null is foreign", (uint32_t)r3d_ne_classify_state(NULL),
              (uint32_t)R3D_NE_STATE_FOREIGN);
    r3d_ne_observe_status(R3D_NE_STATE_STOCK, &o);
    check_u32("status stock observation", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_STOCK);
    r3d_ne_observe_status(R3D_NE_STATE_CAVE, &o);
    check_u32("status cave observation", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_CAVE);
    r3d_ne_observe_status(R3D_NE_STATE_ARMED, &o);
    check_u32("status armed observation", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_ARMED);
    r3d_ne_observe_status(R3D_NE_STATE_FOREIGN, &o);
    check_u32("status foreign observation", (uint32_t)r3d_ne_classify_state(&o),
              (uint32_t)R3D_NE_STATE_FOREIGN);

    o = obs(1, 0, 1, 0);
    check_u32("plan enable stock+zero", r3d_ne_apply_plan(&o, 1), R3D_NE_PLAN_ENABLE);
    o = obs(1, 0, 0, 1);
    check_u32("plan enable stock+expected cave refused",
              r3d_ne_apply_plan(&o, 1), R3D_NE_PLAN_REFUSE);
    o = obs(0, 1, 0, 1);
    check_u32("plan enable already armed refused",
              r3d_ne_apply_plan(&o, 1), R3D_NE_PLAN_REFUSE);
    o = obs(1, 0, 1, 0);
    check_u32("plan disable stock+zero noop", r3d_ne_apply_plan(&o, 0),
              R3D_NE_PLAN_NOOP);
    o = obs(0, 1, 0, 1);
    check_u32("plan disable armed", r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_DISABLE);
    o = obs(1, 0, 0, 1);
    check_u32("plan disable known cave image",
              r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_DISABLE);
    o = obs(0, 1, 1, 0);
    check_u32("plan disable target+zero cave",
              r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_DISABLE);
    o = obs(1, 0, 0, 0);
    check_u32("plan disable unknown cave refused",
              r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_REFUSE);
    o = obs(0, 1, 0, 0);
    check_u32("plan disable target+unknown cave refused",
              r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_REFUSE);
    o = obs(0, 0, 0, 1);
    check_u32("plan disable mixed sites refused",
              r3d_ne_apply_plan(&o, 0), R3D_NE_PLAN_REFUSE);
    check_true("plan null observation refused",
               r3d_ne_apply_plan(NULL, 1) == R3D_NE_PLAN_REFUSE &&
               r3d_ne_apply_plan(NULL, 0) == R3D_NE_PLAN_REFUSE);

    check_true("mode usable 7/1 and invalid 0/MAX",
               r3d_ne_mode_usable(7u) && r3d_ne_mode_usable(1u) &&
               !r3d_ne_mode_usable(0u) && !r3d_ne_mode_usable(UINT32_MAX));

    r3d_ne_fill_status(&status, 4u, R3D_NE_STATE_STOCK, R3D_NE_FILE_TYPE_NRAW, 0u);
    check_true("status stock nraw",
               status.revision == 4u && status.state == 1u &&
               status.enabled == 0u && status.mode_id == 6u &&
               status.last_result == 0u && status.flags == 1u);
    r3d_ne_fill_status(&status, 5u, R3D_NE_STATE_ARMED, R3D_NE_FILE_TYPE_NEV, 0u);
    check_true("status armed nev",
               status.revision == 5u && status.state == 1u &&
               status.enabled == 1u && status.mode_id == 7u && status.flags == 0u);
    r3d_ne_fill_status(&status, 5u, R3D_NE_STATE_FOREIGN, R3D_NE_FILE_TYPE_NEV, 8u);
    check_true("status foreign keeps enabled/mode, clears state/flags",
               status.state == 0u && status.enabled == 1u &&
               status.mode_id == 7u && status.last_result == 8u && status.flags == 0u);
    r3d_ne_fill_status(&status, 6u, R3D_NE_STATE_CAVE, R3D_NE_FILE_TYPE_NEV, 0u);
    check_true("status cave forces stock flag 0",
               status.state == 1u && status.enabled == 1u &&
               status.mode_id == 7u && status.flags == 0u);

    r3d_ne_fill_clear_status(&status, 7u, R3D_NE_STATE_STOCK, 1, 6u, 0u);
    check_true("clear status armed mode",
               status.revision == 7u && status.state == 1u &&
               status.enabled == 0u && status.mode_id == 7u && status.flags == 1u);
    r3d_ne_fill_clear_status(&status, 7u, R3D_NE_STATE_STOCK, 0, 6u, 0u);
    check_true("clear status restored type",
               status.enabled == 0u && status.mode_id == 6u);
    r3d_ne_fill_clear_status(&status, 7u, R3D_NE_STATE_FOREIGN, 0, 6u, 8u);
    check_true("clear status foreign",
               status.state == 0u && status.enabled == 0u &&
               status.mode_id == 6u && status.last_result == 8u &&
               status.flags == 0u);

    check_true("clear result state/fail/ok",
               r3d_ne_clear_result(1, 0) == R3D_NE_RESULT_BUSY &&
               r3d_ne_clear_result(1, 1) == R3D_NE_RESULT_BUSY &&
               r3d_ne_clear_result(0, 1) == R3D_NE_RESULT_IO &&
               r3d_ne_clear_result(0, 0) == R3D_NE_RESULT_OK);

    set.expected_revision = 3u;
    set.enabled = 1u;
    set.mode_selector = 7u;
    set.flags = 0u;
    check_u32("set check valid", r3d_ne_set_check(&set, 16u, 3u, 0, 1),
              R3D_NE_RESULT_OK);
    check_true("set check null or short is argument",
               r3d_ne_set_check(NULL, 16u, 3u, 0, 1) == R3D_NE_RESULT_ARGUMENT &&
               r3d_ne_set_check(&set, 15u, 3u, 0, 1) == R3D_NE_RESULT_ARGUMENT);
    check_true("set check stale revision/disabled/wrong mode",
               r3d_ne_set_check(&set, 16u, 4u, 0, 1) == R3D_NE_RESULT_STALE);
    set.enabled = 0u;
    check_u32("set check disabled is stale",
              r3d_ne_set_check(&set, 16u, 3u, 0, 1), R3D_NE_RESULT_STALE);
    set.enabled = 1u;
    set.mode_selector = 6u;
    check_u32("set check wrong mode is stale",
              r3d_ne_set_check(&set, 16u, 3u, 0, 1), R3D_NE_RESULT_STALE);
    set.mode_selector = 7u;
    check_u32("set check busy", r3d_ne_set_check(&set, 16u, 3u, 1, 1),
              R3D_NE_RESULT_BUSY);
    check_u32("set check capability", r3d_ne_set_check(&set, 16u, 3u, 0, 0),
              R3D_NE_RESULT_CAPABILITY);
    check_u32("set check stale before busy",
              r3d_ne_set_check(&set, 16u, 4u, 1, 0), R3D_NE_RESULT_STALE);
    check_u32("set check busy before capability",
              r3d_ne_set_check(&set, 16u, 3u, 1, 0), R3D_NE_RESULT_BUSY);
    check_true("set verify",
               r3d_ne_set_verify(1, 7u, 7u) == R3D_NE_RESULT_OK &&
               r3d_ne_set_verify(1, 6u, 7u) == R3D_NE_RESULT_IO &&
               r3d_ne_set_verify(0, 7u, 7u) == R3D_NE_RESULT_IO);
    check_true("open retry capability with no binding",
               r3d_ne_open_should_retry(R3D_NE_RESULT_CAPABILITY, 0u) == 1 &&
               r3d_ne_open_should_retry(R3D_NE_RESULT_CAPABILITY, 1u) == 0 &&
               r3d_ne_open_should_retry(R3D_NE_RESULT_OK, 0u) == 0);

    check_u32("plan action clear ignores invalid mode",
              r3d_ne_plan_action(0, 9u, 0u, &set), R3D_NE_ACTION_CLEAR);
    check_true("plan action rejects invalid modes",
               r3d_ne_plan_action(1, 9u, 0u, &set) == R3D_NE_ACTION_INVALID_MODE &&
               r3d_ne_plan_action(1, 9u, UINT32_MAX, &set) == R3D_NE_ACTION_INVALID_MODE);
    memset(&set, 0xEE, sizeof(set));
    check_true("plan action fills SET payload",
               r3d_ne_plan_action(1, 9u, 7u, &set) == R3D_NE_ACTION_SET &&
               set.expected_revision == 9u && set.enabled == 1u &&
               set.mode_selector == 7u && set.flags == 0u);
    check_u32("plan action null set", r3d_ne_plan_action(1, 9u, 7u, NULL),
              R3D_NE_ACTION_NONE);

    check_true("option action refresh on >1 or same value",
               r3d_ne_option_action(2u, 0u, 7u) == R3D_NE_OPTION_REFRESH &&
               r3d_ne_option_action(0u, 0u, 7u) == R3D_NE_OPTION_REFRESH &&
               r3d_ne_option_action(1u, 1u, 7u) == R3D_NE_OPTION_REFRESH);
    check_u32("option action off works with invalid mode",
              r3d_ne_option_action(0u, 1u, 0u), R3D_NE_OPTION_APPLY);
    check_u32("option action on with valid mode",
              r3d_ne_option_action(1u, 0u, 7u), R3D_NE_OPTION_APPLY);
    check_true("option action on with invalid mode unavailable",
               r3d_ne_option_action(1u, 0u, 0u) == R3D_NE_OPTION_MODE_UNAVAILABLE &&
               r3d_ne_option_action(1u, 0u, UINT32_MAX) ==
                   R3D_NE_OPTION_MODE_UNAVAILABLE);

    check_true("restore action ignores missing/out-of-range/same value",
               r3d_ne_restore_action(0, 1u, 0u, 7u) == R3D_NE_RESTORE_IGNORE &&
               r3d_ne_restore_action(1, 2u, 0u, 7u) == R3D_NE_RESTORE_IGNORE &&
               r3d_ne_restore_action(1, 0u, 0u, 7u) == R3D_NE_RESTORE_IGNORE);
    check_u32("restore action applies saved on with valid mode",
              r3d_ne_restore_action(1, 1u, 0u, 7u), R3D_NE_RESTORE_APPLY);
    check_true("restore action saved on with invalid mode unavailable",
               r3d_ne_restore_action(1, 1u, 0u, 0u) ==
                   R3D_NE_RESTORE_MODE_UNAVAILABLE &&
               r3d_ne_restore_action(1, 1u, 0u, UINT32_MAX) ==
                   R3D_NE_RESTORE_MODE_UNAVAILABLE);
    check_u32("restore action saved off with invalid mode still applies",
              r3d_ne_restore_action(1, 0u, 1u, 0u), R3D_NE_RESTORE_APPLY);

    attempts = 0u;
    for (int i = 0; i < 16; ++i) {
        if (!r3d_ne_retry_busy(&attempts)) break;
    }
    check_true("busy retry allows exactly 16 retries",
               attempts == 16u && r3d_ne_retry_busy(&attempts) == 0 &&
               attempts == 16u && r3d_ne_retry_busy(NULL) == 0);
    check_true("apply verified normalizes observed truthiness",
               r3d_ne_apply_verified(1u, 1u) == 1 &&
               r3d_ne_apply_verified(7u, 1u) == 1 &&
               r3d_ne_apply_verified(0u, 0u) == 1 &&
               r3d_ne_apply_verified(1u, 0u) == 0 &&
               r3d_ne_apply_verified(0u, 1u) == 0 &&
               r3d_ne_apply_verified(1u, 2u) == 0);

    r3d_ne_config_encode(1u, 0u, record);
    check_true("config encode known bytes and checksum",
               record[0] == 0x31 && record[1] == 0x44 &&
               record[2] == 0x33 && record[3] == 0x52 &&
               record[4] == 0x01 && record[5] == 0 && record[6] == 0 && record[7] == 0 &&
               record[8] == 0x01 && record[9] == 0 && record[10] == 0 && record[11] == 0 &&
               record[12] == 0 && record[13] == 0 && record[14] == 0 && record[15] == 0 &&
               record[16] == 0x0d && record[17] == 0x1e &&
               record[18] == 0xf0 && record[19] == 0xf7);
    check_true("config decode valid",
               r3d_ne_config_decode(record, &out0, &out1) == 1 &&
               out0 == 1u && out1 == 0u);

    memcpy(bad, record, sizeof(bad));
    bad[0] ^= 1u;
    out0 = 0x11111111u; out1 = 0x22222222u;
    check_true("config decode rejects bad magic",
               r3d_ne_config_decode(bad, &out0, &out1) == 0 &&
               out0 == 0x11111111u && out1 == 0x22222222u);
    memcpy(bad, record, sizeof(bad));
    bad[4] = 2u;
    check_true("config decode rejects bad version",
               r3d_ne_config_decode(bad, &out0, &out1) == 0 &&
               out0 == 0x11111111u && out1 == 0x22222222u);
    memcpy(bad, record, sizeof(bad));
    bad[16] ^= 1u;
    check_true("config decode rejects bad checksum",
               r3d_ne_config_decode(bad, &out0, &out1) == 0 &&
               out0 == 0x11111111u && out1 == 0x22222222u);
    r3d_ne_config_encode(0u, 7u, record);
    check_true("config roundtrip off",
               r3d_ne_config_decode(record, &out0, &out1) == 1 &&
               out0 == 0u && out1 == 7u);

    printf("SUMMARY %d/%d passed\n", total - failed, total);
    return failed == 0 ? 0 : 1;
}
