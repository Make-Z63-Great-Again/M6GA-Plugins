#include "nraw_tier_policy.h"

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

static void check_u64(const char *name, uint64_t actual, uint64_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got %llu, want %llu\n", name,
           (unsigned long long)actual, (unsigned long long)expected);
}

static void check_str(const char *name, const char *actual, const char *expected)
{
    ++total;
    if (actual && expected && strcmp(actual, expected) == 0) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s\n", name);
}

static nraw_tier_budget_input_t budget_input(void)
{
    nraw_tier_budget_input_t in;
    memset(&in, 0, sizeof(in));
    in.master_on = 1;
    in.feature_allowed = 1;
    in.lease_bound = 1;
    in.lease_tier = NRAW_TIER_FINE;
    return in;
}

static nraw_tier_request_t primary_request(uint32_t dims, uint32_t index)
{
    nraw_tier_request_t request;
    memset(&request, 0, sizeof(request));
    request.type = NRAW_TIER_TYPE_NRAW;
    request.index = index;
    request.primary_dims = dims;
    request.has_primary = 1;
    return request;
}

static nraw_tier_row_input_t row_input(uint32_t row_index, uint32_t dims,
                                       uint64_t high_bps, uint64_t norm_bps)
{
    nraw_tier_row_input_t in;
    memset(&in, 0, sizeof(in));
    in.row_index = row_index;
    in.stock_bps = 1518000000u;
    in.row_dims = dims;
    in.high_bps = high_bps;
    in.norm_bps = norm_bps;
    in.file_type = NRAW_TIER_MOVIE_FILE_TYPE;
    in.file_type_ok = 1;
    in.master_on = 1;
    in.feature_allowed = 1;
    in.lease_bound = 1;
    in.lease_tier = NRAW_TIER_FINE;
    return in;
}

static void put_le32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & 0xffu);
    out[1] = (uint8_t)((value >> 8) & 0xffu);
    out[2] = (uint8_t)((value >> 16) & 0xffu);
    out[3] = (uint8_t)((value >> 24) & 0xffu);
}

