/* See wav.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "wav.h"

enum { WAV_OUT_RATE = 48000u, WAV_READ_CHUNK = 256u, WAV_FADE_FRAMES = 32u };

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int16_t le_s16(const uint8_t *p) { return (int16_t)le16(p); }
static void wr_s16(uint8_t *p, int32_t v)
{
    if (v > 32767) v = 32767;
    else if (v < -32768) v = -32768;
    const uint16_t u = (uint16_t)(int16_t)v;
    p[0] = (uint8_t)(u & 0xffu);
    p[1] = (uint8_t)((u >> 8) & 0xffu);
}

/* Reads at most WAV_READ_CHUNK (256 B) per host call for cache-safe card I/O. */
static int read_exact(const struct host *a, int fd, uint8_t *d, uint32_t n)
{
    while (n) {
        const uint32_t want = n < WAV_READ_CHUNK ? n : WAV_READ_CHUNK;
        const int g = a->read(fd, d, want);
        if (g <= 0 || (uint32_t)g > want) return -1;
        d += g; n -= (uint32_t)g;
    }
    return 0;
}

typedef struct {
    const struct host *a;
    int fd;
    uint32_t rem;
    uint32_t pos;
    uint32_t len;
    uint8_t buf[WAV_READ_CHUNK];
} WavReader;

static int rd_byte_pair(WavReader *r, uint32_t stride, uint8_t out[4])
{
    if (r->rem < stride) return 0;
    for (uint32_t i = 0u; i < stride; ++i) {
        if (r->pos == r->len) {
            const uint32_t want = r->rem - i < WAV_READ_CHUNK ? r->rem - i : WAV_READ_CHUNK;
            const int g = r->a->read(r->fd, r->buf, want);
            if (g <= 0 || (uint32_t)g > want) return -1;
            r->pos = 0u;
            r->len = (uint32_t)g;
        }
        out[i] = r->buf[r->pos++];
    }
    r->rem -= stride;
    return 1;
}

static int rd_frame(WavReader *r, uint32_t ch, int32_t *l, int32_t *rr)
{
    uint8_t raw[4];
    const int rc = rd_byte_pair(r, ch * 2u, raw);
    if (rc <= 0) return rc;
    *l = (int32_t)le_s16(raw);
    *rr = ch == 2u ? (int32_t)le_s16(raw + 2u) : *l;
    return 1;
}

static int64_t finalize_pcm(uint8_t *pcm, uint32_t out_frames, uint32_t cap)
{
    if (!out_frames) return -4;
    const uint32_t fade = out_frames < WAV_FADE_FRAMES ? out_frames : WAV_FADE_FRAMES;
    const uint32_t denom = fade > 1u ? fade - 1u : 1u;
    for (uint32_t i = 0u; i < fade; ++i) {
        const uint32_t idx = out_frames - fade + i;
        const int32_t num = (int32_t)(fade - 1u - i);
        uint8_t *p = pcm + idx * 4u;
        wr_s16(p, ((int32_t)le_s16(p) * num) / (int32_t)denom);
        wr_s16(p + 2u, ((int32_t)le_s16(p + 2u) * num) / (int32_t)denom);
    }
    uint32_t bytes = out_frames * 4u;
    const uint32_t rem = bytes % 192u;
    if (rem) {
        const uint32_t pad = 192u - rem;
        if (bytes + pad <= cap) {
            for (uint32_t i = 0u; i < pad; ++i) pcm[bytes + i] = 0u;
            bytes += pad;
        } else {
            bytes -= rem;
        }
    }
    return bytes ? (int64_t)bytes : -4;
}

