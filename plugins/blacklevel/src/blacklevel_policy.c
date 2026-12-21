#include "blacklevel_policy.h"

#include <stddef.h>

int blacklevel_mode_ok(const blacklevel_context_t *ctx)
{
    return ctx && ctx->mode >= BLACKLEVEL_MODE_FIRST &&
           ctx->mode <= BLACKLEVEL_MODE_LAST && ctx->inhibit == 0u;
}

blacklevel_send_t blacklevel_gain_action(int enabled, uint32_t stock_result)
{
    return enabled && stock_result == 0u ? BLACKLEVEL_SEND_FAST
                                         : BLACKLEVEL_SEND_NONE;
}

blacklevel_send_t blacklevel_publish_action(
    int enabled, uint32_t stock_result, uint32_t selector, uint32_t flags,
    const blacklevel_context_t *ctx, uint32_t step, uint32_t skip)
{
    if (!enabled || stock_result != 0u || selector != 1u ||
        (flags & 4u) != 0u || !blacklevel_mode_ok(ctx) || step == 2u ||
        (skip & 1u) != 0u || ctx->aux == 1u)
        return BLACKLEVEL_SEND_NONE;
    return BLACKLEVEL_SEND_SLOW;
}

blacklevel_send_t blacklevel_pass_action(
    int enabled, uint32_t stock_result, uint32_t step_before,
    uint32_t step_after, const blacklevel_context_t *ctx)
{
    if (!enabled || stock_result != 0u || step_before != 2u ||
        step_after != 0u || !blacklevel_mode_ok(ctx))
        return BLACKLEVEL_SEND_NONE;
    return BLACKLEVEL_SEND_SLOW;
}

blacklevel_send_t blacklevel_start_action(
    int enabled, uint32_t stock_result, const blacklevel_context_t *ctx)
{
    if (!enabled || stock_result != 0u || !blacklevel_mode_ok(ctx))
        return BLACKLEVEL_SEND_NONE;
    return BLACKLEVEL_SEND_SLOW;
}

blacklevel_send_t blacklevel_capture_action(
    int enabled, uint32_t stock_result, const blacklevel_context_t *ctx,
    int stills_opt_in)
{
    if (!enabled || stock_result != 0u || !ctx || !stills_opt_in)
        return BLACKLEVEL_SEND_NONE;
    if (ctx->mode < BLACKLEVEL_MODE_FIRST ||
        ctx->mode > BLACKLEVEL_MODE_LAST)
        return BLACKLEVEL_SEND_NONE;
    return BLACKLEVEL_SEND_SLOW;
}

int blacklevel_packet_bytes(blacklevel_send_t action,
                            uint8_t out[BLACKLEVEL_FRAME_BYTES])
{
    static const uint8_t fast[BLACKLEVEL_FRAME_BYTES] = {
        0x81u, 0x28u, 0x30u, 0x08u,
    };
    static const uint8_t slow[BLACKLEVEL_FRAME_BYTES] = {
        0x81u, 0x28u, 0x30u, 0x01u,
    };
    const uint8_t *bytes = NULL;

    if (action == BLACKLEVEL_SEND_FAST)
        bytes = fast;
    else if (action == BLACKLEVEL_SEND_SLOW)
        bytes = slow;
    if (!bytes || !out)
        return 0;

    for (uint32_t i = 0u; i < BLACKLEVEL_FRAME_BYTES; ++i)
        out[i] = bytes[i];
    return 1;
}
