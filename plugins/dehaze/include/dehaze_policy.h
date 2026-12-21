#ifndef M6GA_DEHAZE_POLICY_H
#define M6GA_DEHAZE_POLICY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Feature metadata and service bindings. No firmware addresses. */
#define DEHAZE_FEATURE_ID          "dehaze"
#define DEHAZE_BINDING             "z63.dehaze"
#define DEHAZE_GATE_BINDING        "z63.gate"
#define DEHAZE_MENU_BINDING        "z63.menu"
#define DEHAZE_PICTURE_CONTROL_KEY UINT32_C(0x05000590)
#define DEHAZE_ROUTE_NAME          "picture_control"

#define DEHAZE_STRENGTH_OFF        0u
#define DEHAZE_STRENGTH_LOW        1u
#define DEHAZE_STRENGTH_MEDIUM     2u
#define DEHAZE_STRENGTH_HIGH       3u
#define DEHAZE_STRENGTH_COUNT      4u

/* Numerically identical to FxResult in fenestra.h (ABI 1). */
typedef enum {
    DEHAZE_OK = 0,
    DEHAZE_ARGUMENT,
    DEHAZE_STATE,
    DEHAZE_CAPABILITY,
    DEHAZE_BUDGET,
    DEHAZE_BUSY,
    DEHAZE_STALE,
    DEHAZE_TIMEOUT,
    DEHAZE_IO,
    DEHAZE_BOUNDS,
    DEHAZE_INTEGRITY,
    DEHAZE_CLOSE,
    DEHAZE_EMPTY,
    DEHAZE_INTERRUPTED
} dehaze_result_t;

/* Caller-owned state; the adapter serializes access. */
typedef struct {
    int preimage_checked;
    int preimage_ok;
    int setting_preimage_ok;
    uint32_t original_value;
    uint32_t applied_value;
    uint32_t strength;
    int active;
    dehaze_result_t last_error;
} dehaze_state_t;

#define DEHAZE_STATE_INITIALIZER \
    { 0, 0, 0, 0u, 0u, DEHAZE_STRENGTH_OFF, 0, DEHAZE_CAPABILITY }

void dehaze_reset(dehaze_state_t *state);

/* Route B maps strength levels directly to the stock selector value. */
uint32_t dehaze_selector_value(uint32_t strength);

/* Setter must return exactly 1; readback failure is an integrity failure. */
dehaze_result_t dehaze_verify_write(uint32_t set_result, uint32_t readback,
                                    uint32_t expected);

int dehaze_allowed(int port_valid, int gate_allowed);
const char *dehaze_route(void);
int dehaze_preimage_status(const dehaze_state_t *state);
uint32_t dehaze_strength_of(const dehaze_state_t *state);

typedef struct {
    int preimage_available;
    dehaze_result_t preimage_result;
    int setting_preimage_ok;
    uint32_t current_value;
} dehaze_arm_inputs_t;

/*
 * Arm sequence:
 *   r = dehaze_arm_prepare(&state, &inputs);
 *   if (r == DEHAZE_OK) {
 *       w = verify write of selector LOW;
 *       if (w != DEHAZE_OK) best-effort restore state.original_value;
 *   } else {
 *       w = r;
 *   }
 *   dehaze_arm_finish(&state, w);
 */
dehaze_result_t dehaze_arm_prepare(dehaze_state_t *state,
                                   const dehaze_arm_inputs_t *inputs);
void dehaze_arm_finish(dehaze_state_t *state, dehaze_result_t write_result);

/*
 * Select sequence:
 *   if (dehaze_select_check(&state, port_valid, strength, live_preimage) ==
 *       DEHAZE_OK) {
 *       previous = state.applied_value;
 *       w = verify write of dehaze_selector_value(strength);
 *       if (w != DEHAZE_OK) best-effort restore previous;
 *       dehaze_select_finish(&state, strength, w);
 *   }
 */
dehaze_result_t dehaze_select_check(dehaze_state_t *state, int port_valid,
                                    uint32_t strength,
                                    int setting_preimage_ok);
void dehaze_select_finish(dehaze_state_t *state, uint32_t strength,
                          dehaze_result_t write_result);

/*
 * Rollback sequence:
 *   if (state.active && dehaze_rollback_check(&state, port_valid,
 *                                             live_preimage) == DEHAZE_OK) {
 *       w = verify write of state.original_value;
 *       dehaze_rollback_finish(&state, w);
 *   }
 */
dehaze_result_t dehaze_rollback_check(dehaze_state_t *state, int port_valid,
                                      int setting_preimage_ok);
void dehaze_rollback_finish(dehaze_state_t *state,
                            dehaze_result_t write_result);

typedef enum {
    DEHAZE_MENU_ENABLE_FEATURE = 0,
    DEHAZE_MENU_SELECT_STRENGTH,
    DEHAZE_MENU_DISABLE_FEATURE
} dehaze_menu_action_t;

typedef struct {
    dehaze_menu_action_t action;
    uint32_t strength;
} dehaze_menu_plan_t;

dehaze_menu_plan_t dehaze_menu_plan(int feature_enabled,
                                    uint32_t current_strength);
uint32_t dehaze_menu_strength(int feature_enabled, uint32_t current_strength);

void dehaze_diag(const dehaze_state_t *state, int *preimage, int *provider,
                 int *error, uint32_t *strength, const char **route);

#ifdef __cplusplus
}
#endif

#endif