static int64_t decode_pcm(const struct host *a, int fd, uint32_t data_len,
                          uint32_t ch, uint32_t rate, uint8_t *pcm, uint32_t cap)
{
    const uint32_t max_frames = (cap - (cap % 192u)) / 4u;
    if (!max_frames) return -4;
    const uint32_t stride = ch * 2u;
    const uint32_t avail_frames = data_len / stride;
    if (!avail_frames) return -4;

    if (rate == WAV_OUT_RATE && ch == 2u) {
        const uint32_t n = avail_frames < max_frames ? avail_frames : max_frames;
        if (read_exact(a, fd, pcm, n * 4u)) return -5;
        return finalize_pcm(pcm, n, cap);
    }

    WavReader r = {.a = a, .fd = fd, .rem = avail_frames * stride};
    if (rate == WAV_OUT_RATE) {
        const uint32_t n = avail_frames < max_frames ? avail_frames : max_frames;
        for (uint32_t i = 0u; i < n; ++i) {
            int32_t l = 0, rr = 0;
            if (rd_frame(&r, ch, &l, &rr) != 1) return -5;
            wr_s16(pcm + i * 4u, l);
            wr_s16(pcm + i * 4u + 2u, rr);
        }
        return finalize_pcm(pcm, n, cap);
    }

    /* Streaming linear interpolation from rate (8..47.999 kHz) to 48 kHz stereo. */
    int32_t cur_l = 0, cur_r = 0, next_l = 0, next_r = 0;
    uint32_t in_idx = 0u;
    int rc = rd_frame(&r, ch, &cur_l, &cur_r);
    if (rc != 1) return rc < 0 ? -5 : -4;
    if (avail_frames > 1u) {
        rc = rd_frame(&r, ch, &next_l, &next_r);
        if (rc != 1) return -5;
    } else {
        next_l = cur_l;
        next_r = cur_r;
    }
    const uint64_t est = ((uint64_t)avail_frames * WAV_OUT_RATE + rate - 1u) / rate;
    const uint32_t out_target = est < max_frames ? (uint32_t)est : max_frames;
    uint32_t out_frames = 0u;
    while (out_frames < out_target) {
        const uint64_t num = (uint64_t)out_frames * rate;
        const uint32_t idx = (uint32_t)(num / WAV_OUT_RATE);
        const uint32_t frac = (uint32_t)(num % WAV_OUT_RATE);
        if (idx >= avail_frames) break;
        while (in_idx < idx) {
            cur_l = next_l;
            cur_r = next_r;
            ++in_idx;
            if (in_idx + 1u < avail_frames) {
                if (rd_frame(&r, ch, &next_l, &next_r) != 1) return -5;
            }
        }
        const int32_t l = cur_l + (int32_t)(((int64_t)(next_l - cur_l) * (int64_t)frac) / (int64_t)WAV_OUT_RATE);
        const int32_t rr = cur_r + (int32_t)(((int64_t)(next_r - cur_r) * (int64_t)frac) / (int64_t)WAV_OUT_RATE);
        wr_s16(pcm + out_frames * 4u, l);
        wr_s16(pcm + out_frames * 4u + 2u, rr);
        ++out_frames;
    }
    return finalize_pcm(pcm, out_frames, cap);
}

static int64_t load(const struct host *a, int fd, uint8_t *pcm, uint32_t cap)
{
    uint8_t h[16];
    int64_t pos = 12;
    int format = 0;
    uint32_t ch = 0u, rate = 0u;
    if (read_exact(a, fd, h, 12u) || le32(h) != 0x46464952u || le32(h + 8) != 0x45564157u) return -2;
    for (int chunks = 0; chunks < 512; ++chunks) {
        if (read_exact(a, fd, h, 8u)) break;
        const uint32_t id = le32(h), len = le32(h + 4);
        pos += 8;
        if (id == 0x61746164u) {                                     /* "data" */
            if (!format) return -3;
            return decode_pcm(a, fd, len, ch, rate, pcm, cap);
        }
        if (id == 0x20746d66u) {                                     /* "fmt " */
            if (len < 16u || read_exact(a, fd, h, 16u)) return -3;
            ch = le16(h + 2);
            rate = le32(h + 4);
            format = le16(h) == 1u && (ch == 1u || ch == 2u) &&
                     rate >= 8000u && rate <= WAV_OUT_RATE && le16(h + 14) == 16u;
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
