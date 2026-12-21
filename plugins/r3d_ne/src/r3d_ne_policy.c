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

r3d_ne_tenc_action_t r3d_ne_tenc_action(uint32_t format)
{
    if (format == R3D_NE_FILE_TYPE_NEV) return R3D_NE_TENC_R3D_RETURN_2;
    if (format == R3D_NE_FILE_TYPE_NRAW) return R3D_NE_TENC_NRAW_CONTINUE;
    return R3D_NE_TENC_STOCK_FALLBACK;
}

uint32_t r3d_ne_ne_name_selector(uint32_t format, uint32_t stock_selector)
{
    return format == R3D_NE_FILE_TYPE_NEV ? R3D_NE_DCF_TYPE_R3D : stock_selector;
}

uint32_t r3d_ne_ne_flag_selector(uint32_t format, uint32_t stock_flag)
{
    return format == R3D_NE_FILE_TYPE_NEV ? 1u : stock_flag;
}

r3d_ne_dcf_action_t r3d_ne_dcf_action(uint32_t dcf_type)
{
    if (dcf_type == R3D_NE_DCF_TYPE_R3D) return R3D_NE_DCF_NAME_R3D;
    if (dcf_type > R3D_NE_DCF_TYPE_STOCK_MAX) return R3D_NE_DCF_NAME_STOCK_JOIN;
    return R3D_NE_DCF_NAME_NONE;
}

r3d_ne_service_route_t r3d_ne_service_route(uint32_t selector)
{
    if (selector == 3u) return R3D_NE_SVC_THREE_PATH;
    if (selector == 0u) return R3D_NE_SVC_ZERO_PATH;
    return R3D_NE_SVC_STOCK;
}

uint32_t r3d_ne_container_rewrite(uint32_t selector, uint32_t stock_value)
{
    return selector == 5u ? 0x17u : stock_value;
}

int r3d_ne_select_nr3d_template(uint32_t mode)
{
    return mode == 3u ? 1 : 0;
}

r3d_ne_fourcc_t r3d_ne_fourcc_kind(const uint8_t tag[4])
{
    if (!tag) return R3D_NE_FOURCC_OTHER;
    if (tag[0] == 'N' && tag[1] == 'R' && tag[2] == 'A' && tag[3] == 'W')
        return R3D_NE_FOURCC_NRAW;
    if (tag[0] == 'N' && tag[1] == 'R' && tag[2] == '3' && tag[3] == 'D')
        return R3D_NE_FOURCC_NR3D;
    return R3D_NE_FOURCC_OTHER;
}

int r3d_ne_rewrite_template_magic(uint8_t *template_bytes, size_t bytes)
{
    if (!template_bytes || bytes < 8u) return -1;
    const uint8_t *magic = template_bytes + 4u;
    if (magic[0] != 'N' || magic[1] != 'R' ||
        magic[2] != 'A' || magic[3] != 'W') return -1;
    template_bytes[6] = (uint8_t)'3';
    template_bytes[7] = (uint8_t)'D';
    return 0;
}

r3d_ne_state_t r3d_ne_classify_state(const r3d_ne_observation_t *obs)
{
    if (!obs) return R3D_NE_STATE_FOREIGN;
    if (obs->sites_all_stock && obs->sites_all_target) return R3D_NE_STATE_FOREIGN;
    if (!obs->sites_all_stock && !obs->sites_all_target) return R3D_NE_STATE_FOREIGN;
    if (obs->sites_all_stock)
        return obs->cave_all_zero ? R3D_NE_STATE_STOCK : R3D_NE_STATE_CAVE;
    return obs->cave_all_expected ? R3D_NE_STATE_ARMED : R3D_NE_STATE_FOREIGN;
}

void r3d_ne_observe_status(int32_t state, r3d_ne_observation_t *out)
{
    if (!out) return;
    *out = (r3d_ne_observation_t){0};
    if (state == R3D_NE_STATE_STOCK) {
        out->sites_all_stock = 1;
        out->cave_all_zero = 1;
    } else if (state == R3D_NE_STATE_CAVE) {
        out->sites_all_stock = 1;
    } else if (state == R3D_NE_STATE_ARMED) {
        out->sites_all_target = 1;
        out->cave_all_expected = 1;
    }
}

r3d_ne_plan_t r3d_ne_apply_plan(const r3d_ne_observation_t *obs, int enable)
{
    if (!obs) return R3D_NE_PLAN_REFUSE;
    if (obs->sites_all_stock && obs->sites_all_target) return R3D_NE_PLAN_REFUSE;
    if (!obs->sites_all_stock && !obs->sites_all_target) return R3D_NE_PLAN_REFUSE;

    if (enable) {
        if (obs->sites_all_stock && obs->cave_all_zero)
            return R3D_NE_PLAN_ENABLE;
        return R3D_NE_PLAN_REFUSE;
    }

    if (obs->sites_all_stock && obs->cave_all_zero) return R3D_NE_PLAN_NOOP;
    /* Never wipe a cave image that is neither zero nor the expected image. */
    if (!obs->cave_all_zero && !obs->cave_all_expected) return R3D_NE_PLAN_REFUSE;
    return R3D_NE_PLAN_DISABLE;
}

int r3d_ne_mode_usable(uint32_t mode_id)
{
    return mode_id != 0u && mode_id != R3D_NE_MODE_INVALID;
}

void r3d_ne_fill_status(r3d_ne_status_t *out, uint32_t revision,
                        r3d_ne_state_t state, uint32_t file_type,
                        uint32_t last_result)
{
    if (!out) return;
    out->revision = revision;
    out->state = state == R3D_NE_STATE_FOREIGN ? 0u : 1u;
    out->enabled = file_type == R3D_NE_FILE_TYPE_NEV ? 1u : 0u;
    out->mode_id = state == R3D_NE_STATE_ARMED ? R3D_NE_FILE_TYPE_NEV : file_type;
    out->last_result = last_result;
    out->flags = state == R3D_NE_STATE_STOCK ? 1u : 0u;
}

void r3d_ne_fill_clear_status(r3d_ne_status_t *out, uint32_t revision,
                              r3d_ne_state_t state, int armed,
                              uint32_t restored_type, uint32_t last_result)
{
    if (!out) return;
    out->revision = revision;
    out->state = state == R3D_NE_STATE_FOREIGN ? 0u : 1u;
    out->enabled = 0u;
    out->mode_id = armed ? R3D_NE_FILE_TYPE_NEV : restored_type;
    out->last_result = last_result;
    out->flags = state == R3D_NE_STATE_STOCK ? 1u : 0u;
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
    if (!set || bytes != sizeof(r3d_ne_set_t)) return R3D_NE_RESULT_ARGUMENT;
    if (set->expected_revision != revision || !set->enabled ||
        set->mode_selector != R3D_NE_FILE_TYPE_NEV)
        return R3D_NE_RESULT_STALE;
    if (item51_busy) return R3D_NE_RESULT_BUSY;
    if (!armed) return R3D_NE_RESULT_CAPABILITY;
    return R3D_NE_RESULT_OK;
}

r3d_ne_result_t r3d_ne_set_verify(int write_ok, uint32_t readback,
                                  uint32_t expected)
{
    return write_ok && readback == expected ? R3D_NE_RESULT_OK : R3D_NE_RESULT_IO;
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
    set->expected_revision = revision;
    set->enabled = 1u;
    set->mode_selector = mode_id;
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

int r3d_ne_apply_verified(uint32_t observed_enabled, uint32_t target_enabled)
{
    return (observed_enabled ? 1u : 0u) == target_enabled ? 1 : 0;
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
