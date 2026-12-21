#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfgmenu_fxmc.h"
#include "cfgmenu_gate_record.h"
#include "cfgmenu_switch_policy.h"

static unsigned passed_cases;
static unsigned failed_cases;

static void check(int ok, const char *name)
{
    if (ok) {
        ++passed_cases;
        printf("PASS %s\n", name);
    } else {
        ++failed_cases;
        printf("FAIL %s\n", name);
    }
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t read_le64(const uint8_t *p)
{
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4u) << 32);
}

static void write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void refresh_crc(uint8_t record[CFGMENU_FXMC_BYTES])
{
    write_le32(record + 20u, cfgmenu_crc32(record, 20u));
}

static const cfgmenu_feature_t k_features[] = {
    {1u, "battery_guard",
     CFGMENU_FEATURE_MENU_ROW | CFGMENU_FEATURE_DEFAULT_OFF},
    {2u, "cfgmenu",
     CFGMENU_FEATURE_MENU_ROW | CFGMENU_FEATURE_DEFAULT_OFF},
    {3u, "log_type", CFGMENU_FEATURE_DEFAULT_ON},
    {4u, "hidden_feature",
     CFGMENU_FEATURE_HIDDEN | CFGMENU_FEATURE_DEFAULT_ON},
    {5u, "implicit_off", CFGMENU_FEATURE_MENU_ROW},
};

static int setup_standard(cfgmenu_gate_t *gate, int default_master_on)
{
    size_t count = sizeof(k_features) / sizeof(k_features[0]);
    if (cfgmenu_gate_init(gate, default_master_on) != CFGMENU_GATE_OK) {
        return 0;
    }
    for (size_t i = 0u; i < count; ++i) {
        if (cfgmenu_gate_register(gate, &k_features[i]) != (int)i) {
            return 0;
        }
    }
    return 1;
}

static void test_fxmc(void)
{
    const uint8_t crc_vector[9] = {
        (uint8_t)'1', (uint8_t)'2', (uint8_t)'3', (uint8_t)'4',
        (uint8_t)'5', (uint8_t)'6', (uint8_t)'7', (uint8_t)'8',
        (uint8_t)'9',
    };
    cfgmenu_fxmc_config_t config = {
        .master_on = 1u,
        .enabled_mask = UINT64_C(0x1122334455667788),
    };
    cfgmenu_fxmc_config_t decoded = {7u, UINT64_C(0xdeadbeef)};
    cfgmenu_fxmc_config_t sentinel = {7u, UINT64_C(0xdeadbeef)};
    uint8_t record[CFGMENU_FXMC_BYTES];
    uint8_t bad[CFGMENU_FXMC_BYTES];

    check(cfgmenu_crc32(crc_vector, sizeof(crc_vector)) ==
              UINT32_C(0xcbf43926),
          "fxmc crc32 standard vector");
    check(cfgmenu_crc32(NULL, 0u) == 0u, "fxmc crc32 empty input");
    check(cfgmenu_crc32(NULL, 1u) == 0u, "fxmc crc32 rejects null input");

    check(cfgmenu_fxmc_encode(NULL, record) == -1,
          "fxmc encode rejects null config");
    check(cfgmenu_fxmc_encode(&config, NULL) == -1,
          "fxmc encode rejects null output");
    config.master_on = 2u;
    check(cfgmenu_fxmc_encode(&config, record) == -1,
          "fxmc encode rejects master_on > 1");
    config.master_on = 1u;

    memset(record, 0, sizeof(record));
    check(cfgmenu_fxmc_encode(&config, record) == 0,
          "fxmc encode valid record");
    check(record[0] == (uint8_t)'F' && record[1] == (uint8_t)'X' &&
              record[2] == (uint8_t)'M' && record[3] == (uint8_t)'C',
          "fxmc layout magic");
    check(read_le32(record + 4u) == CFGMENU_FXMC_VERSION,
          "fxmc layout version");
    check(read_le32(record + 8u) == 1u, "fxmc layout master");
    check(read_le64(record + 12u) == UINT64_C(0x1122334455667788),
          "fxmc layout enabled mask");
    check(read_le32(record + 20u) == UINT32_C(0xe3c41eab),
          "fxmc layout crc32");

    check(cfgmenu_fxmc_decode(NULL, &decoded) == -1,
          "fxmc decode rejects null input");
    check(cfgmenu_fxmc_decode(record, NULL) == -1,
          "fxmc decode rejects null output");
    check(cfgmenu_fxmc_decode(record, &decoded) == 0,
          "fxmc decode valid record");
    check(decoded.master_on == 1u, "fxmc decode master");
    check(decoded.enabled_mask == UINT64_C(0x1122334455667788),
          "fxmc decode enabled mask");

    memcpy(bad, record, sizeof(bad));
    bad[0] = (uint8_t)'G';
    refresh_crc(bad);
    check(cfgmenu_fxmc_decode(bad, &sentinel) == -1,
          "fxmc decode rejects magic");

    memcpy(bad, record, sizeof(bad));
    write_le32(bad + 4u, 2u);
    refresh_crc(bad);
    check(cfgmenu_fxmc_decode(bad, &sentinel) == -1,
          "fxmc decode rejects version");

    memcpy(bad, record, sizeof(bad));
    write_le32(bad + 8u, 2u);
    refresh_crc(bad);
    check(cfgmenu_fxmc_decode(bad, &sentinel) == -1,
          "fxmc decode rejects master_on > 1");

    memcpy(bad, record, sizeof(bad));
    bad[12] ^= 0x01u;
    check(cfgmenu_fxmc_decode(bad, &sentinel) == -1,
          "fxmc decode rejects crc mismatch");
    check(sentinel.master_on == 7u &&
              sentinel.enabled_mask == UINT64_C(0xdeadbeef),
          "fxmc decode failure preserves output");

    config.master_on = 0u;
    config.enabled_mask = 0u;
    check(cfgmenu_fxmc_encode(&config, record) == 0 &&
              cfgmenu_fxmc_decode(record, &decoded) == 0 &&
              decoded.master_on == 0u && decoded.enabled_mask == 0u,
          "fxmc roundtrip off state");
    config.master_on = 1u;
    config.enabled_mask = UINT64_MAX;
    check(cfgmenu_fxmc_encode(&config, record) == 0 &&
              cfgmenu_fxmc_decode(record, &decoded) == 0 &&
              decoded.master_on == 1u &&
              decoded.enabled_mask == UINT64_MAX,
          "fxmc roundtrip max mask");
}

