#include "vcl_lut_config.h"

#include <stddef.h>

static const uint8_t k_magic[8] = {'F', 'X', 'L', 'U', 'T', '3', 0u, 0u};
static const uint8_t k_magic_v1[8] = {'F', 'X', 'L', 'U', 'T', '1', 0u, 0u};
static const uint8_t k_magic_v2[8] = {'F', 'X', 'L', 'U', 'T', '2', 0u, 0u};

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void fx_memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < n; ++i)
        d[i] = s[i];
}

static void fx_memset(void *dst, int value, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0u; i < n; ++i)
        d[i] = (uint8_t)value;
}

static int fx_memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    for (size_t i = 0u; i < n; ++i) {
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}

static int fx_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

static uint32_t text_len(const char *s, uint32_t max_len)
{
    uint32_t n = 0u;
    while (n < max_len && s[n])
        ++n;
    return n;
}

static int suffix_ok(const char *name, uint32_t len)
{
    if (len < 5u)
        return 0;
    if (fx_memcmp(name + len - 5u, ".cube", 5u) == 0)
        return 1;
    return len >= 5u && fx_memcmp(name + len - 4u, ".cub", 4u) == 0;
}

int vcl_lut_cfg_name_valid(const char *name, uint32_t max_len)
{
    if (!name || !max_len)
        return 0;
    uint32_t len = 0u;
    while (len < max_len && name[len]) {
        uint8_t ch = (uint8_t)name[len];
        if (ch < 0x20u || ch > 0x7eu || ch == '\\' || ch == '/' ||
            ch == ':' || (ch >= 'A' && ch <= 'Z'))
            return 0;
        ++len;
    }
    if (len >= max_len)
        return 0;
    if (len > 0u && !suffix_ok(name, len))
        return 0;
    return 1;
}

static int name_padded_valid(const char *name, uint32_t max_len)
{
    if (!vcl_lut_cfg_name_valid(name, max_len))
        return 0;
    uint32_t len = text_len(name, max_len);
    for (uint32_t i = len; i < max_len; ++i)
        if (name[i] != '\0')
            return 0;
    return 1;
}

