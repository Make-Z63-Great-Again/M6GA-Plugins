#ifndef M6GA_CFGMENU_SWITCH_POLICY_H
#define M6GA_CFGMENU_SWITCH_POLICY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CFGMENU_GATE_MAX_FEATURES 33u
#define CFGMENU_GATE_NO_SLOT UINT32_MAX

/*
 * Catalog registration slots used by the legacy GATE.CFG linkage rules.
 * Both bits may only be persisted together; legacy records always strip them.
 */
#define CFGMENU_GATE_DEBUG_BRIDGE_SLOT 21u
#define CFGMENU_GATE_CARD_WRITE_SLOT 30u

typedef enum {
    CFGMENU_CONFIG_NONE = 0,
    CFGMENU_CONFIG_GATE = 1,
    CFGMENU_CONFIG_MODULES_FALLBACK = 2,
    CFGMENU_CONFIG_INVALID = 3,
} cfgmenu_config_source_t;

#define CFGMENU_FEATURE_MENU_ROW (UINT32_C(1) << 0)
#define CFGMENU_FEATURE_DEFAULT_ON (UINT32_C(1) << 1)
#define CFGMENU_FEATURE_HIDDEN (UINT32_C(1) << 2)
#define CFGMENU_FEATURE_DEFAULT_OFF (UINT32_C(1) << 3)
#define CFGMENU_FEATURE_FLAGS_ALL \
    (CFGMENU_FEATURE_MENU_ROW | CFGMENU_FEATURE_DEFAULT_ON | \
     CFGMENU_FEATURE_HIDDEN | CFGMENU_FEATURE_DEFAULT_OFF)

enum {
    CFGMENU_GATE_OK = 0,
    CFGMENU_GATE_ERR_INVALID = -1,
    CFGMENU_GATE_ERR_DUPLICATE = -2,
    CFGMENU_GATE_ERR_FULL = -3,
    CFGMENU_GATE_ERR_NOT_FOUND = -4,
    CFGMENU_GATE_ERR_MENU = -5,
    CFGMENU_GATE_ERR_ARM = -6,
    CFGMENU_GATE_ERR_ROLLBACK = -7,
    CFGMENU_GATE_ERR_STORE = -8,
    CFGMENU_GATE_ERR_GATED = -9,
    CFGMENU_GATE_ERR_STATE = -10,
};

enum {
    CFGMENU_LOAD_ERROR = -1,
    CFGMENU_LOAD_MISSING = 0,
    CFGMENU_LOAD_OK = 1,
};

typedef enum {
    CFGMENU_FEATURE_ACTION_NONE = 0,
    CFGMENU_FEATURE_ACTION_ARM,
    CFGMENU_FEATURE_ACTION_DISABLE,
    CFGMENU_FEATURE_ACTION_NOT_FOUND,
    CFGMENU_FEATURE_ACTION_GATED,
    CFGMENU_FEATURE_ACTION_INVALID,
} cfgmenu_feature_action_t;

typedef struct {
    uint32_t id_code;
    const char *id;
    uint32_t flags;
} cfgmenu_feature_t;

typedef struct {
    cfgmenu_feature_t features[CFGMENU_GATE_MAX_FEATURES];
    uint32_t count;
    uint64_t enabled_mask;
    uint64_t armed_mask;
    uint64_t failed_arm_mask;
    uint64_t failed_rollback_mask;
    uint8_t master_on;
    uint8_t default_master_on;
    uint8_t initialized;
    uint8_t booted;
    int last_result;
} cfgmenu_gate_t;

typedef struct {
    uint64_t enabled_mask;
    uint8_t master_on;
    uint8_t rollback_all;
    uint8_t reset_all;
} cfgmenu_restore_plan_t;

typedef struct {
    uint8_t rollback;
    uint8_t reset;
    uint8_t default_enabled;
} cfgmenu_feature_reset_rule_t;

