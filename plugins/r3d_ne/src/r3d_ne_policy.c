#include "r3d_ne_policy.h"

_Static_assert(sizeof(r3d_ne_set_t) == 16u, "camera.video.r3d_ne SET ABI");
_Static_assert(sizeof(r3d_ne_status_t) == 24u, "camera.video.r3d_ne STATUS ABI");

static void put_u32_le(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)(value & 0xffu);
    dst[1] = (uint8_t)((value >> 8) & 0xffu);
    dst[2] = (uint8_t)((value >> 16) & 0xffu);
    dst[3] = (uint8_t)((value >> 24) & 0xffu);
}

static uint32_t get_u32_le(const uint8_t *src)
{
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
}

static uint32_t config_checksum(uint32_t value0, uint32_t value1)
{
    return R3D_NE_CONFIG_MAGIC ^ 1u ^ value0 ^ value1 ^ UINT32_C(0xa5c35a3c);
}

int r3d_ne_mode_usable(uint32_t mode_id)
{
    return mode_id <= R3D_NE_FILE_TYPE_NRAW;
}

int r3d_ne_status_enabled(const r3d_ne_status_t *status)
{
    return status && (status->flags & R3D_NE_FLAG_READY) && status->state == R3D_NE_STATE_ARMED &&
           status->enabled == 1u && status->mode_id == R3D_NE_FILE_TYPE_NRAW;
}

r3d_ne_result_t r3d_ne_clear_result(int gate_state_error, int gate_failed)
{
    if (gate_state_error) return R3D_NE_RESULT_BUSY;
    if (gate_failed) return R3D_NE_RESULT_IO;
    return R3D_NE_RESULT_OK;
}

r3d_ne_result_t r3d_ne_set_check(const r3d_ne_set_t *set, uint32_t bytes,
                                 uint32_t revision, int item51_busy, int armed)
{
    if (!set || bytes != sizeof(r3d_ne_set_t) || set->flags || set->enabled > 1u) return R3D_NE_RESULT_ARGUMENT;
    if (set->expected_revision != revision || !set->enabled ||
        set->mode_selector != R3D_NE_REQUEST_SELECT)
        return R3D_NE_RESULT_STALE;
    if (item51_busy) return R3D_NE_RESULT_BUSY;
    if (!armed) return R3D_NE_RESULT_CAPABILITY;
    return R3D_NE_RESULT_OK;
}

int r3d_ne_open_should_retry(r3d_ne_result_t result, uint32_t binding_value)
{
    return result == R3D_NE_RESULT_CAPABILITY && binding_value == 0u;
}

r3d_ne_action_t r3d_ne_plan_action(int enable, uint32_t revision,
                                   uint32_t mode_id, r3d_ne_set_t *set)
{
    if (!enable) return R3D_NE_ACTION_CLEAR;
    if (!set) return R3D_NE_ACTION_NONE;
    if (!r3d_ne_mode_usable(mode_id)) return R3D_NE_ACTION_INVALID_MODE;
    /* STATUS reports the current file type. SET uses the logical R3D selector. */
    set->expected_revision = revision;
    set->enabled = 1u;
    set->mode_selector = R3D_NE_REQUEST_SELECT;
    set->flags = 0u;
    return R3D_NE_ACTION_SET;
}

r3d_ne_option_action_t r3d_ne_option_action(uint32_t value,
                                            uint32_t current_enabled,
                                            uint32_t mode_id)
{
    if (value > 1u) return R3D_NE_OPTION_REFRESH;
    if (value == (current_enabled ? 1u : 0u)) return R3D_NE_OPTION_REFRESH;
    if (value && !r3d_ne_mode_usable(mode_id))
        return R3D_NE_OPTION_MODE_UNAVAILABLE;
    return R3D_NE_OPTION_APPLY;
}

r3d_ne_restore_action_t r3d_ne_restore_action(int loaded, uint32_t cfg_value0,
                                              uint32_t current_enabled,
                                              uint32_t mode_id)
{
    if (!loaded || cfg_value0 > 1u) return R3D_NE_RESTORE_IGNORE;
    if (cfg_value0 == (current_enabled ? 1u : 0u)) return R3D_NE_RESTORE_IGNORE;
    if (cfg_value0 && !r3d_ne_mode_usable(mode_id))
        return R3D_NE_RESTORE_MODE_UNAVAILABLE;
    return R3D_NE_RESTORE_APPLY;
}

int r3d_ne_retry_busy(uint32_t *attempts)
{
    if (!attempts || *attempts >= R3D_NE_BUSY_RETRY_LIMIT) return 0;
    ++*attempts;
    return 1;
}

void r3d_ne_config_encode(uint32_t value0, uint32_t value1,
                          uint8_t out[R3D_NE_CONFIG_BYTES])
{
    if (!out) return;
    put_u32_le(out + 0u, R3D_NE_CONFIG_MAGIC);
    put_u32_le(out + 4u, 1u);
    put_u32_le(out + 8u, value0);
    put_u32_le(out + 12u, value1);
    put_u32_le(out + 16u, config_checksum(value0, value1));
}

int r3d_ne_config_decode(const uint8_t in[R3D_NE_CONFIG_BYTES],
                         uint32_t *value0, uint32_t *value1)
{
    if (!in) return 0;
    uint32_t magic = get_u32_le(in + 0u);
    uint32_t version = get_u32_le(in + 4u);
    uint32_t a = get_u32_le(in + 8u);
    uint32_t b = get_u32_le(in + 12u);
    uint32_t checksum = get_u32_le(in + 16u);
    if (magic != R3D_NE_CONFIG_MAGIC || version != 1u ||
        checksum != config_checksum(a, b))
        return 0;
    if (value0) *value0 = a;
    if (value1) *value1 = b;
    return 1;
}