uint32_t vcl_lut_cfg_crc32(const void *data, uint32_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static uint32_t rotr(uint32_t v, uint32_t n)
{
    return (v >> n) | (v << (32u - n));
}

static void sha256_block(uint32_t h[8], const uint8_t block[64])
{
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u,
    };
    uint32_t w[64];
    for (uint32_t i = 0u; i < 16u; ++i)
        w[i] = (uint32_t)block[4u * i] << 24 |
               (uint32_t)block[4u * i + 1u] << 16 |
               (uint32_t)block[4u * i + 2u] << 8 |
               (uint32_t)block[4u * i + 3u];
    for (uint32_t i = 16u; i < 64u; ++i) {
        uint32_t s0 = rotr(w[i - 15u], 7u) ^ rotr(w[i - 15u], 18u) ^
                      (w[i - 15u] >> 3);
        uint32_t s1 = rotr(w[i - 2u], 17u) ^ rotr(w[i - 2u], 19u) ^
                      (w[i - 2u] >> 10);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (uint32_t i = 0u; i < 64u; ++i) {
        uint32_t s1 = rotr(e, 6u) ^ rotr(e, 11u) ^ rotr(e, 25u);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + s1 + ch + k[i] + w[i];
        uint32_t s0 = rotr(a, 2u) ^ rotr(a, 13u) ^ rotr(a, 22u);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void vcl_lut_cfg_sha256(const void *data, uint32_t bytes, uint8_t digest[32])
{
    uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u,
    };
    const uint8_t *p = (const uint8_t *)data;
    uint32_t left = bytes;
    while (left >= 64u) {
        sha256_block(h, p);
        p += 64u;
        left -= 64u;
    }
    uint8_t tail[128];
    fx_memset(tail, 0, sizeof(tail));
    for (uint32_t i = 0u; i < left; ++i)
        tail[i] = p[i];
    tail[left] = 0x80u;
    uint32_t tail_bytes = left + 1u + 8u <= 64u ? 64u : 128u;
    uint64_t bits = (uint64_t)bytes * 8u;
    for (uint32_t i = 0u; i < 8u; ++i)
        tail[tail_bytes - 1u - i] = (uint8_t)(bits >> (8u * i));
    sha256_block(h, tail);
    if (tail_bytes == 128u)
        sha256_block(h, tail + 64u);
    for (uint32_t i = 0u; i < 8u; ++i) {
        digest[4u * i] = (uint8_t)(h[i] >> 24);
        digest[4u * i + 1u] = (uint8_t)(h[i] >> 16);
        digest[4u * i + 2u] = (uint8_t)(h[i] >> 8);
        digest[4u * i + 3u] = (uint8_t)h[i];
    }
}

static int names_valid(const char names[VCL_CFG_LOG_COUNT][VCL_CFG_NAME_MAX])
{
    for (uint32_t log = 0u; log < VCL_CFG_LOG_COUNT; ++log)
        if (!name_padded_valid(names[log], VCL_CFG_NAME_MAX))
            return 0;
    return 1;
}

static int strength_valid(uint32_t value)
{
    return value == VCL_LUT3D_STRENGTH_100 ||
           value == VCL_LUT3D_STRENGTH_75 ||
           value == VCL_LUT3D_STRENGTH_50 ||
           value == VCL_LUT3D_STRENGTH_25;
}

int vcl_lut_cfg_build(uint8_t out[VCL_CFG_BYTES], const vcl_lut_cfg *cfg)
{
    if (!out || !cfg || (cfg->flags & ~UINT32_C(0xf)) != 0u ||
        !strength_valid(cfg->strength) || cfg->route >= VCL_VA_MODE_COUNT ||
        !names_valid(cfg->names))
        return -1;
    uint8_t raw[VCL_CFG_BYTES];
    fx_memset(raw, 0, sizeof(raw));
    fx_memcpy(raw, k_magic, sizeof(k_magic));
    put_le32(raw + 8u, cfg->strength);
    put_le32(raw + 12u, cfg->route);
    put_le32(raw + 16u, cfg->flags);
    fx_memcpy(raw + 20u, cfg->names, sizeof(cfg->names));
    vcl_lut_cfg_sha256(raw + 20u, (uint32_t)sizeof(cfg->names), raw + 212u);
    put_le32(raw + 244u, vcl_lut_cfg_crc32(raw, 244u));
    fx_memcpy(out, raw, sizeof(raw));
    return 0;
}

int vcl_lut_cfg_decode(const uint8_t *raw, uint32_t bytes, uint32_t current_log,
                       vcl_lut_cfg *out, int *legacy)
{
    if (!raw || !out || !legacy || current_log >= VCL_CFG_LOG_COUNT)
        return -1;
    *legacy = 0;
    fx_memset(out, 0, sizeof(*out));
    if (bytes == VCL_CFG_V1_BYTES && fx_memcmp(raw, k_magic_v1, 8u) == 0) {
        uint32_t route = get_le32(raw + 12u);
        if (get_le32(raw + 16u) != 0u || route > 1u ||
            !strength_valid(get_le32(raw + 8u)) ||
            get_le32(raw + 84u) != vcl_lut_cfg_crc32(raw, 84u))
            return -1;
        char name[VCL_LUT3D_NAME_MAX];
        fx_memcpy(name, raw + 20u, sizeof(name));
        if (!name_padded_valid(name, sizeof(name)))
            return -1;
        uint8_t digest[32];
        vcl_lut_cfg_sha256(name, text_len(name, sizeof(name)), digest);
        if (fx_memcmp(digest, raw + 52u, sizeof(digest)) != 0)
            return -1;
        out->strength = get_le32(raw + 8u);
        out->route = route == 0u ? VCL_VA_MODE_MONITOR : VCL_VA_MODE_BOTH;
        fx_memcpy(out->names[current_log], name, sizeof(name));
        *legacy = 1;
        return 1;
    }
    if (bytes == VCL_CFG_V2_BYTES && fx_memcmp(raw, k_magic_v2, 8u) == 0) {
        uint32_t flags = get_le32(raw + 16u);
        if ((flags & ~UINT32_C(7)) != 0u || !strength_valid(get_le32(raw + 8u)) ||
            get_le32(raw + 12u) >= VCL_VA_MODE_COUNT ||
            get_le32(raw + 148u) != vcl_lut_cfg_crc32(raw, 148u))
            return -1;
        char names[VCL_CFG_LOG_COUNT][VCL_CFG_NAME_MAX];
        fx_memset(names, 0, sizeof(names));
        for (uint32_t log = 0u; log < VCL_CFG_LOG_COUNT; ++log) {
            fx_memcpy(names[log], raw + 20u + 32u * log, VCL_LUT3D_NAME_MAX);
            if (!name_padded_valid(names[log], VCL_LUT3D_NAME_MAX))
                return -1;
        }
        uint8_t digest[32];
        vcl_lut_cfg_sha256(raw + 20u, 96u, digest);
        if (fx_memcmp(digest, raw + 116u, sizeof(digest)) != 0)
            return -1;
        out->strength = get_le32(raw + 8u);
        out->route = get_le32(raw + 12u);
        out->flags = flags;
        fx_memcpy(out->names, names, sizeof(names));
        *legacy = 2;
        return 1;
    }
    if (bytes != VCL_CFG_BYTES || fx_memcmp(raw, k_magic, 8u) != 0)
        return -1;
    uint32_t flags = get_le32(raw + 16u);
    if ((flags & ~UINT32_C(0xf)) != 0u || !strength_valid(get_le32(raw + 8u)) ||
        get_le32(raw + 12u) >= VCL_VA_MODE_COUNT ||
        get_le32(raw + 244u) != vcl_lut_cfg_crc32(raw, 244u))
        return -1;
    uint8_t digest[32];
    vcl_lut_cfg_sha256(raw + 20u, 192u, digest);
    if (fx_memcmp(digest, raw + 212u, sizeof(digest)) != 0)
        return -1;
    out->strength = get_le32(raw + 8u);
    out->route = get_le32(raw + 12u);
    out->flags = flags;
    fx_memcpy(out->names, raw + 20u, 192u);
    if (!names_valid(out->names))
        return -1;
    return 1;
}

int vcl_lut_cfg_scan_name(const uint16_t *entry, uint32_t max_chars,
                          uint32_t attributes, char out[VCL_LUT3D_FILE_NAME_MAX])
{
    if (!entry || !out || (attributes & 0x10u) != 0u)
        return 0;
    uint32_t limit = max_chars < VCL_LUT3D_FILE_NAME_MAX - 1u
        ? max_chars : VCL_LUT3D_FILE_NAME_MAX - 1u;
    uint32_t len = 0u;
    int terminated = 0;
    for (uint32_t i = 0u; i < limit; ++i) {
        uint32_t ch = entry[i];
        if (ch == 0u) {
            terminated = 1;
            break;
        }
        if (ch < 0x20u || ch > 0x7eu || ch == '\\' || ch == '/' || ch == ':')
            break;
        if (ch >= 'A' && ch <= 'Z')
            ch += 32u;
        out[len++] = (char)ch;
    }
    if (!terminated || len == 0u)
        return 0;
    out[len] = '\0';
    if (out[0] == '.' || !vcl_lut_cfg_name_valid(out, VCL_LUT3D_FILE_NAME_MAX))
        return 0;
    return 1;
}

void vcl_lut_scan_reset(vcl_lut_scan *scan)
{
    if (!scan)
        return;
    fx_memset(scan, 0, sizeof(*scan));
}

int vcl_lut_scan_insert(vcl_lut_scan *scan, const char *name, uint32_t src)
{
    if (!scan || !name || !vcl_lut_cfg_name_valid(name, VCL_LUT3D_FILE_NAME_MAX))
        return 0;
    uint32_t len = text_len(name, VCL_LUT3D_FILE_NAME_MAX - 1u);
    uint32_t pos = 0u;
    if (scan->count < VCL_LUT3D_MAX_FILES) {
        pos = scan->count++;
    } else {
        uint32_t last = VCL_LUT3D_MAX_FILES - 1u;
        if (fx_strcmp(name, scan->names[last]) >= 0)
            return 0;
        pos = last;
    }
    while (pos > 0u && fx_strcmp(name, scan->names[pos - 1u]) < 0) {
        fx_memcpy(scan->names[pos], scan->names[pos - 1u],
               VCL_LUT3D_FILE_NAME_MAX);
        scan->src[pos] = scan->src[pos - 1u];
        --pos;
    }
    fx_memset(scan->names[pos], 0, VCL_LUT3D_FILE_NAME_MAX);
    fx_memcpy(scan->names[pos], name, len);
    scan->src[pos] = (uint8_t)src;
    return 1;
}
