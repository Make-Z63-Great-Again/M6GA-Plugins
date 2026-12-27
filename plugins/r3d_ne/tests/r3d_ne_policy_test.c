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

int main(void)
{
    r3d_ne_status_t status;
    r3d_ne_set_t set;
    uint8_t record[R3D_NE_CONFIG_BYTES];
    uint8_t bad[R3D_NE_CONFIG_BYTES];
    uint32_t out0 = 0x11111111u, out1 = 0x22222222u;
    uint32_t attempts;

    for (uint32_t mode = 0u; mode <= 6u; ++mode)
        check_true("stock file type can select R3D", r3d_ne_mode_usable(mode));
    check_true("legacy and unknown file types cannot select R3D",
               !r3d_ne_mode_usable(7u) && !r3d_ne_mode_usable(8u) &&
               !r3d_ne_mode_usable(UINT32_MAX));

    status = (r3d_ne_status_t){.enabled = 1u, .mode_id = 6u};
    check_true("no explicit selection", !r3d_ne_status_enabled(&status));
    status.state = R3D_NE_STATE_ARMED;
    check_true("recorder not ready", !r3d_ne_status_enabled(&status));
    status.flags = R3D_NE_FLAG_READY;
    check_true("enabled with native N-RAW confirmed", r3d_ne_status_enabled(&status));
    status.enabled = 0u;
    check_true("native N-RAW alone is not R3D", !r3d_ne_status_enabled(&status));
    status.enabled = 1u;
    status.mode_id = 7u;
    check_true("legacy selector readback is not R3D", !r3d_ne_status_enabled(&status));
    status.mode_id = 3u;
    check_true("MOV selector readback is not R3D", !r3d_ne_status_enabled(&status));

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
    set.flags = 1u;
    check_u32("unknown flags", r3d_ne_set_check(&set, 16u, 3u, 0, 1), R3D_NE_RESULT_ARGUMENT);
    set.flags = 0u;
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
    check_true("open retry capability with no binding",
               r3d_ne_open_should_retry(R3D_NE_RESULT_CAPABILITY, 0u) == 1 &&
               r3d_ne_open_should_retry(R3D_NE_RESULT_CAPABILITY, 1u) == 0 &&
               r3d_ne_open_should_retry(R3D_NE_RESULT_OK, 0u) == 0);

    check_u32("plan action clear ignores invalid mode",
              r3d_ne_plan_action(0, 9u, 0u, &set), R3D_NE_ACTION_CLEAR);
    check_true("plan action rejects invalid modes",
               r3d_ne_plan_action(1, 9u, 8u, &set) == R3D_NE_ACTION_INVALID_MODE &&
               r3d_ne_plan_action(1, 9u, UINT32_MAX, &set) == R3D_NE_ACTION_INVALID_MODE);
    memset(&set, 0xEE, sizeof(set));
    check_true("plan action fills SET payload",
               r3d_ne_plan_action(1, 9u, 6u, &set) == R3D_NE_ACTION_SET &&
               set.expected_revision == 9u && set.enabled == 1u &&
               set.mode_selector == 7u && set.flags == 0u);
    check_u32("plan action null set", r3d_ne_plan_action(1, 9u, 6u, NULL),
              R3D_NE_ACTION_NONE);
    /* Fresh STOCK body reports mode_id=6 (N-RAW selector); SET must still
     * carry the logical mode_selector=7 for the v1 service. */
    memset(&set, 0xEE, sizeof(set));
    check_true("plan action stock selector maps to logical R3D selector",
               r3d_ne_plan_action(1, 0u, 6u, &set) == R3D_NE_ACTION_SET &&
               set.expected_revision == 0u && set.enabled == 1u &&
               set.mode_selector == 7u && set.flags == 0u);

    check_true("option action refresh on >1 or same value",
               r3d_ne_option_action(2u, 0u, 7u) == R3D_NE_OPTION_REFRESH &&
               r3d_ne_option_action(0u, 0u, 7u) == R3D_NE_OPTION_REFRESH &&
               r3d_ne_option_action(1u, 1u, 7u) == R3D_NE_OPTION_REFRESH);
    check_u32("option action off works with invalid mode",
              r3d_ne_option_action(0u, 1u, 0u), R3D_NE_OPTION_APPLY);
    check_u32("option action on with valid mode",
              r3d_ne_option_action(1u, 0u, 3u), R3D_NE_OPTION_APPLY);
    check_true("option action on with invalid mode unavailable",
               r3d_ne_option_action(1u, 0u, 8u) == R3D_NE_OPTION_MODE_UNAVAILABLE &&
               r3d_ne_option_action(1u, 0u, UINT32_MAX) ==
                   R3D_NE_OPTION_MODE_UNAVAILABLE);

    check_true("restore action ignores missing/out-of-range/same value",
               r3d_ne_restore_action(0, 1u, 0u, 7u) == R3D_NE_RESTORE_IGNORE &&
               r3d_ne_restore_action(1, 2u, 0u, 7u) == R3D_NE_RESTORE_IGNORE &&
               r3d_ne_restore_action(1, 0u, 0u, 7u) == R3D_NE_RESTORE_IGNORE);
    check_u32("restore action applies saved on with valid mode",
              r3d_ne_restore_action(1, 1u, 0u, 6u), R3D_NE_RESTORE_APPLY);
    check_true("restore action saved on with invalid mode unavailable",
               r3d_ne_restore_action(1, 1u, 0u, 8u) ==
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
