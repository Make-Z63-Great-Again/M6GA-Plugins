#ifndef M6GA_R3D_NE_POLICY_H
#define M6GA_R3D_NE_POLICY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Service, menu, naming and card-config identifiers. No firmware addresses. */
#define R3D_NE_BINDING              "camera.video.r3d_ne"
#define R3D_NE_BINDING_VERSION      1u
#define R3D_NE_CONFIG_PATH          "A:/DCIM/100NCZ63/b_r3d.cfg"
#define R3D_NE_CONFIG_MAGIC         UINT32_C(0x52334431)
#define R3D_NE_CONFIG_BYTES         20u
#define R3D_NE_OPEN_RETRY_MS        5000u
#define R3D_NE_BUSY_RETRY_LIMIT     16u
#define R3D_NE_MODE_INVALID         UINT32_MAX
#define R3D_NE_NAME_TEXT            "R3D NE"
#define R3D_NE_DCF_TEXT             "R3D"

enum {
    R3D_NE_FILE_TYPE_NRAW = 6u,
    R3D_NE_FILE_TYPE_NEV = 7u,
    R3D_NE_DCF_TYPE_STOCK_MAX = 12u,
    R3D_NE_DCF_TYPE_R3D = 13u,
    R3D_NE_NAME_COUNT = 8u,
    R3D_NE_DESC_ID = 5u,
    R3D_NE_DESC_COUNT = 2u,
    R3D_NE_SERVICE_STATUS = 0u,
    R3D_NE_SERVICE_SET = 1u,
    R3D_NE_SERVICE_CLEAR = 2u,
};

enum {
    R3D_NE_FLAG_BUSY = 1u,
    R3D_NE_FLAG_READY = 2u,
};

typedef enum {
    R3D_NE_RESULT_OK = 0,
    R3D_NE_RESULT_ARGUMENT,
    R3D_NE_RESULT_STATE,
    R3D_NE_RESULT_CAPABILITY,
    R3D_NE_RESULT_BUSY,
    R3D_NE_RESULT_STALE,
    R3D_NE_RESULT_IO,
} r3d_ne_result_t;

typedef enum {
    R3D_NE_STATE_FOREIGN = -1,
    R3D_NE_STATE_STOCK = 0,
    R3D_NE_STATE_CAVE = 1,
    R3D_NE_STATE_ARMED = 2,
} r3d_ne_state_t;

typedef struct {
    int sites_all_stock;
    int sites_all_target;
    int cave_all_zero;
    int cave_all_expected;
} r3d_ne_observation_t;

typedef enum {
    R3D_NE_PLAN_REFUSE = 0,
    R3D_NE_PLAN_NOOP,
    R3D_NE_PLAN_ENABLE,
    R3D_NE_PLAN_DISABLE,
} r3d_ne_plan_t;

/* Port hook decisions: semantics only, register/address encoding stays in Port. */
typedef enum {
    R3D_NE_TENC_STOCK_FALLBACK = 0,
    R3D_NE_TENC_NRAW_CONTINUE,
    R3D_NE_TENC_R3D_RETURN_2,
} r3d_ne_tenc_action_t;

r3d_ne_tenc_action_t r3d_ne_tenc_action(uint32_t format);
uint32_t r3d_ne_ne_name_selector(uint32_t format, uint32_t stock_selector);
uint32_t r3d_ne_ne_flag_selector(uint32_t format, uint32_t stock_flag);

typedef enum {
    R3D_NE_DCF_NAME_NONE = 0,
    R3D_NE_DCF_NAME_STOCK_JOIN,
    R3D_NE_DCF_NAME_R3D,
} r3d_ne_dcf_action_t;

r3d_ne_dcf_action_t r3d_ne_dcf_action(uint32_t dcf_type);

typedef enum {
    R3D_NE_SVC_STOCK = 0,
    R3D_NE_SVC_ZERO_PATH,
    R3D_NE_SVC_THREE_PATH,
} r3d_ne_service_route_t;

r3d_ne_service_route_t r3d_ne_service_route(uint32_t selector);
uint32_t r3d_ne_container_rewrite(uint32_t selector, uint32_t stock_value);
int r3d_ne_select_nr3d_template(uint32_t mode);

