#include "blacklevel_policy.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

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

static void check_send(const char *name, blacklevel_send_t actual,
                       blacklevel_send_t expected)
{
    check_true(name, actual == expected);
}

static blacklevel_context_t context(uint32_t mode, uint32_t inhibit,
                                    uint32_t aux)
{
    blacklevel_context_t ctx = {mode, inhibit, aux};
    return ctx;
}

int main(void)
{
    const blacklevel_context_t good = context(14u, 0u, 0u);
    const blacklevel_context_t prohibited = context(14u, 1u, 0u);
    const blacklevel_context_t aux_blocked = context(14u, 0u, 1u);
    const blacklevel_context_t edge_low = context(8u, 0u, 2u);
    const blacklevel_context_t edge_high = context(16u, 0u, 1u);
    const blacklevel_context_t low = context(7u, 0u, 0u);
    const blacklevel_context_t high = context(17u, 0u, 0u);
    uint8_t out[8] = {0xAAu, 0xAAu, 0xAAu, 0xAAu,
                      0xAAu, 0xAAu, 0xAAu, 0xAAu};

    check_true("constants: mode range, frame bytes and lens word",
               BLACKLEVEL_MODE_FIRST == 8u &&
               BLACKLEVEL_MODE_LAST == 16u &&
               BLACKLEVEL_FRAME_BYTES == 4u &&
               BLACKLEVEL_LENS_WORD == 4u);
    check_true("packet fast bytes and no trailing write",
               blacklevel_packet_bytes(BLACKLEVEL_SEND_FAST, out) == 1 &&
               out[0] == 0x81u && out[1] == 0x28u &&
               out[2] == 0x30u && out[3] == 0x08u &&
               out[4] == 0xAAu);
    check_true("packet slow bytes",
               blacklevel_packet_bytes(BLACKLEVEL_SEND_SLOW, out) == 1 &&
               out[0] == 0x81u && out[1] == 0x28u &&
               out[2] == 0x30u && out[3] == 0x01u);
    check_true("packet none, unknown and null are rejected",
               blacklevel_packet_bytes(BLACKLEVEL_SEND_NONE, out) == 0 &&
               blacklevel_packet_bytes((blacklevel_send_t)99, out) == 0 &&
               blacklevel_packet_bytes(BLACKLEVEL_SEND_FAST, NULL) == 0);

    check_true("mode accepts inclusive 8..16 without inhibit",
               blacklevel_mode_ok(&edge_low) &&
               blacklevel_mode_ok(&good) &&
               blacklevel_mode_ok(&edge_high));
    check_true("mode rejects null, out of range and inhibit",
               !blacklevel_mode_ok(NULL) &&
               !blacklevel_mode_ok(&low) &&
               !blacklevel_mode_ok(&high) &&
               !blacklevel_mode_ok(&prohibited));

    check_send("gain disabled sends nothing",
               blacklevel_gain_action(0, 0u), BLACKLEVEL_SEND_NONE);
    check_send("gain stock failure sends nothing",
               blacklevel_gain_action(1, 5u), BLACKLEVEL_SEND_NONE);
    check_send("gain enabled stock success sends fast",
               blacklevel_gain_action(1, 0u), BLACKLEVEL_SEND_FAST);

    check_send("publish eligible sends slow",
               blacklevel_publish_action(1, 0u, 1u, 0u, &good, 1u, 2u),
               BLACKLEVEL_SEND_SLOW);
    check_send("publish stock failure sends nothing",
               blacklevel_publish_action(1, 3u, 1u, 0u, &good, 1u, 0u),
               BLACKLEVEL_SEND_NONE);
    check_send("publish disabled sends nothing",
               blacklevel_publish_action(0, 0u, 1u, 0u, &good, 1u, 0u),
               BLACKLEVEL_SEND_NONE);
    check_send("publish wrong selector sends nothing",
               blacklevel_publish_action(1, 0u, 2u, 0u, &good, 1u, 0u),
               BLACKLEVEL_SEND_NONE);
    check_true("publish flag bit 2 blocks but other flags pass",
               blacklevel_publish_action(1, 0u, 1u, 4u, &good, 1u, 0u) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_publish_action(1, 0u, 1u, 1u, &good, 1u, 0u) ==
                   BLACKLEVEL_SEND_SLOW);
    check_send("publish null context sends nothing",
               blacklevel_publish_action(1, 0u, 1u, 0u, NULL, 1u, 0u),
               BLACKLEVEL_SEND_NONE);
    check_true("publish requires valid mode and inhibited context blocks",
               blacklevel_publish_action(1, 0u, 1u, 0u, &low, 1u, 0u) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_publish_action(1, 0u, 1u, 0u, &prohibited, 1u, 0u) ==
                   BLACKLEVEL_SEND_NONE);
    check_true("publish step 2 or skip low bit blocks",
               blacklevel_publish_action(1, 0u, 1u, 0u, &good, 2u, 0u) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_publish_action(1, 0u, 1u, 0u, &good, 1u, 1u) ==
                   BLACKLEVEL_SEND_NONE);
    check_true("publish aux field 1 blocks and other values pass",
               blacklevel_publish_action(1, 0u, 1u, 0u, &aux_blocked,
                                         1u, 0u) == BLACKLEVEL_SEND_NONE &&
               blacklevel_publish_action(1, 0u, 1u, 0u, &edge_low, 1u, 0u) ==
                   BLACKLEVEL_SEND_SLOW);

    check_send("pass 2 to 0 sends slow",
               blacklevel_pass_action(1, 0u, 2u, 0u, &good),
               BLACKLEVEL_SEND_SLOW);
    check_true("pass stock failure or disabled sends nothing",
               blacklevel_pass_action(1, 1u, 2u, 0u, &good) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_pass_action(0, 0u, 2u, 0u, &good) ==
                   BLACKLEVEL_SEND_NONE);
    check_true("pass requires exact 2 to 0 transition",
               blacklevel_pass_action(1, 0u, 1u, 0u, &good) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_pass_action(1, 0u, 2u, 1u, &good) ==
                   BLACKLEVEL_SEND_NONE);
    check_true("pass requires valid mode and inhibit clear",
               blacklevel_pass_action(1, 0u, 2u, 0u, NULL) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_pass_action(1, 0u, 2u, 0u, &low) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_pass_action(1, 0u, 2u, 0u, &prohibited) ==
                   BLACKLEVEL_SEND_NONE);

    check_send("start enabled stock success and mode valid sends slow",
               blacklevel_start_action(1, 0u, &edge_low),
               BLACKLEVEL_SEND_SLOW);
    check_true("start stock failure or disabled sends nothing",
               blacklevel_start_action(1, 2u, &good) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_start_action(0, 0u, &good) ==
                   BLACKLEVEL_SEND_NONE);
    check_true("start rejects null, out-of-range and inhibit",
               blacklevel_start_action(1, 0u, NULL) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_start_action(1, 0u, &low) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_start_action(1, 0u, &prohibited) ==
                   BLACKLEVEL_SEND_NONE);

    check_send("capture explicit stills opt-in sends slow",
               blacklevel_capture_action(1, 0u, &good, 1),
               BLACKLEVEL_SEND_SLOW);
    check_send("capture default-off stills sends nothing",
               blacklevel_capture_action(1, 0u, &good, 0),
               BLACKLEVEL_SEND_NONE);
    check_true("capture stock failure or disabled sends nothing",
               blacklevel_capture_action(1, 1u, &good, 1) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_capture_action(0, 0u, &good, 1) ==
                   BLACKLEVEL_SEND_NONE);
    check_send("capture null context sends nothing",
               blacklevel_capture_action(1, 0u, NULL, 1),
               BLACKLEVEL_SEND_NONE);
    check_true("capture accepts inclusive mode boundaries",
               blacklevel_capture_action(1, 0u, &edge_low, 1) ==
                   BLACKLEVEL_SEND_SLOW &&
               blacklevel_capture_action(1, 0u, &edge_high, 1) ==
                   BLACKLEVEL_SEND_SLOW);
    check_true("capture rejects out-of-range modes",
               blacklevel_capture_action(1, 0u, &low, 1) ==
                   BLACKLEVEL_SEND_NONE &&
               blacklevel_capture_action(1, 0u, &high, 1) ==
                   BLACKLEVEL_SEND_NONE);
    check_send("capture preserves source behavior of ignoring inhibit",
               blacklevel_capture_action(1, 0u, &prohibited, 1),
               BLACKLEVEL_SEND_SLOW);

    printf("SUMMARY %d/%d passed\n", total - failed, total);
    return failed == 0 ? 0 : 1;
}
