#ifndef M6GA_BLACKLEVEL_POLICY_H
#define M6GA_BLACKLEVEL_POLICY_H

/*
 * Pure black-level fast/slow settling policy extracted from the Fenestra
 * C2.01 Port. Callers read observed state, invoke the stock hook, then pass
 * that state and result here for the send decision. No device pointers or
 * firmware addresses cross this boundary.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLACKLEVEL_MODE_FIRST 8u
#define BLACKLEVEL_MODE_LAST 16u
#define BLACKLEVEL_FRAME_BYTES 4u
#define BLACKLEVEL_LENS_WORD 4u

typedef struct {
    uint32_t mode;
    uint32_t inhibit;
    uint32_t aux;
} blacklevel_context_t;

typedef enum {
    BLACKLEVEL_SEND_NONE = 0,
    BLACKLEVEL_SEND_FAST,
    BLACKLEVEL_SEND_SLOW,
} blacklevel_send_t;

int blacklevel_mode_ok(const blacklevel_context_t *ctx);

blacklevel_send_t blacklevel_gain_action(int enabled,
                                         uint32_t stock_result);

blacklevel_send_t blacklevel_publish_action(
    int enabled, uint32_t stock_result, uint32_t selector, uint32_t flags,
    const blacklevel_context_t *ctx, uint32_t step, uint32_t skip);

blacklevel_send_t blacklevel_pass_action(
    int enabled, uint32_t stock_result, uint32_t step_before,
    uint32_t step_after, const blacklevel_context_t *ctx);

blacklevel_send_t blacklevel_start_action(
    int enabled, uint32_t stock_result, const blacklevel_context_t *ctx);

blacklevel_send_t blacklevel_capture_action(
    int enabled, uint32_t stock_result, const blacklevel_context_t *ctx,
    int stills_opt_in);

int blacklevel_packet_bytes(blacklevel_send_t action,
                            uint8_t out[BLACKLEVEL_FRAME_BYTES]);

#ifdef __cplusplus
}
#endif

#endif