static void test_registration(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_feature_t invalid_zero_code = {0u, "zero", 0u};
    cfgmenu_feature_t invalid_null_id = {90u, NULL, 0u};
    cfgmenu_feature_t invalid_empty_id = {91u, "", 0u};
    cfgmenu_feature_t invalid_flag = {92u, "bad_flag", 0x80u};
    cfgmenu_feature_t invalid_defaults = {
        93u, "bad_defaults",
        CFGMENU_FEATURE_DEFAULT_ON | CFGMENU_FEATURE_DEFAULT_OFF,
    };
    cfgmenu_feature_t duplicate_code = {1u, "unique_code", 0u};
    cfgmenu_feature_t duplicate_id = {94u, "cfgmenu", 0u};
    cfgmenu_feature_t many[CFGMENU_GATE_MAX_FEATURES];
    char many_ids[CFGMENU_GATE_MAX_FEATURES][8];
    cfgmenu_gate_t full_gate;

    check(cfgmenu_gate_init(NULL, 0) == CFGMENU_GATE_ERR_INVALID,
          "gate init rejects null");
    check(cfgmenu_gate_register(NULL, &k_features[0]) ==
              CFGMENU_GATE_ERR_INVALID,
          "gate register rejects null gate");
    memset(&gate, 0, sizeof(gate));
    check(cfgmenu_gate_register(&gate, &k_features[0]) ==
              CFGMENU_GATE_ERR_INVALID,
          "gate register rejects uninitialized gate");
    check(cfgmenu_gate_init(&gate, 0) == CFGMENU_GATE_OK &&
              gate.master_on == 0u && gate.initialized == 1u,
          "gate init defaults master off");
    check(cfgmenu_gate_init(&gate, 1) == CFGMENU_GATE_OK &&
              gate.master_on == 1u && gate.default_master_on == 1u,
          "gate init honors default master on");

    check(setup_standard(&gate, 0) &&
              gate.count == sizeof(k_features) / sizeof(k_features[0]),
          "gate registers standard catalog");
    check(cfgmenu_gate_find_code(&gate, 1u) == 0u &&
              cfgmenu_gate_find_code(&gate, 5u) == 4u &&
              cfgmenu_gate_find_code(&gate, 99u) ==
                  CFGMENU_GATE_NO_SLOT,
          "gate find_code");
    check(cfgmenu_gate_find_id(&gate, "cfgmenu") == 1 &&
              cfgmenu_gate_find_id(&gate, "missing") == -1 &&
              cfgmenu_gate_find_id(&gate, NULL) == -1,
          "gate find_id");
    check(cfgmenu_feature_default_on(&k_features[0]) == 0 &&
              cfgmenu_feature_default_on(&k_features[2]) == 1 &&
              cfgmenu_feature_default_on(&k_features[3]) == 0 &&
              cfgmenu_feature_default_on(&k_features[4]) == 0 &&
              cfgmenu_feature_default_on(NULL) == 0,
          "gate feature default-off policy");
    check(cfgmenu_gate_default_mask(&gate) == UINT64_C(0x4),
          "gate default mask explicit default-on only");
    check(gate.enabled_mask == UINT64_C(0x4) &&
              cfgmenu_gate_eligible_mask(&gate) == UINT64_C(0x4) &&
              cfgmenu_gate_persist_mask(&gate) == UINT64_C(0x4),
          "gate initial masks");
    check(cfgmenu_feature_bit(32u) == (UINT64_C(1) << 32) &&
              cfgmenu_feature_bit(64u) == 0u,
          "gate feature bit bounds");

    check(cfgmenu_gate_register(&gate, &invalid_zero_code) ==
              CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_register(&gate, &invalid_null_id) ==
                  CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_register(&gate, &invalid_empty_id) ==
                  CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_register(&gate, &invalid_flag) ==
                  CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_register(&gate, &invalid_defaults) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate register validates descriptors");
    check(cfgmenu_gate_register(&gate, &duplicate_code) ==
              CFGMENU_GATE_ERR_DUPLICATE &&
              cfgmenu_gate_register(&gate, &duplicate_id) ==
                  CFGMENU_GATE_ERR_DUPLICATE,
          "gate register rejects duplicates");

    {
        int registered_all = cfgmenu_gate_init(&full_gate, 0) ==
                             CFGMENU_GATE_OK;
        for (uint32_t i = 0u; i < CFGMENU_GATE_MAX_FEATURES; ++i) {
            snprintf(many_ids[i], sizeof(many_ids[i]), "f%02u", (unsigned)i);
            many[i].id_code = i + 1u;
            many[i].id = many_ids[i];
            many[i].flags = CFGMENU_FEATURE_DEFAULT_OFF;
            if (registered_all &&
                cfgmenu_gate_register(&full_gate, &many[i]) != (int)i) {
                registered_all = 0;
            }
        }
        check(registered_all &&
                  full_gate.count == CFGMENU_GATE_MAX_FEATURES,
              "gate accepts 33 feature slots");
    }
    {
        cfgmenu_feature_t overflow = {
            99u, "overflow", CFGMENU_FEATURE_DEFAULT_OFF,
        };
        check(cfgmenu_gate_register(&full_gate, &overflow) ==
                  CFGMENU_GATE_ERR_FULL,
              "gate rejects 34th feature");
    }

    gate.enabled_mask |= UINT64_C(0x08);
    check((cfgmenu_gate_eligible_mask(&gate) & UINT64_C(0x08)) == 0u &&
              (cfgmenu_gate_persist_mask(&gate) & UINT64_C(0x08)) == 0u,
          "gate masks exclude hidden features");
}

static void test_boot(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_gate_t uninitialized;

    memset(&uninitialized, 0, sizeof(uninitialized));
    check(cfgmenu_gate_boot(NULL, CFGMENU_LOAD_MISSING, 0, 0u) ==
              CFGMENU_GATE_ERR_INVALID,
          "gate boot rejects null");
    check(cfgmenu_gate_boot(&uninitialized, CFGMENU_LOAD_MISSING, 0, 0u) ==
              CFGMENU_GATE_ERR_INVALID,
          "gate boot rejects uninitialized gate");
    check(setup_standard(&gate, 0) &&
              cfgmenu_gate_boot(&gate, 2, 0, 0u) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate boot rejects unknown load state");

    check(setup_standard(&gate, 1) &&
              cfgmenu_gate_boot(&gate, CFGMENU_LOAD_ERROR, 1,
                                UINT64_MAX) == CFGMENU_GATE_ERR_STATE &&
              gate.master_on == 0u &&
              gate.enabled_mask == UINT64_C(0x4) &&
              gate.armed_mask == 0u && gate.booted == 1u &&
              gate.last_result == CFGMENU_GATE_ERR_STATE,
          "gate boot error fails closed to defaults");
    check(setup_standard(&gate, 1) &&
              cfgmenu_gate_boot(&gate, CFGMENU_LOAD_MISSING, 0, 0u) ==
                  CFGMENU_GATE_OK &&
              gate.master_on == 1u && gate.enabled_mask == UINT64_C(0x4) &&
              gate.armed_mask == 0u,
          "gate missing config uses default master and mask");
    check(setup_standard(&gate, 0) &&
              cfgmenu_gate_boot(&gate, CFGMENU_LOAD_MISSING, 1,
                                UINT64_MAX) == CFGMENU_GATE_OK &&
              gate.master_on == 0u &&
              gate.enabled_mask == UINT64_C(0x4),
          "gate missing config ignores stale stored state");
    gate.armed_mask = UINT64_C(0x1f);
    gate.failed_arm_mask = UINT64_C(0x1f);
    gate.failed_rollback_mask = UINT64_C(0x1f);
    check(cfgmenu_gate_boot(&gate, CFGMENU_LOAD_OK, 1, UINT64_MAX) ==
              CFGMENU_GATE_OK &&
              gate.master_on == 1u &&
              gate.enabled_mask == UINT64_C(0x17) &&
              gate.armed_mask == 0u &&
              gate.failed_arm_mask == 0u &&
              gate.failed_rollback_mask == 0u,
          "gate loaded config masks unknown and hidden slots");
}

static void test_master_arm_rollback(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_gate_t uninitialized;

    memset(&uninitialized, 0, sizeof(uninitialized));
    check(cfgmenu_gate_set_master(NULL, 1) == CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_set_master(&uninitialized, 1) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate set_master rejects invalid gate");
    check(setup_standard(&gate, 0) &&
              cfgmenu_gate_set_master(&gate, 1) == CFGMENU_GATE_OK &&
              gate.master_on == 1u && gate.armed_mask == 0u &&
              gate.booted == 1u &&
              cfgmenu_gate_eligible_mask(&gate) == UINT64_C(0x4),
          "gate set_master on waits for arm confirmation");
    check(cfgmenu_gate_feature_enabled(&gate, 3u) == 1 &&
              cfgmenu_gate_feature_allowed(&gate, "log_type") == 0,
          "gate enabled intent is not armed permission");
    check(cfgmenu_gate_record_arm(&gate, 3u, 1) == CFGMENU_GATE_OK &&
              (gate.armed_mask & UINT64_C(0x4)) != 0u &&
              cfgmenu_gate_feature_allowed(&gate, "log_type") == 1 &&
              cfgmenu_gate_dispatch_allowed(&gate, 2u, 1, 1) == 1,
          "gate record_arm success enables permission and dispatch");

    check(cfgmenu_gate_set_feature(&gate, 1u, 1, 1) == CFGMENU_GATE_OK &&
              (gate.enabled_mask & UINT64_C(0x1)) != 0u &&
              (gate.armed_mask & UINT64_C(0x1)) != 0u,
          "gate set_feature enable success");
    check(cfgmenu_gate_record_arm(&gate, 1u, 0) == CFGMENU_GATE_ERR_ARM &&
              (gate.enabled_mask & UINT64_C(0x1)) == 0u &&
              (gate.armed_mask & UINT64_C(0x1)) == 0u &&
              (gate.failed_arm_mask & UINT64_C(0x1)) != 0u &&
              gate.last_result == CFGMENU_GATE_ERR_ARM,
          "gate record_arm failure clears enabled and armed");
    check(cfgmenu_gate_record_arm(&gate, 99u, 1) ==
              CFGMENU_GATE_ERR_NOT_FOUND,
          "gate record_arm unknown feature");
    check(cfgmenu_gate_record_arm(&gate, 4u, 1) == CFGMENU_GATE_ERR_GATED,
          "gate record_arm hidden feature gated");

    check(cfgmenu_gate_set_master(&gate, 0) == CFGMENU_GATE_OK &&
              gate.master_on == 0u && gate.armed_mask == 0u &&
              gate.enabled_mask == UINT64_C(0x4),
          "gate set_master off clears armed and preserves enabled mask");
    check(cfgmenu_gate_record_arm(&gate, 3u, 1) ==
              CFGMENU_GATE_ERR_GATED,
          "gate record_arm gated while master off");

    check(cfgmenu_gate_set_master(&gate, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_record_arm(&gate, 3u, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_record_rollback(&gate, 3u, 1) ==
                  CFGMENU_GATE_OK &&
              (gate.armed_mask & UINT64_C(0x4)) == 0u &&
              gate.failed_rollback_mask == 0u,
          "gate record_rollback success clears armed");
    check(cfgmenu_gate_record_arm(&gate, 3u, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_record_rollback(&gate, 3u, 0) ==
                  CFGMENU_GATE_ERR_ROLLBACK &&
              (gate.armed_mask & UINT64_C(0x4)) == 0u &&
              (gate.failed_rollback_mask & UINT64_C(0x4)) != 0u,
          "gate record_rollback failure is recorded");
    check(cfgmenu_gate_record_rollback(NULL, 3u, 1) ==
              CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_record_rollback(&gate, 99u, 1) ==
                  CFGMENU_GATE_ERR_NOT_FOUND,
          "gate record_rollback validation");
}

static void test_feature_changes(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_gate_t uninitialized;

    memset(&uninitialized, 0, sizeof(uninitialized));
    check(setup_standard(&gate, 0),
          "gate feature fixture");
    check(cfgmenu_gate_feature_action(NULL, 1u, 1) ==
              CFGMENU_FEATURE_ACTION_INVALID &&
              cfgmenu_gate_set_feature(&uninitialized, 1u, 1, 1) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate feature actions reject invalid gate");
    check(cfgmenu_gate_feature_action(&gate, 99u, 1) ==
              CFGMENU_FEATURE_ACTION_GATED &&
              cfgmenu_gate_set_feature(&gate, 1u, 1, 1) ==
                  CFGMENU_GATE_ERR_GATED,
          "gate feature actions require master on");

    check(cfgmenu_gate_set_master(&gate, 1) == CFGMENU_GATE_OK,
          "gate feature fixture master on");
    check(cfgmenu_gate_feature_action(&gate, 99u, 1) ==
              CFGMENU_FEATURE_ACTION_NOT_FOUND,
          "gate feature action not found");
    check(cfgmenu_gate_feature_action(&gate, 4u, 1) ==
              CFGMENU_FEATURE_ACTION_GATED,
          "gate feature action hidden gated");
    check(cfgmenu_gate_feature_action(&gate, 1u, 1) ==
              CFGMENU_FEATURE_ACTION_ARM &&
              cfgmenu_gate_feature_action(&gate, 3u, 1) ==
                  CFGMENU_FEATURE_ACTION_NONE &&
              cfgmenu_gate_feature_action(&gate, 3u, 0) ==
                  CFGMENU_FEATURE_ACTION_DISABLE,
          "gate feature action classification");

    check(cfgmenu_gate_set_feature(&gate, 1u, 1, 1) == CFGMENU_GATE_OK &&
              (gate.enabled_mask & UINT64_C(0x1)) != 0u &&
              (gate.armed_mask & UINT64_C(0x1)) != 0u &&
              cfgmenu_gate_set_feature(&gate, 1u, 1, 1) ==
                  CFGMENU_GATE_OK,
          "gate set_feature enable and no-op");
    check(cfgmenu_gate_set_feature(&gate, 1u, 0, 0) ==
              CFGMENU_GATE_ERR_ROLLBACK &&
              (gate.enabled_mask & UINT64_C(0x1)) == 0u &&
              (gate.armed_mask & UINT64_C(0x1)) == 0u &&
              (gate.failed_rollback_mask & UINT64_C(0x1)) != 0u,
          "gate set_feature disable rollback failure");
    check(cfgmenu_gate_set_feature(&gate, 2u, 1, 0) ==
              CFGMENU_GATE_ERR_ARM &&
              (gate.enabled_mask & UINT64_C(0x2)) == 0u &&
              (gate.armed_mask & UINT64_C(0x2)) == 0u &&
              (gate.failed_arm_mask & UINT64_C(0x2)) != 0u &&
              gate.last_result == CFGMENU_GATE_ERR_ARM,
          "gate set_feature arm failure fails closed");
    check(cfgmenu_gate_set_feature(&gate, 2u, 1, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_set_feature(&gate, 2u, 0, 1) ==
                  CFGMENU_GATE_OK &&
              (gate.enabled_mask & UINT64_C(0x2)) == 0u &&
              (gate.failed_rollback_mask & UINT64_C(0x2)) == 0u,
          "gate set_feature enable and disable success");
    check(cfgmenu_gate_set_feature(&gate, 3u, 0, 0) == CFGMENU_GATE_OK &&
              (gate.enabled_mask & UINT64_C(0x4)) == 0u,
          "gate set_feature disable unarmed needs no rollback");
    check(cfgmenu_gate_set_feature(&gate, 4u, 1, 1) ==
              CFGMENU_GATE_ERR_GATED &&
              cfgmenu_gate_set_feature(&gate, 99u, 1, 1) ==
                  CFGMENU_GATE_ERR_NOT_FOUND,
          "gate set_feature rejects hidden and unknown");
}

static void test_factory_dispatch_permissions(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_gate_t uninitialized;

    memset(&uninitialized, 0, sizeof(uninitialized));
    check(setup_standard(&gate, 1) &&
              cfgmenu_gate_record_arm(&gate, 3u, 1) == CFGMENU_GATE_OK,
          "gate factory reset fixture");
    gate.failed_arm_mask = UINT64_C(0x2);
    gate.failed_rollback_mask = UINT64_C(0x10);
    check(cfgmenu_gate_restore_factory(&gate) == CFGMENU_GATE_OK &&
              gate.master_on == 0u &&
              gate.enabled_mask == UINT64_C(0x4) &&
              gate.armed_mask == 0u &&
              gate.failed_arm_mask == 0u &&
              gate.failed_rollback_mask == 0u &&
              gate.last_result == CFGMENU_GATE_OK,
          "gate restore_factory resets switches and failures");
    check(cfgmenu_gate_restore_factory(NULL) ==
              CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_restore_factory(&uninitialized) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate restore_factory rejects invalid gate");

    check(setup_standard(&gate, 0) &&
              cfgmenu_gate_set_master(&gate, 1) == CFGMENU_GATE_OK,
          "gate dispatch fixture");
    check(cfgmenu_gate_dispatch_allowed(&gate, 2u, 1, 1) == 0,
          "gate dispatch requires armed feature");
    check(cfgmenu_gate_record_arm(&gate, 3u, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_dispatch_allowed(&gate, 2u, 0, 1) == 0 &&
              cfgmenu_gate_dispatch_allowed(&gate, 2u, 1, 0) == 0,
          "gate dispatch requires bound and visible row");
    check(cfgmenu_gate_dispatch_allowed(&gate, 2u, 1, 1) == 1,
          "gate dispatch allows armed visible row");
    check(cfgmenu_gate_dispatch_allowed(NULL, 2u, 1, 1) == 0 &&
              cfgmenu_gate_dispatch_allowed(&gate, 99u, 1, 1) == 0 &&
              cfgmenu_gate_dispatch_allowed(&gate, 3u, 1, 1) == 0,
          "gate dispatch rejects invalid, unknown, hidden slots");
    check(cfgmenu_gate_feature_allowed(&gate, "log_type") == 1 &&
              cfgmenu_gate_feature_allowed(&gate, "battery_guard") == 0 &&
              cfgmenu_gate_feature_allowed(&gate, "hidden_feature") == 0 &&
              cfgmenu_gate_feature_allowed(&gate, "missing") == 0 &&
              cfgmenu_gate_feature_allowed(&gate, NULL) == 0,
          "gate feature_allowed rules");
    check(cfgmenu_gate_feature_enabled(&gate, 3u) == 1 &&
              cfgmenu_gate_feature_enabled(&gate, 4u) == 0 &&
              cfgmenu_gate_feature_enabled(&gate, 99u) == 0,
          "gate feature_enabled rules");
    check(cfgmenu_gate_set_master(&gate, 0) == CFGMENU_GATE_OK &&
              cfgmenu_gate_feature_enabled(&gate, 3u) == 0 &&
              cfgmenu_gate_feature_allowed(&gate, "log_type") == 0 &&
              cfgmenu_gate_dispatch_allowed(&gate, 2u, 1, 1) == 0,
          "gate master off blocks permission and dispatch");
}

static void test_fxmc_gate_roundtrip(void)
{
    cfgmenu_gate_t first;
    cfgmenu_gate_t second;
    cfgmenu_fxmc_config_t saved;
    cfgmenu_fxmc_config_t loaded;
    uint8_t record[CFGMENU_FXMC_BYTES];
    uint8_t encoded_again[CFGMENU_FXMC_BYTES];

    check(setup_standard(&first, 0) &&
              cfgmenu_gate_set_master(&first, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_set_feature(&first, 1u, 1, 1) ==
                  CFGMENU_GATE_OK &&
              cfgmenu_gate_set_feature(&first, 2u, 1, 1) ==
                  CFGMENU_GATE_OK &&
              cfgmenu_gate_persist_mask(&first) == UINT64_C(0x7),
          "fxmc gate roundtrip fixture");
    saved.master_on = first.master_on;
    saved.enabled_mask = cfgmenu_gate_persist_mask(&first);
    check(cfgmenu_fxmc_encode(&saved, record) == 0 &&
              cfgmenu_fxmc_decode(record, &loaded) == 0 &&
              loaded.master_on == 1u && loaded.enabled_mask == UINT64_C(0x7),
          "fxmc gate encode and decode");
    check(setup_standard(&second, 1) &&
              cfgmenu_gate_boot(&second, CFGMENU_LOAD_OK,
                                (int)loaded.master_on,
                                loaded.enabled_mask) == CFGMENU_GATE_OK &&
              second.master_on == 1u &&
              second.enabled_mask == UINT64_C(0x7) &&
              second.armed_mask == 0u,
          "fxmc loaded state boots fail-closed");
    check(cfgmenu_gate_feature_allowed(&second, "cfgmenu") == 0 &&
              cfgmenu_gate_record_arm(&second, 2u, 1) == CFGMENU_GATE_OK &&
              cfgmenu_gate_feature_allowed(&second, "cfgmenu") == 1,
          "fxmc loaded feature requires confirmed arm");
    saved.master_on = second.master_on;
    saved.enabled_mask = cfgmenu_gate_persist_mask(&second);
    check(cfgmenu_fxmc_encode(&saved, encoded_again) == 0 &&
              memcmp(record, encoded_again, sizeof(record)) == 0,
          "fxmc gate roundtrip is byte stable");
}

static void test_gate_policy_and_records(void)
{
    cfgmenu_gate_t gate;
    cfgmenu_restore_plan_t plan;
    cfgmenu_feature_reset_rule_t rule;
    cfgmenu_master_linkage_t linkage;
    cfgmenu_fxmc_config_t config;
    cfgmenu_fxmc_config_t sentinel;
    uint8_t record[CFGMENU_GATE_RECORD_BYTES];
    uint8_t bad[CFGMENU_GATE_RECORD_BYTES];
    const uint64_t debug_bit = UINT64_C(1) << CFGMENU_GATE_DEBUG_BRIDGE_SLOT;
    const uint64_t write_bit = UINT64_C(1) << CFGMENU_GATE_CARD_WRITE_SLOT;
    const uint64_t pair = debug_bit | write_bit;
    const cfgmenu_catalog_slot_t slots[] = {
        {"battery_guard", 0u},
        {"gyro_gcsv", 4u},
        {"cfgmenu", 1u},
    };

    check(cfgmenu_gate_config_source(1, 1, 1) == CFGMENU_CONFIG_GATE &&
              cfgmenu_gate_config_source(1, 0, 1) == CFGMENU_CONFIG_INVALID &&
              cfgmenu_gate_config_source(0, 0, 1) ==
                  CFGMENU_CONFIG_MODULES_FALLBACK &&
              cfgmenu_gate_config_source(0, 0, 0) == CFGMENU_CONFIG_NONE,
          "gate config source precedence and fail-closed linkage");
    check(cfgmenu_gate_developer_mode_mask(pair | UINT64_C(1), 0) ==
              (pair | UINT64_C(1)) &&
              cfgmenu_gate_developer_mode_mask(pair | UINT64_C(1), 1) ==
                  UINT64_C(1) &&
              cfgmenu_gate_developer_mode_mask(debug_bit | UINT64_C(1), 0) ==
                  UINT64_C(1) &&
              cfgmenu_gate_developer_mode_mask(write_bit | UINT64_C(1), 0) ==
                  UINT64_C(1),
          "gate developer mode pair linkage");

    check(setup_standard(&gate, 1) &&
              cfgmenu_gate_restore_defaults(&gate, &plan) == CFGMENU_GATE_OK &&
              plan.master_on == 0u && plan.enabled_mask == UINT64_C(0x4) &&
              plan.rollback_all == 1u && plan.reset_all == 1u,
          "gate restore defaults plan");
    check(cfgmenu_gate_restore_defaults(NULL, &plan) ==
              CFGMENU_GATE_ERR_INVALID &&
              cfgmenu_gate_restore_defaults(&gate, NULL) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate restore defaults validation");
    check(cfgmenu_gate_feature_reset_rule(&gate, 3u, &rule) ==
              CFGMENU_GATE_OK &&
              rule.rollback == 1u && rule.reset == 1u &&
              rule.default_enabled == 1u &&
              cfgmenu_gate_feature_reset_rule(&gate, 1u, &rule) ==
                  CFGMENU_GATE_OK &&
              rule.default_enabled == 0u &&
              cfgmenu_gate_feature_reset_rule(&gate, 4u, &rule) ==
                  CFGMENU_GATE_OK &&
              rule.default_enabled == 0u &&
              cfgmenu_gate_feature_reset_rule(&gate, 99u, &rule) ==
                  CFGMENU_GATE_ERR_NOT_FOUND &&
              cfgmenu_gate_feature_reset_rule(NULL, 3u, &rule) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate feature reset rule");

    check(cfgmenu_gate_master_linkage(1, &linkage) == CFGMENU_GATE_OK &&
              linkage.rollback_all == 0u && linkage.hide_rows == 0u &&
              linkage.clear_lut_runtime == 0u &&
              linkage.clear_debug_runtime == 0u &&
              cfgmenu_gate_master_linkage(0, &linkage) == CFGMENU_GATE_OK &&
              linkage.rollback_all == 1u && linkage.hide_rows == 1u &&
              linkage.clear_lut_runtime == 1u &&
              linkage.clear_debug_runtime == 1u &&
              cfgmenu_gate_master_linkage(0, NULL) ==
                  CFGMENU_GATE_ERR_INVALID,
          "gate master linkage rules");
    check(cfgmenu_gate_lut_restore_ready(1, 1, 0) == 1 &&
              cfgmenu_gate_lut_restore_ready(0, 1, 0) == 0 &&
              cfgmenu_gate_lut_restore_ready(1, 0, 0) == 0 &&
              cfgmenu_gate_lut_restore_ready(1, 1, 1) == 0,
          "gate LUT config restore linkage");

    check(cfgmenu_gate_record_encode(record, 1, pair | UINT64_C(3)) == 0 &&
              memcmp(record, "FXGT4\0\0", 8u) == 0 &&
              read_le32(record + 8u) == 1u &&
              read_le64(record + 12u) == (pair | UINT64_C(3)) &&
              read_le32(record + 20u) == cfgmenu_crc32(record, 20u),
          "gate record FXGT4 encode");
    sentinel.master_on = 7u;
    sentinel.enabled_mask = UINT64_C(0xdeadbeef);
    check(cfgmenu_gate_record_decode(record, sizeof(record), &config) == 0 &&
              config.master_on == 1u &&
              config.enabled_mask == (pair | UINT64_C(3)),
          "gate record FXGT4 decode keeps developer pair");
    memcpy(bad, record, sizeof(bad));
    bad[4] = (uint8_t)'3';
    refresh_crc(bad);
    check(cfgmenu_gate_record_decode(bad, sizeof(bad), &config) == 0 &&
              config.master_on == 1u &&
              config.enabled_mask == UINT64_C(3),
          "gate record FXGT3 decode strips developer pair");
    check(cfgmenu_gate_record_encode(record, 1, debug_bit | UINT64_C(3)) == 0 &&
              cfgmenu_gate_record_decode(record, sizeof(record), &config) == 0 &&
              config.enabled_mask == UINT64_C(3),
          "gate record FXGT4 strips lone developer bit");

    memset(bad, 0, sizeof(bad));
    memcpy(bad, "FXGT2\0\0", 8u);
    uint32_t master = 1u;
    uint32_t mask32 = (uint32_t)(pair | UINT64_C(3));
    memcpy(bad + 8u, &master, 4u);
    memcpy(bad + 12u, &mask32, 4u);
    write_le32(bad + 16u, cfgmenu_crc32(bad, 16u));
    check(cfgmenu_gate_record_decode(bad, CFGMENU_GATE_RECORD_V2_BYTES,
                                     &config) == 0 &&
              config.master_on == 1u && config.enabled_mask == UINT64_C(3),
          "gate record FXGT2 decode migrates mask");

    memset(bad, 0, sizeof(bad));
    memcpy(bad, "FXGT1\0\0", 8u);
    memcpy(bad + 8u, &master, 4u);
    write_le32(bad + 12u, cfgmenu_crc32(bad, 12u));
    check(cfgmenu_gate_record_decode(bad, CFGMENU_GATE_RECORD_V1_BYTES,
                                     &config) == 0 &&
              config.master_on == 1u &&
              config.enabled_mask == cfgmenu_gate_developer_mode_mask(
                  CFGMENU_GATE_LEGACY_DEFAULT_MASK, 1),
          "gate record FXGT1 decode uses fixed legacy mask");

    memcpy(bad, record, sizeof(bad));
    bad[12] ^= 0x01u;
    check(cfgmenu_gate_record_decode(bad, sizeof(bad), &sentinel) == -1 &&
              sentinel.master_on == 7u &&
              sentinel.enabled_mask == UINT64_C(0xdeadbeef),
          "gate record decode failure preserves output");
    check(cfgmenu_gate_record_encode(NULL, 1, 0u) == -1 &&
              cfgmenu_gate_record_decode(NULL, sizeof(record), &config) == -1 &&
              cfgmenu_gate_record_decode(record, 23u, &config) == -1 &&
              cfgmenu_gate_record_decode(record, sizeof(record), NULL) == -1,
          "gate record codec validation");

    {
        const char text[] =
            "master=0\ngyro_gcsv=1\nunknown=1\nbattery_guard=0\ncfgmenu=1";
        check(cfgmenu_modules_cfg_parse(text, sizeof(text) - 1u, slots,
                                        sizeof(slots) / sizeof(slots[0]),
                                        &config) == 0 &&
                  config.master_on == 0u &&
                  config.enabled_mask ==
                      ((UINT64_C(1) << 4) | (UINT64_C(1) << 1)),
              "modules cfg fallback parses master and ids");
    }
    {
        const char text[] = "gyro_gcsv=1\n";
        check(cfgmenu_modules_cfg_parse(text, sizeof(text) - 1u, slots,
                                        sizeof(slots) / sizeof(slots[0]),
                                        &config) == 0 &&
                  config.master_on == 1u &&
                  config.enabled_mask == (UINT64_C(1) << 4),
              "modules cfg fallback defaults master on");
    }
    check(cfgmenu_modules_cfg_parse(NULL, 0u, slots, 1u, &config) == -1 &&
              cfgmenu_modules_cfg_parse("", 0u, NULL, 1u, &config) == -1 &&
              cfgmenu_modules_cfg_parse("", 0u, slots, 0u, NULL) == -1,
          "modules cfg fallback validation");
}

int main(void)
{
    test_fxmc();
    test_registration();
    test_boot();
    test_master_arm_rollback();
    test_feature_changes();
    test_factory_dispatch_permissions();
    test_fxmc_gate_roundtrip();
    test_gate_policy_and_records();
    printf("SUMMARY %u PASS %u FAIL\n", passed_cases, failed_cases);
    return failed_cases == 0u ? 0 : 1;
}