typedef enum {
    R3D_NE_FOURCC_OTHER = 0,
    R3D_NE_FOURCC_NRAW,
    R3D_NE_FOURCC_NR3D,
} r3d_ne_fourcc_t;

r3d_ne_fourcc_t r3d_ne_fourcc_kind(const uint8_t tag[4]);

/* Camera N-RAW template blob: magic at offset 4 ("NRAW" -> "NR3D"). */
int r3d_ne_rewrite_template_magic(uint8_t *template_bytes, size_t bytes);

/* Site/cave observation and fail-closed transition planning. */
void r3d_ne_observe_status(int32_t state, r3d_ne_observation_t *out);
r3d_ne_state_t r3d_ne_classify_state(const r3d_ne_observation_t *obs);
r3d_ne_plan_t r3d_ne_apply_plan(const r3d_ne_observation_t *obs, int enable);

/* camera.video.r3d_ne wire layouts (little-endian ABI fields). */
typedef struct {
    uint32_t expected_revision;
    uint32_t enabled;
    uint32_t mode_selector;
    uint32_t flags;
} r3d_ne_set_t;

typedef struct {
    uint32_t revision;
    uint32_t state;
    uint32_t enabled;
    uint32_t mode_id;
    uint32_t last_result;
    uint32_t flags;
} r3d_ne_status_t;

int r3d_ne_mode_usable(uint32_t mode_id);
void r3d_ne_fill_status(r3d_ne_status_t *out, uint32_t revision,
                        r3d_ne_state_t state, uint32_t file_type,
                        uint32_t last_result);
void r3d_ne_fill_clear_status(r3d_ne_status_t *out, uint32_t revision,
                              r3d_ne_state_t state, int armed,
                              uint32_t restored_type, uint32_t last_result);
r3d_ne_result_t r3d_ne_clear_result(int gate_state_error, int gate_failed);
r3d_ne_result_t r3d_ne_set_check(const r3d_ne_set_t *set, uint32_t bytes,
                                 uint32_t revision, int item51_busy, int armed);
r3d_ne_result_t r3d_ne_set_verify(int write_ok, uint32_t readback,
                                  uint32_t expected);
int r3d_ne_open_should_retry(r3d_ne_result_t result, uint32_t binding_value);

/* wlm-src/r3d_ne.c menu, restore, retry and verification policy. */
typedef enum {
    R3D_NE_ACTION_NONE = 0,
    R3D_NE_ACTION_CLEAR,
    R3D_NE_ACTION_SET,
    R3D_NE_ACTION_INVALID_MODE,
} r3d_ne_action_t;

r3d_ne_action_t r3d_ne_plan_action(int enable, uint32_t revision,
                                   uint32_t mode_id, r3d_ne_set_t *set);

typedef enum {
    R3D_NE_OPTION_REFRESH = 0,
    R3D_NE_OPTION_APPLY,
    R3D_NE_OPTION_MODE_UNAVAILABLE,
} r3d_ne_option_action_t;

r3d_ne_option_action_t r3d_ne_option_action(uint32_t value,
                                            uint32_t current_enabled,
                                            uint32_t mode_id);

typedef enum {
    R3D_NE_RESTORE_IGNORE = 0,
    R3D_NE_RESTORE_APPLY,
    R3D_NE_RESTORE_MODE_UNAVAILABLE,
} r3d_ne_restore_action_t;

r3d_ne_restore_action_t r3d_ne_restore_action(int loaded, uint32_t cfg_value0,
                                              uint32_t current_enabled,
                                              uint32_t mode_id);
int r3d_ne_retry_busy(uint32_t *attempts);
int r3d_ne_apply_verified(uint32_t observed_enabled, uint32_t target_enabled);

/* 20-byte card config record: magic, version=1, value0, value1, checksum. */
void r3d_ne_config_encode(uint32_t value0, uint32_t value1,
                          uint8_t out[R3D_NE_CONFIG_BYTES]);
int r3d_ne_config_decode(const uint8_t in[R3D_NE_CONFIG_BYTES],
                         uint32_t *value0, uint32_t *value1);

#ifdef __cplusplus
}
#endif

#endif
