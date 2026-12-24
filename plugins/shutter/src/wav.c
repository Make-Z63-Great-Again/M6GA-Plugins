/* See wav.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "wav.h"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int read_exact(const struct host *a, int fd, uint8_t *d, uint32_t n)
{
    while (n) {
        const int g = a->read(fd, d, n);
        if (g <= 0) return -1;
        d += g; n -= (uint32_t)g;
    }
    return 0;
}

static int64_t load(const struct host *a, int fd, uint8_t *pcm, uint32_t cap)
{
    uint8_t h[16];
    int64_t pos = 12;
    int format = 0;
    if (read_exact(a, fd, h, 12u) || le32(h) != 0x46464952u || le32(h + 8) != 0x45564157u) return -2;
    for (int chunks = 0; chunks < 512; ++chunks) {
        if (read_exact(a, fd, h, 8u)) break;
        const uint32_t id = le32(h), len = le32(h + 4);
        pos += 8;
        if (id == 0x61746164u) {                                     /* "data" */
            if (!format) return -3;
            uint32_t n = len < cap ? len : cap;
            n -= n % 192u;
            if (!n) return -4;
            return read_exact(a, fd, pcm, n) ? -5 : (int64_t)n;
        }
        if (id == 0x20746d66u) {                                     /* "fmt " */
            if (len < 16u || read_exact(a, fd, h, 16u)) return -3;
            format = le16(h) == 1u && le16(h + 2) == 2u && le32(h + 4) == 48000u && le16(h + 14) == 16u;
            if (!format) return -3;
        }
        pos += (int64_t)len + (len & 1u);
        if (a->seek(fd, pos) != pos) return -5;
    }
    return -4;
}

int64_t wav_load(const struct host *a, const char *path, uint8_t *pcm, uint32_t cap)
{
    const int fd = a->open(path, HOST_READ);
    if (fd < 0) return -1;
    const int64_t r = load(a, fd, pcm, cap);
    a->close(fd);
    return r;
}