typedef struct {
    uint8_t rollback_all;
    uint8_t hide_rows;
    uint8_t clear_lut_runtime;
    uint8_t clear_debug_runtime;
} cfgmenu_master_linkage_t;

uint64_t cfgmenu_feature_bit(uint32_t slot);
int cfgmenu_feature_default_on(const cfgmenu_feature_t *feature);

int cfgmenu_gate_init(cfgmenu_gate_t *gate, int default_master_on);
int cfgmenu_gate_register(cfgmenu_gate_t *gate,
                          const cfgmenu_feature_t *feature);

uint32_t cfgmenu_gate_find_code(const cfgmenu_gate_t *gate, uint32_t id_code);
int cfgmenu_gate_find_id(const cfgmenu_gate_t *gate, const char *id);
uint64_t cfgmenu_gate_default_mask(const cfgmenu_gate_t *gate);
uint64_t cfgmenu_gate_eligible_mask(const cfgmenu_gate_t *gate);
uint64_t cfgmenu_gate_persist_mask(const cfgmenu_gate_t *gate);

int cfgmenu_gate_boot(cfgmenu_gate_t *gate, int load_state,
                      int stored_master_on, uint64_t stored_enabled_mask);
cfgmenu_feature_action_t cfgmenu_gate_feature_action(
    const cfgmenu_gate_t *gate, uint32_t id_code, int on);
int cfgmenu_gate_set_master(cfgmenu_gate_t *gate, int on);

/*
 * Applies a feature change. For ACTION_ARM, side_effect_ok is the Port arm
 * result; for ACTION_DISABLE, it is the rollback result. Failures stay closed.
 */
int cfgmenu_gate_set_feature(cfgmenu_gate_t *gate, uint32_t id_code, int on,
                             int side_effect_ok);
int cfgmenu_gate_record_arm(cfgmenu_gate_t *gate, uint32_t id_code, int ok);
int cfgmenu_gate_record_rollback(cfgmenu_gate_t *gate, uint32_t id_code,
                                 int ok);
int cfgmenu_gate_restore_factory(cfgmenu_gate_t *gate);

int cfgmenu_gate_dispatch_allowed(const cfgmenu_gate_t *gate, uint32_t slot,
                                  int row_bound, int row_visible);
int cfgmenu_gate_feature_enabled(const cfgmenu_gate_t *gate, uint32_t id_code);
int cfgmenu_gate_feature_allowed(const cfgmenu_gate_t *gate, const char *id);

/*
 * Remaining gate policy migrated from the Port:
 * - GATE.CFG is authoritative; MODULES.CFG is read only when GATE.CFG is
 *   absent. An unreadable or invalid GATE.CFG fails closed instead of
 *   falling back to MODULES.CFG.
 */
cfgmenu_config_source_t cfgmenu_gate_config_source(int gate_present,
                                                   int gate_valid,
                                                   int modules_present);

/* FXGT4 keeps the debug/write pair only when both bits are set; every legacy
 * record format (FXGT3/FXGT2/FXGT1) strips both bits on load. */
uint64_t cfgmenu_gate_developer_mode_mask(uint64_t enabled_mask, int legacy);

/* Restore-default plan: master off, default mask, rollback and reset all. */
int cfgmenu_gate_restore_defaults(const cfgmenu_gate_t *gate,
                                  cfgmenu_restore_plan_t *out);
int cfgmenu_gate_feature_reset_rule(const cfgmenu_gate_t *gate,
                                    uint32_t id_code,
                                    cfgmenu_feature_reset_rule_t *out);

/* Master-off linkage requirements reported to the Port runtime. */
int cfgmenu_gate_master_linkage(int on, cfgmenu_master_linkage_t *out);

/* LUT config restore gate: only master-on, LUT-enabled, not yet restored. */
int cfgmenu_gate_lut_restore_ready(int master_on, int lut_enabled,
                                    int already_restored);

#ifdef __cplusplus
}
#endif

#endif /* M6GA_CFGMENU_SWITCH_POLICY_H */