int main(void)
{
    const uint32_t open6k = 6060u | (4040u << 16);
    const uint32_t uhd = 3840u | (2160u << 16);
    int capped = 0;

    check_str("constants: binding", NRAW_TIER_BINDING, "camera.video.codec_nraw");
    check_true("constants: version, ops and phases",
               NRAW_TIER_BINDING_VERSION == 2u &&
               NRAW_TIER_OP_STATUS == 0u && NRAW_TIER_OP_SET == 1u &&
               NRAW_TIER_OP_CLEAR == 2u &&
               NRAW_TIER_PHASE_IDLE == 0u &&
               NRAW_TIER_PHASE_ACTIVE == 1u);
    check_true("constants: tiers and sentinel",
               NRAW_TIER_BASIC == 0u && NRAW_TIER_FINE == 1u &&
               NRAW_TIER_NORMAL == 2u && NRAW_TIER_HIGH == 3u &&
               NRAW_TIER_TIER_COUNT == 4u &&
               NRAW_TIER_NONE == UINT32_MAX);
    check_true("constants: open-gate geometry and usable bytes",
               NRAW_TIER_TYPE_NRAW == 10u && NRAW_TIER_INDEX_MAX == 8u &&
               NRAW_TIER_OPEN_USABLE == UINT32_C(6753792) &&
               NRAW_TIER_6K_WIDTH == 6060u && NRAW_TIER_6K_ROWS == 4040u);
    check_true("constants: row policy",
               NRAW_TIER_ROW_COUNT == 46u && NRAW_TIER_ROW_PAIR == 23u &&
               NRAW_TIER_MOVIE_FILE_TYPE == 6u);
    check_str("constants: config path", NRAW_TIER_CONFIG_PATH,
              "A:/DCIM/100NCZ63/b_nraw.cfg");
    check_true("constants: config record and retry limit",
               NRAW_TIER_CONFIG_MAGIC == UINT32_C(0x4e523236) &&
               NRAW_TIER_CONFIG_BYTES == 20u &&
               NRAW_TIER_BUSY_RETRY_LIMIT == 16u);
    check_true("constants: status payload sizes",
               NRAW_TIER_CODEC_STATUS_BYTES == 72u &&
               NRAW_TIER_WINDOW_STATUS_BYTES == 28u);

    check_u32("factor10 index 0", nraw_tier_factor10(0u), 10u);
    check_u32("factor10 index 1", nraw_tier_factor10(1u), 20u);
    check_u32("factor10 index 2", nraw_tier_factor10(2u), 30u);
    check_u32("factor10 index 3", nraw_tier_factor10(3u), 40u);
    check_u32("factor10 index 4", nraw_tier_factor10(4u), 50u);
    check_u32("factor10 index 5", nraw_tier_factor10(5u), 60u);
    check_u32("factor10 index 6", nraw_tier_factor10(6u), 70u);
    check_u32("factor10 index 7", nraw_tier_factor10(7u), 15u);
    check_u32("factor10 index 8", nraw_tier_factor10(8u), 25u);
    check_u32("factor10 invalid index", nraw_tier_factor10(9u), 0u);

    check_u32("bytes: 6K index 8", nraw_tier_bytes(8u, open6k),
              UINT32_C(7650816));
    check_u32("bytes: 6K index 2", nraw_tier_bytes(2u, open6k),
              UINT32_C(9181184));
    check_u32("bytes: 6K index 1", nraw_tier_bytes(1u, open6k),
              UINT32_C(6120960));
    check_u32("bytes: 6K index 0", nraw_tier_bytes(0u, open6k),
              UINT32_C(3060736));
    check_u32("bytes: 6K index 7", nraw_tier_bytes(7u, open6k),
              UINT32_C(4590592));
    check_u32("bytes: 4K index 2", nraw_tier_bytes(2u, uhd),
              UINT32_C(3110400));
    check_u32("bytes: 4K index 7 rounds to 512",
              nraw_tier_bytes(7u, uhd), UINT32_C(1555456));
    check_u32("bytes: invalid index", nraw_tier_bytes(9u, open6k), 0u);
    check_u32("bytes: zero dims", nraw_tier_bytes(8u, 0u), 0u);

    check_true("open6k: 6060x4040", nraw_tier_is_open_6k(open6k) == 1);
    check_true("open6k: width 4000 accepted",
               nraw_tier_is_open_6k(4000u | (4040u << 16)) == 1);
    check_true("open6k: width 6064 accepted",
               nraw_tier_is_open_6k(6064u | (4040u << 16)) == 1);
    check_true("open6k: width 3999 rejected",
               nraw_tier_is_open_6k(3999u | (4040u << 16)) == 0);
    check_true("open6k: width 6065 rejected",
               nraw_tier_is_open_6k(6065u | (4040u << 16)) == 0);
    check_true("open6k: wrong row count",
               nraw_tier_is_open_6k(6060u | (4039u << 16)) == 0);
    check_true("open6k: 4K rejected", nraw_tier_is_open_6k(uhd) == 0);

    check_u32("open-gate cap: 6K index 8 to 1",
              nraw_tier_cap_open_6k(8u, open6k), 1u);
    check_u32("open-gate cap: 6K index 1 unchanged",
              nraw_tier_cap_open_6k(1u, open6k), 1u);
    check_u32("open-gate cap: 6K index 0 unchanged",
              nraw_tier_cap_open_6k(0u, open6k), 0u);
    check_u32("open-gate cap: 4K index 8 unchanged",
              nraw_tier_cap_open_6k(8u, uhd), 8u);
    check_u32("open-gate cap: invalid index unchanged",
              nraw_tier_cap_open_6k(9u, open6k), 9u);

    check_u32("lease plan: Fine maps 2 to 1",
              nraw_tier_plan(10u, open6k, 2u, NRAW_TIER_FINE, &capped), 1u);
    check_true("lease plan: Fine mapping not capped", capped == 0);
    check_u32("lease plan: High maps 2 to 8 then caps to 1 on 6K",
              nraw_tier_plan(10u, open6k, 2u, NRAW_TIER_HIGH, &capped), 1u);
    check_true("lease plan: High 6K capped flag", capped == 1);
    check_u32("lease plan: Basic maps 7 to 0",
              nraw_tier_plan(10u, open6k, 7u, NRAW_TIER_BASIC, &capped), 0u);
    check_true("lease plan: Basic mapping not capped", capped == 0);
    check_u32("lease plan: Fine caps input 8 on 6K",
              nraw_tier_plan(10u, open6k, 8u, NRAW_TIER_FINE, &capped), 1u);
    check_true("lease plan: Fine input 8 capped flag", capped == 1);
    check_u32("lease plan: High keeps 2 on 4K",
              nraw_tier_plan(10u, uhd, 2u, NRAW_TIER_HIGH, &capped), 2u);
    check_true("lease plan: 4K not capped", capped == 0);
    check_u32("lease plan: High keeps 8 on 4K",
              nraw_tier_plan(10u, uhd, 8u, NRAW_TIER_HIGH, &capped), 8u);
    check_true("lease plan: 4K index 8 not capped", capped == 0);
    check_u32("lease plan: non-NRAW type passes through",
              nraw_tier_plan(3u, open6k, 8u, NRAW_TIER_HIGH, &capped), 8u);
    check_true("lease plan: non-NRAW not capped", capped == 0);
    check_u32("lease plan: NONE tier passes through",
              nraw_tier_plan(10u, open6k, 8u, NRAW_TIER_NONE, &capped), 8u);
    check_true("lease plan: NONE not capped", capped == 0);
    check_u32("lease plan: invalid tier passes through",
              nraw_tier_plan(10u, open6k, 2u, 4u, &capped), 2u);
    check_true("lease plan: invalid tier not capped", capped == 0);
    check_u32("lease plan: null capped output",
              nraw_tier_plan(10u, open6k, 2u, NRAW_TIER_FINE, 0), 1u);

    check_u32("menu plan: High 4K to 2",
              nraw_tier_menu_plan(10u, uhd, NRAW_TIER_HIGH, &capped), 2u);
    check_true("menu plan: High 4K not capped", capped == 0);
    check_u32("menu plan: Fine 4K to 1",
              nraw_tier_menu_plan(10u, uhd, NRAW_TIER_FINE, &capped), 1u);
    check_u32("menu plan: Normal 4K to 7",
              nraw_tier_menu_plan(10u, uhd, NRAW_TIER_NORMAL, &capped), 7u);
    check_u32("menu plan: Basic 4K to 0",
              nraw_tier_menu_plan(10u, uhd, NRAW_TIER_BASIC, &capped), 0u);
    check_u32("menu plan: High 6K caps to 1",
              nraw_tier_menu_plan(10u, open6k, NRAW_TIER_HIGH, &capped), 1u);
    check_true("menu plan: High 6K capped flag", capped == 1);
    check_u32("menu plan: Fine 6K to 1",
              nraw_tier_menu_plan(10u, open6k, NRAW_TIER_FINE, &capped), 1u);
    check_true("menu plan: Fine 6K not capped", capped == 0);
    check_u32("menu plan: non-NRAW returns NONE",
              nraw_tier_menu_plan(3u, uhd, NRAW_TIER_FINE, &capped),
              NRAW_TIER_NONE);
    check_u32("menu plan: zero dims returns NONE",
              nraw_tier_menu_plan(10u, 0u, NRAW_TIER_FINE, &capped),
              NRAW_TIER_NONE);
    check_u32("menu plan: invalid tier returns NONE",
              nraw_tier_menu_plan(10u, uhd, 4u, &capped), NRAW_TIER_NONE);

    {
        nraw_tier_budget_input_t in;
        nraw_tier_request_t request;
        nraw_tier_budget_decision_t out;

        in = budget_input();
        in.master_on = 0;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: master off passes through",
                   out.index == 8u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0 &&
                   out.capped == 0 && out.bytes == 0u);

        in = budget_input();
        in.open_gate = 1;
        request = primary_request(open6k, 8u);
        request.type = 3u;
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: non-NRAW type passes through",
                   out.index == 8u && out.pass_through == 1 &&
                   out.update_status == 0);

        in = budget_input();
        in.feature_allowed = 0;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: feature off without open gate passes through",
                   out.index == 8u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0);

        in = budget_input();
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: Fine 6K index 8 caps to 1",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 1 && out.bytes == UINT32_C(6120960));

        in = budget_input();
        request = primary_request(uhd, 3u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: Fine 4K index 3 passes through but records",
                   out.index == 3u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(4147200));

        in = budget_input();
        request = primary_request(uhd, 2u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: Fine 4K index 2 lowers to 1",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(2073600));

        in = budget_input();
        in.lease_tier = NRAW_TIER_BASIC;
        request = primary_request(uhd, 7u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: Basic 4K index 7 lowers to 0",
                   out.index == 0u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(1036800));

        in = budget_input();
        in.feature_allowed = 0;
        in.lease_bound = 0;
        in.open_gate = 1;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: open gate alone caps 6K index 8",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 1 && out.bytes == UINT32_C(6120960));

        in = budget_input();
        in.feature_allowed = 0;
        in.lease_bound = 0;
        in.open_gate = 1;
        request = primary_request(uhd, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: open gate leaves 4K index 8 alone",
                   out.index == 8u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0 &&
                   out.capped == 0 && out.bytes == 0u);

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_NORMAL;
        in.lease_bound = 0;
        request = primary_request(uhd, 2u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: menu Normal 4K selects index 7",
                   out.index == 7u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(1555456));

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_HIGH;
        in.open_gate = 1;
        request = primary_request(open6k, 2u);
        request.has_primary = 0;
        request.has_secondary = 0;
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: menu without buffers passes through",
                   out.index == 2u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0);

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_FINE;
        in.lease_bound = 0;
        request = primary_request(open6k, 2u);
        request.has_primary = 0;
        request.has_secondary = 1;
        request.secondary_dims = uhd;
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: secondary buffer dims used when primary absent",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(2073600));

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_HIGH;
        in.lease_bound = 0;
        request = primary_request(uhd, 2u);
        request.has_secondary = 1;
        request.secondary_dims = open6k;
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: primary dims take precedence over secondary",
                   out.index == 2u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(3110400));

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = 4u;
        in.open_gate = 1;
        in.lease_bound = 0;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: invalid menu tier passes through before open-gate cap",
                   out.index == 8u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0 &&
                   out.capped == 0);

        in = budget_input();
        in.lease_tier = NRAW_TIER_NONE;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: bound NONE tier passes through",
                   out.index == 8u && out.pass_through == 1 &&
                   out.update_status == 0);

        in = budget_input();
        in.lease_tier = 9u;
        request = primary_request(uhd, 2u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: out-of-range lease tier passes through but records",
                   out.index == 2u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(3110400));

        in = budget_input();
        in.lease_tier = NRAW_TIER_HIGH;
        request = primary_request(open6k, 2u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: lease High 6K index 2 caps to 1",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 1 && out.bytes == UINT32_C(6120960));

        in = budget_input();
        in.feature_allowed = 0;
        in.lease_bound = 0;
        in.open_gate = 1;
        request = primary_request(open6k, 1u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: open gate leaves 6K index 1 untouched",
                   out.index == 1u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0 &&
                   out.capped == 0 && out.bytes == 0u);

        in = budget_input();
        request = primary_request(open6k, NRAW_TIER_NONE);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: NONE index passes through without status update",
                   out.index == NRAW_TIER_NONE && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 0);

        in = budget_input();
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_BASIC;
        in.lease_bound = 0;
        request = primary_request(uhd, 7u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: menu Basic 4K selects index 0",
                   out.index == 0u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(1036800));

        in = budget_input();
        in.lease_tier = NRAW_TIER_HIGH;
        request = primary_request(uhd, 2u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: lease High 4K keeps index 2 and records",
                   out.index == 2u && out.pass_through == 1 &&
                   out.copy_request == 0 && out.update_status == 1 &&
                   out.capped == 0 && out.bytes == UINT32_C(3110400));

        in = budget_input();
        in.feature_allowed = 0;
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_FINE;
        in.lease_bound = 0;
        in.open_gate = 1;
        request = primary_request(open6k, 8u);
        nraw_tier_budget_plan(&in, &request, &out);
        check_true("budget: open gate still caps with menu selected but feature off",
                   out.index == 1u && out.pass_through == 0 &&
                   out.copy_request == 1 && out.update_status == 1 &&
                   out.capped == 1 && out.bytes == UINT32_C(6120960));

        memset(&out, 0x7f, sizeof(out));
        nraw_tier_budget_plan(0, 0, &out);
        check_true("budget: null inputs clear output",
                   out.index == 0u && out.pass_through == 0 &&
                   out.copy_request == 0 && out.update_status == 0 &&
                   out.capped == 0 && out.bytes == 0u);
        nraw_tier_budget_plan(&in, &request, 0);
    }

    {
        uint32_t high_row = 99u;
        uint32_t norm_row = 99u;
        check_true("row pair: row 0 maps to 0 and 23",
                   nraw_tier_row_pair_rows(0u, &high_row, &norm_row) == 1 &&
                   high_row == 0u && norm_row == 23u);
        check_true("row pair: row 22 maps to 22 and 45",
                   nraw_tier_row_pair_rows(22u, &high_row, &norm_row) == 1 &&
                   high_row == 22u && norm_row == 45u);
        check_true("row pair: row 23 maps to 0 and 23",
                   nraw_tier_row_pair_rows(23u, &high_row, &norm_row) == 1 &&
                   high_row == 0u && norm_row == 23u);
        check_true("row pair: row 27 maps to 4 and 27",
                   nraw_tier_row_pair_rows(27u, &high_row, &norm_row) == 1 &&
                   high_row == 4u && norm_row == 27u);
        check_true("row pair: row 45 maps to 22 and 45",
                   nraw_tier_row_pair_rows(45u, &high_row, &norm_row) == 1 &&
                   high_row == 22u && norm_row == 45u);
        high_row = 77u;
        norm_row = 88u;
        check_true("row pair: row 46 rejected without writes",
                   nraw_tier_row_pair_rows(46u, &high_row, &norm_row) == 0 &&
                   high_row == 77u && norm_row == 88u);
        check_true("row pair: null outputs allowed",
                   nraw_tier_row_pair_rows(5u, 0, 0) == 1);
    }

    check_u64("scale row: factor 30 returns stock High",
              nraw_tier_scale_row_bps(UINT64_C(1518000000),
                                      UINT64_C(1518000000),
                                      UINT64_C(778000000), 30u),
              UINT64_C(1518000000));
    check_u64("scale row: factor 20 from stock High",
              nraw_tier_scale_row_bps(UINT64_C(1518000000),
                                      UINT64_C(1518000000),
                                      UINT64_C(778000000), 20u),
              UINT64_C(1024666666));
    check_u64("scale row: factor 15 returns stock Normal",
              nraw_tier_scale_row_bps(UINT64_C(1518000000),
                                      UINT64_C(1518000000),
                                      UINT64_C(778000000), 15u),
              UINT64_C(778000000));
    check_u64("scale row: factor 10",
              nraw_tier_scale_row_bps(UINT64_C(1518000000),
                                      UINT64_C(1518000000),
                                      UINT64_C(778000000), 10u),
              UINT64_C(531333334));
    check_u64("scale row: factor 25",
              nraw_tier_scale_row_bps(UINT64_C(1518000000),
                                      UINT64_C(1518000000),
                                      UINT64_C(778000000), 25u),
              UINT64_C(1271333333));
    check_u64("scale row: factor 20 small pair",
              nraw_tier_scale_row_bps(UINT64_C(9000000),
                                      UINT64_C(9000000),
                                      UINT64_C(5000000), 20u),
              UINT64_C(6333333));
    check_u64("scale row: stock 0 fallback",
              nraw_tier_scale_row_bps(0u, 100u, 50u, 20u), 0u);
    check_u64("scale row: high 0 fallback",
              nraw_tier_scale_row_bps(123u, 0u, 50u, 20u), 123u);
    check_u64("scale row: norm 0 fallback",
              nraw_tier_scale_row_bps(123u, 100u, 0u, 20u), 123u);
    check_u64("scale row: high <= norm fallback",
              nraw_tier_scale_row_bps(123u, 50u, 50u, 20u), 123u);
    check_u64("scale row: factor 0 fallback",
              nraw_tier_scale_row_bps(123u, 100u, 50u, 0u), 123u);

    {
        nraw_tier_row_input_t in;
        const uint64_t hi = UINT64_C(1518000000);
        const uint64_t norm = UINT64_C(778000000);
        const uint64_t hi6k = UINT64_C(1800000000);
        const uint64_t norm6k = UINT64_C(900000000);

        in = row_input(4u, uhd, hi, norm);
        check_u64("row bps: lease Fine on first-half row uses factor 20",
                  nraw_tier_row_bps(&in), UINT64_C(1024666666));

        in = row_input(27u, uhd, hi, norm);
        in.stock_bps = norm;
        check_u64("row bps: lease Fine on second-half row uses factor 15",
                  nraw_tier_row_bps(&in), norm);

        in = row_input(20u, open6k, hi6k, norm6k);
        in.lease_tier = NRAW_TIER_BASIC;
        check_u64("row bps: lease Basic on 6K first-half row caps to factor 20",
                  nraw_tier_row_bps(&in), UINT64_C(1200000000));

        in = row_input(43u, open6k, hi6k, norm6k);
        in.stock_bps = norm6k;
        in.lease_tier = NRAW_TIER_BASIC;
        check_u64("row bps: lease Basic on 6K second-half row uses factor 10",
                  nraw_tier_row_bps(&in), UINT64_C(600000000));

        in = row_input(20u, open6k, hi6k, norm6k);
        in.lease_tier = NRAW_TIER_HIGH;
        check_u64("row bps: lease High on 6K first-half row caps to factor 20",
                  nraw_tier_row_bps(&in), UINT64_C(1200000000));

        in = row_input(20u, uhd, hi6k, norm6k);
        in.lease_tier = NRAW_TIER_HIGH;
        check_u64("row bps: lease High on 4K row uses factor 30",
                  nraw_tier_row_bps(&in), hi6k);

        in = row_input(4u, uhd, hi, norm);
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_HIGH;
        in.lease_bound = 0;
        check_u64("row bps: menu High 4K uses factor 30",
                  nraw_tier_row_bps(&in), hi);

        in.menu_tier = NRAW_TIER_FINE;
        check_u64("row bps: menu Fine 4K uses factor 20",
                  nraw_tier_row_bps(&in), UINT64_C(1024666666));

        in.menu_tier = NRAW_TIER_NORMAL;
        check_u64("row bps: menu Normal 4K uses factor 15",
                  nraw_tier_row_bps(&in), norm);

        in.menu_tier = NRAW_TIER_BASIC;
        check_u64("row bps: menu Basic 4K uses factor 10",
                  nraw_tier_row_bps(&in), UINT64_C(531333334));

        in = row_input(4u, uhd, hi, norm);
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_NORMAL;
        in.lease_bound = 1;
        in.lease_tier = NRAW_TIER_HIGH;
        check_u64("row bps: menu selection takes precedence over lease",
                  nraw_tier_row_bps(&in), norm);

        in = row_input(20u, open6k, hi6k, norm6k);
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_HIGH;
        in.lease_bound = 0;
        check_u64("row bps: menu High 6K caps to factor 20",
                  nraw_tier_row_bps(&in), UINT64_C(1200000000));

        in = row_input(4u, uhd, hi, norm);
        in.menu_active = 1;
        in.menu_tier = 4u;
        in.lease_bound = 1;
        in.lease_tier = NRAW_TIER_FINE;
        check_u64("row bps: invalid menu tier falls back to stock",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(45u, uhd, UINT64_C(9000000), UINT64_C(5000000));
        in.stock_bps = UINT64_C(9000000);
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_FINE;
        in.lease_bound = 0;
        check_u64("row bps: last valid row 45 scales",
                  nraw_tier_row_bps(&in), UINT64_C(6333333));

        in = row_input(45u, uhd, 1000u, 1000u);
        in.stock_bps = 1000u;
        in.menu_active = 1;
        in.menu_tier = NRAW_TIER_FINE;
        in.lease_bound = 0;
        check_u64("row bps: equal stock pair falls back",
                  nraw_tier_row_bps(&in), 1000u);

        in = row_input(46u, uhd, hi, norm);
        check_u64("row bps: row 46 falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.master_on = 0;
        check_u64("row bps: master off falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.feature_allowed = 0;
        check_u64("row bps: feature off falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.file_type_ok = 0;
        check_u64("row bps: file type getter failure falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.file_type = 5u;
        check_u64("row bps: other MovieFileType falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, 0u, hi, norm);
        check_u64("row bps: zero dims fall back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, 2160u << 16, hi, norm);
        check_u64("row bps: zero width falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, 3840u, hi, norm);
        check_u64("row bps: zero height falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.lease_bound = 0;
        check_u64("row bps: unbound lease without menu falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.lease_tier = 9u;
        check_u64("row bps: out-of-range lease tier falls back",
                  nraw_tier_row_bps(&in), hi);

        in = row_input(4u, uhd, hi, norm);
        in.stock_bps = 0u;
        check_u64("row bps: zero stock bitrate stays zero",
                  nraw_tier_row_bps(&in), 0u);

        check_u64("row bps: null input returns zero",
                  nraw_tier_row_bps(0), 0u);
    }

    {
        uint32_t selected = 99u;
        uint32_t attempts = 0u;
        int accepted = 0;

        check_true("ui option: observed 0..3 unchanged",
                   nraw_tier_ui_option(0u) == 0u &&
                   nraw_tier_ui_option(1u) == 1u &&
                   nraw_tier_ui_option(2u) == 2u &&
                   nraw_tier_ui_option(3u) == 3u);
        check_u32("ui option: out-of-range clamps to 0",
                  nraw_tier_ui_option(4u), 0u);
        check_u32("ui option: sentinel clamps to 0",
                  nraw_tier_ui_option(NRAW_TIER_NONE), 0u);

        check_true("set tier: 0..3 accepted",
                   nraw_tier_set_tier_valid(0u) &&
                   nraw_tier_set_tier_valid(1u) &&
                   nraw_tier_set_tier_valid(2u) &&
                   nraw_tier_set_tier_valid(3u));
        check_true("set tier: 4, 9 and NONE rejected",
                   !nraw_tier_set_tier_valid(4u) &&
                   !nraw_tier_set_tier_valid(9u) &&
                   !nraw_tier_set_tier_valid(NRAW_TIER_NONE));

        check_true("config restore: valid saved tier triggers restore",
                   nraw_tier_config_restore(1, 1u, 2u, 1) == 1);
        check_true("config restore: not loaded skipped",
                   nraw_tier_config_restore(0, 1u, 2u, 1) == 0);
        check_true("config restore: invalid saved tier skipped",
                   nraw_tier_config_restore(1, 4u, 2u, 1) == 0);
        check_true("config restore: same tier skipped",
                   nraw_tier_config_restore(1, 2u, 2u, 1) == 0);
        check_true("config restore: read-only skipped",
                   nraw_tier_config_restore(1, 1u, 2u, 0) == 0);
        check_true("config restore: Basic over Normal restores",
                   nraw_tier_config_restore(1, 0u, 3u, 1) == 1);

        for (int i = 0; i < 16; ++i)
            accepted += nraw_tier_retry_busy(&attempts);
        check_true("busy retry: 16 retries allowed",
                   accepted == 16 && attempts == 16u);
        check_true("busy retry: 17th attempt refused",
                   nraw_tier_retry_busy(&attempts) == 0 && attempts == 16u);
        check_true("busy retry: null counter refused",
                   nraw_tier_retry_busy(0) == 0);

        check_true("ui event: option change selects new tier",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 1u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_SELECT &&
                   selected == 1u);
        check_true("ui event: option accept selects new tier",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_ACCEPT, 3u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_SELECT &&
                   selected == 3u);
        check_true("ui event: out-of-range option refreshes",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 4u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_REFRESH);
        check_true("ui event: read-only blocks selection",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 1u, 1u, 0,
                                      &selected) == NRAW_TIER_UI_READONLY &&
                   selected == 1u);
        check_true("ui event: selecting current tier only refreshes",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 2u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_REFRESH &&
                   selected == 2u);
        check_true("ui event: option cancel redraws",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID, 4u, 1u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_REDRAW);
        check_true("ui event: action activate refreshes",
                   nraw_tier_ui_event(NRAW_TIER_UI_ACTION_ID,
                                      NRAW_TIER_UI_INPUT_ACTIVATE, 0u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_REFRESH);
        check_true("ui event: action change redraws",
                   nraw_tier_ui_event(NRAW_TIER_UI_ACTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 0u, 2u, 1,
                                      &selected) == NRAW_TIER_UI_REDRAW);
        check_true("ui event: unknown control redraws",
                   nraw_tier_ui_event(9u, NRAW_TIER_UI_INPUT_ACTIVATE, 0u, 2u,
                                      1, &selected) == NRAW_TIER_UI_REDRAW);
        check_true("ui event: invalid observed tier clamps selection",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 9u, 5u, 1,
                                      &selected) == NRAW_TIER_UI_REFRESH &&
                   selected == 0u);
        check_true("ui event: null selected output is harmless",
                   nraw_tier_ui_event(NRAW_TIER_UI_OPTION_ID,
                                      NRAW_TIER_UI_INPUT_CHANGE, 1u, 2u, 1,
                                      0) == NRAW_TIER_UI_SELECT);
    }

    check_str("label: Basic", nraw_tier_label(NRAW_TIER_BASIC), "基础");
    check_str("label: Fine", nraw_tier_label(NRAW_TIER_FINE), "精细");
    check_str("label: Normal", nraw_tier_label(NRAW_TIER_NORMAL), "标准");
    check_str("label: High", nraw_tier_label(NRAW_TIER_HIGH), "高画质");
    check_true("label: invalid tier is null",
               nraw_tier_label(4u) == 0 && nraw_tier_label(NRAW_TIER_NONE) == 0);

    {
        uint8_t codec[NRAW_TIER_CODEC_STATUS_BYTES];
        uint8_t window[NRAW_TIER_WINDOW_STATUS_BYTES];
        nraw_tier_codec_status_t cs;
        nraw_tier_window_status_t ws;

        memset(codec, 0, sizeof(codec));
        put_le32(codec + 0u, 7u);
        put_le32(codec + 4u, 1u);
        put_le32(codec + 8u, 1u);
        put_le32(codec + 12u, 2u);
        put_le32(codec + 16u, 1u);
        put_le32(codec + 20u, 11u);
        put_le32(codec + 24u, 3u);
        put_le32(codec + 28u, 1u);
        put_le32(codec + 60u, 1u);
        memset(&cs, 0, sizeof(cs));
        check_true("codec status: 72-byte payload parses",
                   nraw_tier_parse_codec_status(codec, sizeof(codec), &cs) == 1 &&
                   cs.revision == 7u && cs.readable == 1u &&
                   cs.writable == 1u && cs.observed_tier == 2u && cs.bound);
        put_le32(codec + 16u, 0u);
        check_true("codec status: bound lease cannot be idle",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 16u, 1u);
        put_le32(codec + 12u, NRAW_TIER_HIGH);
        put_le32(codec + 32u, NRAW_TIER_TYPE_NRAW);
        put_le32(codec + 36u, 6060u | (4040u << 16));
        put_le32(codec + 40u, 1u);
        put_le32(codec + 44u, 6120960u);
        put_le32(codec + 52u, 1u);
        put_le32(codec + 56u, 7u);
        check_true("codec status: High lease reports a capped open frame from a Normal row",
                   nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 52u, 0u);
        check_true("codec status: missing cap flag rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 52u, 1u);
        put_le32(codec + 44u, NRAW_TIER_OPEN_USABLE + 512u);
        check_true("codec status: inconsistent budget rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 44u, 6120960u);
        put_le32(codec + 40u, 8u);
        check_true("codec status: uncapped open index rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 40u, 1u);
        put_le32(codec + 56u, 9u);
        check_true("codec status: invalid stock index rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 56u, 7u);
        put_le32(codec + 12u, NRAW_TIER_NONE);
        put_le32(codec + 60u, 0u);
        check_true("codec status: CLEAR may retain the last frame for diagnostics",
                   nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 60u, 1u);
        put_le32(codec + 12u, 4u);
        check_true("codec status: invalid tier rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        put_le32(codec + 12u, NRAW_TIER_NONE);
        check_true("codec status: active without tier rejected",
                   !nraw_tier_parse_codec_status(codec, sizeof(codec), &cs));
        check_true("codec status: short payload rejected",
                   nraw_tier_parse_codec_status(codec, 71u, &cs) == 0);
        check_true("codec status: null payload rejected",
                   nraw_tier_parse_codec_status(0, sizeof(codec), &cs) == 0);
        check_true("codec status: null output rejected",
                   nraw_tier_parse_codec_status(codec, sizeof(codec), 0) == 0);

        memset(window, 0, sizeof(window));
        put_le32(window + 0u, 9u);
        put_le32(window + 4u, 1u);
        put_le32(window + 8u, 100u);
        put_le32(window + 12u, 200u);
        put_le32(window + 16u, 6060u);
        put_le32(window + 20u, 4040u);
        put_le32(window + 24u, 1u);
        memset(&ws, 0, sizeof(ws));
        check_true("window status: 28-byte payload parses",
                   nraw_tier_parse_window_status(window, sizeof(window), &ws) == 1 &&
                   ws.revision == 9u && ws.writable == 1u &&
                   ws.x == 100u && ws.y == 200u && ws.w == 6060u &&
                   ws.h == 4040u && ws.applied == 1u);
        check_true("window status: short payload rejected",
                   nraw_tier_parse_window_status(window, 27u, &ws) == 0);
        check_true("window status: null payload rejected",
                   nraw_tier_parse_window_status(0, sizeof(window), &ws) == 0);
        check_true("window status: null output rejected",
                   nraw_tier_parse_window_status(window, sizeof(window), 0) == 0);
    }

    {
        nraw_tier_policy_config_t config;
        memset(&config, 0, sizeof(config));
        check_true("v2 config: complete policy publishes",
                   nraw_tier_policy_config(&config) == 1 &&
                   nraw_tier_policy_config(0) == 0);
        check_true("v2 config: fixed geometry and interpolation",
                   config.type == NRAW_TIER_TYPE_NRAW &&
                   config.index_count == NRAW_TIER_MAP_INDICES &&
                   config.factor_den == NRAW_TIER_FACTOR_DEN &&
                   config.bytes_align == NRAW_TIER_BYTES_ALIGN &&
                   config.open_rows == NRAW_TIER_6K_ROWS &&
                   config.open_width_min == NRAW_TIER_6K_WIDTH_MIN &&
                   config.open_width_max == NRAW_TIER_6K_WIDTH_MAX &&
                   config.open_usable_bytes == NRAW_TIER_OPEN_USABLE &&
                   config.cap_index == NRAW_TIER_FINE &&
                   config.row_count == NRAW_TIER_ROW_COUNT &&
                   config.row_pair == NRAW_TIER_ROW_PAIR &&
                   config.row_high_index == 2u && config.row_norm_index == 7u &&
                   config.row_bias == 15u && config.row_den == 15u);
        check_true("v2 config: lease and open maps match policy",
                   config.lease_map[NRAW_TIER_BASIC][7] == 0u &&
                   config.lease_map[NRAW_TIER_FINE][2] == 1u &&
                   config.lease_map[NRAW_TIER_HIGH][2] == 2u &&
                   config.open_lease_map[NRAW_TIER_HIGH][2] == 8u &&
                   config.factor10[8] == 25u);
    }

    printf("\n%d/%d checks passed\n", total - failed, total);
    return failed == 0 && total > 0 ? 0 : 1;
}
