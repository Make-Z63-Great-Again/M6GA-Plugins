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
#define R3D_NE_FLAG_READY           UINT32_C(2)
#define R3D_NE_CONFIG_MAGIC         UINT32_C(0x52334431)
#define R3D_NE_CONFIG_BYTES         20u
#define R3D_NE_OPEN_RETRY_MS        5000u
#define R3D_NE_BUSY_RETRY_LIMIT     16u
enum {
    R3D_NE_FILE_TYPE_NRAW = 6u,
    R3D_NE_REQUEST_SELECT = 7u,
    R3D_NE_STATE_ARMED = 2u,
    R3D_NE_SERVICE_STATUS = 0u,
    R3D_NE_SERVICE_SET = 1u,
    R3D_NE_SERVICE_CLEAR = 2u,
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
int r3d_ne_status_enabled(const r3d_ne_status_t *status);
r3d_ne_result_t r3d_ne_clear_result(int gate_state_error, int gate_failed);
r3d_ne_result_t r3d_ne_set_check(const r3d_ne_set_t *set, uint32_t bytes,
                                 uint32_t revision, int item51_busy, int armed);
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

/* 20-byte card config record: magic, version=1, value0, value1, checksum. */
void r3d_ne_config_encode(uint32_t value0, uint32_t value1,
                          uint8_t out[R3D_NE_CONFIG_BYTES]);
int r3d_ne_config_decode(const uint8_t in[R3D_NE_CONFIG_BYTES],
                         uint32_t *value0, uint32_t *value1);

#ifdef __cplusplus
}
#endif

#endif
