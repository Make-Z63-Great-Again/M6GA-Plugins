#include "cfgmenu_fxmc.h"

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

uint32_t cfgmenu_crc32(const uint8_t *data, size_t bytes)
{
    uint32_t crc = UINT32_MAX;
    if (!data && bytes != 0u) {
        return 0u;
    }
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= data[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1) ^
                  (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

int cfgmenu_fxmc_encode(const cfgmenu_fxmc_config_t *config,
                        uint8_t out[CFGMENU_FXMC_BYTES])
{
    if (!config || !out || config->master_on > 1u) {
        return -1;
    }
    out[0] = (uint8_t)'F';
    out[1] = (uint8_t)'X';
    out[2] = (uint8_t)'M';
    out[3] = (uint8_t)'C';
    write_le32(out + 4u, CFGMENU_FXMC_VERSION);
    write_le32(out + 8u, config->master_on);
    write_le32(out + 12u, (uint32_t)config->enabled_mask);
    write_le32(out + 16u, (uint32_t)(config->enabled_mask >> 32));
    write_le32(out + 20u, cfgmenu_crc32(out, 20u));
    return 0;
}

int cfgmenu_fxmc_decode(const uint8_t in[CFGMENU_FXMC_BYTES],
                        cfgmenu_fxmc_config_t *out)
{
    uint32_t version;
    uint32_t master_on;
    uint64_t enabled_mask;
    if (!in || !out) {
        return -1;
    }
    if (in[0] != (uint8_t)'F' || in[1] != (uint8_t)'X' ||
        in[2] != (uint8_t)'M' || in[3] != (uint8_t)'C') {
        return -1;
    }
    version = read_le32(in + 4u);
    master_on = read_le32(in + 8u);
    enabled_mask = read_le64(in + 12u);
    if (version != CFGMENU_FXMC_VERSION || master_on > 1u) {
        return -1;
    }
    if (cfgmenu_crc32(in, 20u) != read_le32(in + 20u)) {
        return -1;
    }
    out->master_on = master_on;
    out->enabled_mask = enabled_mask;
    return 0;
}
