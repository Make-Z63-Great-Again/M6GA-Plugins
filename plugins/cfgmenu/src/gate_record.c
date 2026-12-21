#include "cfgmenu_gate_record.h"
#include "cfgmenu_switch_policy.h"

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

static int magic_is(const uint8_t *raw, const char *magic, uint32_t bytes)
{
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint8_t expected = i < bytes ? (uint8_t)magic[i] : 0u;
        if (raw[i] != expected) {
            return 0;
        }
    }
    return 1;
}

int cfgmenu_gate_record_encode(uint8_t out[CFGMENU_GATE_RECORD_BYTES],
                               int master_on, uint64_t enabled_mask)
{
    if (!out) {
        return -1;
    }
    out[0] = (uint8_t)'F';
    out[1] = (uint8_t)'X';
    out[2] = (uint8_t)'G';
    out[3] = (uint8_t)'T';
    out[4] = (uint8_t)'4';
    out[5] = 0u;
    out[6] = 0u;
    out[7] = 0u;
    write_le32(out + 8u, master_on ? 1u : 0u);
    write_le32(out + 12u, (uint32_t)enabled_mask);
    write_le32(out + 16u, (uint32_t)(enabled_mask >> 32));
    write_le32(out + 20u, cfgmenu_crc32(out, 20u));
    return 0;
}

int cfgmenu_gate_record_decode(const uint8_t *raw, size_t bytes,
                               cfgmenu_fxmc_config_t *out)
{
    cfgmenu_fxmc_config_t decoded;
    int legacy;

    if (!raw || !out) {
        return -1;
    }
    if (bytes == CFGMENU_GATE_RECORD_BYTES) {
        if (magic_is(raw, "FXGT4\0\0", 8u)) {
            legacy = 0;
        } else if (magic_is(raw, "FXGT3\0\0", 8u)) {
            legacy = 1;
        } else {
            return -1;
        }
        if (cfgmenu_crc32(raw, 20u) != read_le32(raw + 20u)) {
            return -1;
        }
        decoded.master_on = read_le32(raw + 8u) != 0u ? 1u : 0u;
        decoded.enabled_mask = read_le64(raw + 12u);
        decoded.enabled_mask =
            cfgmenu_gate_developer_mode_mask(decoded.enabled_mask, legacy);
    } else if (bytes == CFGMENU_GATE_RECORD_V2_BYTES) {
        if (!magic_is(raw, "FXGT2\0\0", 8u) ||
            cfgmenu_crc32(raw, 16u) != read_le32(raw + 16u)) {
            return -1;
        }
        decoded.master_on = read_le32(raw + 8u) != 0u ? 1u : 0u;
        decoded.enabled_mask =
            cfgmenu_gate_developer_mode_mask((uint64_t)read_le32(raw + 12u), 1);
    } else if (bytes == CFGMENU_GATE_RECORD_V1_BYTES) {
        if (!magic_is(raw, "FXGT1\0\0", 8u) ||
            cfgmenu_crc32(raw, 12u) != read_le32(raw + 12u)) {
            return -1;
        }
        decoded.master_on = read_le32(raw + 8u) != 0u ? 1u : 0u;
        decoded.enabled_mask = cfgmenu_gate_developer_mode_mask(
            CFGMENU_GATE_LEGACY_DEFAULT_MASK, 1);
    } else {
        return -1;
    }
    *out = decoded;
    return 0;
}

static int key_equals(const char *key, size_t key_bytes, const char *id)
{
    size_t i = 0u;
    if (!id) {
        return 0;
    }
    while (i < key_bytes && id[i] && key[i] == id[i]) {
        ++i;
    }
    return i == key_bytes && id[i] == '\0';
}

int cfgmenu_modules_cfg_parse(const char *text, size_t bytes,
                              const cfgmenu_catalog_slot_t *slots,
                              size_t slot_count,
                              cfgmenu_fxmc_config_t *out)
{
    size_t pos = 0u;
    uint32_t master_on = 1u;
    uint64_t enabled_mask = 0u;

    if (!text || !out || (!slots && slot_count != 0u)) {
        return -1;
    }
    while (pos < bytes) {
        size_t line_start = pos;
        size_t line_end;
        size_t eq = line_start;
        uint8_t value;
        while (pos < bytes && text[pos] != '\n') {
            ++pos;
        }
        line_end = pos;
        if (pos < bytes) {
            ++pos;
        }
        while (eq < line_end && text[eq] != '=') {
            ++eq;
        }
        if (eq >= line_end || eq + 1u >= line_end) {
            continue;
        }
        value = (uint8_t)text[eq + 1u];
        if (key_equals(text + line_start, eq - line_start, "master")) {
            master_on = value == (uint8_t)'1' ? 1u : 0u;
            continue;
        }
        if (value != (uint8_t)'1') {
            continue;
        }
        for (size_t i = 0u; i < slot_count; ++i) {
            if (slots[i].slot < 64u &&
                key_equals(text + line_start, eq - line_start, slots[i].id)) {
                enabled_mask |= UINT64_C(1) << slots[i].slot;
                break;
            }
        }
    }
    out->master_on = master_on;
    out->enabled_mask = enabled_mask;
    return 0;
}
