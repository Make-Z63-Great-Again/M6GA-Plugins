#include "fn3_policy.h"

#define FN3_KEY_F2 UINT32_C(0x020015BF)
#define FN3_KEY_F3 UINT32_C(0x0200182D)
#define FN3_KEY_G2 UINT32_C(0x020015CA)

static void copy_bytes(void *dst, const void *src, uint32_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < bytes; ++i)
        d[i] = s[i];
}

static int equal_bytes(const void *left, const void *right, uint32_t bytes)
{
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (uint32_t i = 0u; i < bytes; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

uint32_t fn3_crc32(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = ~UINT32_C(0);
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

int fn3_key_index(uint32_t key)
{
    if (key == FN3_KEY_F2) return 0;
    if (key == FN3_KEY_F3) return 1;
    if (key == FN3_KEY_G2) return 2;
    return -1;
}

int fn3_cfg_parse(Fn3PolicyCfg *out, const uint8_t *raw, uint32_t bytes)
{
    static const uint8_t magic[8] = {'F','X','F','3','1',0,0,0};
    if (!out || !raw) return 0;
    for (uint32_t i = 0u; i < sizeof(*out); ++i)
        ((uint8_t *)out)[i] = 0u;
    if (bytes == 1u && raw[0] == (uint8_t)'1') {
        out->enabled = 1u;
        return 1;
    }
    if (bytes != (uint32_t)sizeof(*out)) return 0;
    copy_bytes(out, raw, bytes);
    if (!equal_bytes(out->magic, magic, 8u) ||
        out->enabled > 1u || out->reserved[0] || out->reserved[1] || out->valid_mask > 7u ||
        out->crc32 != fn3_crc32(out, offsetof(Fn3PolicyCfg, crc32))) {
        for (uint32_t i = 0u; i < sizeof(*out); ++i)
            ((uint8_t *)out)[i] = 0u;
        return 0;
    }
    return 1;
}

void fn3_cfg_build(Fn3PolicyCfg *out, uint32_t enabled, uint32_t valid_mask,
                   const uint32_t values[3])
{
    static const uint8_t magic[8] = {'F','X','F','3','1',0,0,0};
    if (!out) return;
    for (uint32_t i = 0u; i < sizeof(*out); ++i)
        ((uint8_t *)out)[i] = 0u;
    copy_bytes(out->magic, magic, 8u);
    out->enabled = enabled ? 1u : 0u;
    out->valid_mask = (uint8_t)(valid_mask & 7u);
    if (values)
        for (uint32_t i = 0u; i < 3u; ++i) out->values[i] = values[i];
    out->crc32 = fn3_crc32(out, offsetof(Fn3PolicyCfg, crc32));
}
