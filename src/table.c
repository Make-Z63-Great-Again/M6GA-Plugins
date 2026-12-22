/* See table.h.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "table.h"

uint32_t table_used, table_samples, table_most;
static char *text;
static uint32_t room;

void table_begin(char *t, uint32_t bytes) { text = t; room = bytes; table_used = table_samples = table_most = 0; }
void put(const char *s) { while (*s && table_used < room) text[table_used++] = *s++; }
void num(int64_t v, const char *after)
{
    char t[24]; uint32_t n = sizeof t - 1u;
    uint64_t u = v < 0 ? 0u - (uint64_t)v : (uint64_t)v;
    t[n] = 0;
    do { t[--n] = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (v < 0) t[--n] = '-';
    put(t + n); put(after);
}
void hex(uint64_t v, uint32_t digits, const char *after)
{
    char t[17];
    if (digits > 16u) digits = 16u;
    t[digits] = 0;
    while (digits) { t[--digits] = "0123456789abcdef"[v & 15u]; v >>= 4; }
    put(t); put(after);
}

uint32_t table_sample(uint64_t table, uint64_t ring, uint64_t af, uint64_t af_ready, uint32_t ms)
{
    uint32_t faces = 0, valid = 0;
    put("S "); num(ms, " "); num(r32(ring + 8u + ENTRY * ((r32(ring + 4u) + 5u) % 6u)), " "); num(r32(table + COUNT_AT), " ");
    num(r32(af + 0x188u), " "); num(r32(af + 0x190u), " "); num(r32(af + 0x198u), " ");
    num(r8(af_ready), "\r\n");
    for (uint32_t i = 0; i < SUBJECTS; ++i) {
        const uint64_t e = table + SUBJECT(i);
        if (r32(e + 0x54u) != 2u) continue;
        ++valid;
        put("T "); num(i, " "); num((int32_t)r32(e + 0x30u), " "); num(r32(e + 0x34u), " "); num(r32(e + 0x3cu), " "); num(r8(e + 0x2eu), "");
        for (uint32_t c = 0; c < CLASSES; ++c) {
            const uint32_t k = r8(e + 0x20u + c);
            if (k >= PARTS_MAX) continue;                    /* 0xff: none */
            const uint64_t p = table + PART(c, k);
            const uint32_t cs = r32(p + 0x2a0u), ss = r32(p + 0x298u);
            const uint64_t at = p + (cs == 1u ? 0xd0u : cs == 2u ? 0x260u : 0x234u), size = p + (ss == 1u ? 0xd4u : ss == 2u ? 0x264u : 0x230u);
            put(" "); num(c, ":"); num(rs16(at), ","); num(rs16(at + 2u), ","); num(rs16(size), ","); num(rs16(size + 2u), "/"); num(cs, "");
            if (c == 0u || c == 2u) ++faces;
        }
        put("\r\n");
    }
    if (valid > table_most) table_most = valid;
    ++table_samples;
    return faces;
}
