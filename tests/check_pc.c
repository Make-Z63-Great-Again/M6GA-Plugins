/* Checks the text the recorder makes of a table built here. No camera data. SPDX-License-Identifier: CC-BY-NC-SA-4.0,
 * with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *   clang -O1 -Wall -Wextra -Werror -Isrc tests/check_pc.c src/table.c -o check_pc && ./check_pc */
#include <stdio.h>
#include <string.h>
#include "table.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static _Alignas(8) uint8_t table[TABLE_BYTES + 64], ring[8 + 6 * ENTRY], af[0x1a0], ready[1];
static char text[65536];
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void w16(uint8_t *p, int v) { int16_t x = (int16_t)v; memcpy(p, &x, 2); }
#define A(p) ((uint64_t)(uintptr_t)(p))
#define LOOK(ms) table_sample(A(table), A(ring), A(af), A(ready), ms)
static void subject(uint32_t i, int id) { memset(table + SUBJECT(i) + 0x20, 0xff, CLASSES); w32(table + SUBJECT(i) + 0x30, (uint32_t)id); w32(table + SUBJECT(i) + 0x54, 2); }

int main(void)
{
    table_begin(text, sizeof text);
    w32(ring + 4, 0); w32(ring + 8 + ENTRY * 5, 77); w32(table + COUNT_AT, 2);
    w32(af + 0x188, 1); w32(af + 0x190, 3); w32(af + 0x198, 9); ready[0] = 1;
    CHECK(LOOK(5) == 0 && table_samples == 1 && table_most == 0);
    CHECK(!strcmp(text, "S 5 77 2 1 3 9 1\r\n"));
    /* a face from the detector's own box, a head from the second source, an index out of range */
    table_begin(text, sizeof text); memset(text, 0, sizeof text);
    subject(3, -1); w32(table + SUBJECT(3) + 0x34, 4); w32(table + SUBJECT(3) + 0x3c, 6); table[SUBJECT(3) + 0x2e] = 1;
    table[SUBJECT(3) + 0x20] = 25; table[SUBJECT(3) + 0x22] = 0; table[SUBJECT(3) + 0x23] = 26;
    uint8_t *p = table + PART(0, 25); w32(p + 0x2a0, 1); w32(p + 0x298, 1);
    w16(p + 0xd0, -20); w16(p + 0xd2, 30); w16(p + 0xd4, 40); w16(p + 0xd6, 50);
    p = table + PART(2, 0); w32(p + 0x2a0, 2); w32(p + 0x298, 0);
    w16(p + 0x260, 1); w16(p + 0x262, 2); w16(p + 0x230, 3); w16(p + 0x232, 4);
    CHECK(LOOK(6) == 2 && table_most == 1);
    CHECK(!strcmp(text, "S 6 77 2 1 3 9 1\r\nT 3 -1 4 6 1 0:-20,30,40,50/1 2:1,2,3,4/2\r\n"));
    /* a full table with the longest numbers must fit into what the module keeps free, with an image entry */
    for (uint32_t i = 0; i < SUBJECTS; ++i) { subject(i, -2000000000); memset(table + SUBJECT(i) + 0x20, (int)i, CLASSES); }
    for (uint32_t c = 0; c < CLASSES; ++c) for (uint32_t k = 0; k < PARTS_MAX; ++k) {
        p = table + PART(c, k); w32(p + 0x2a0, 4000000000u); w32(p + 0x298, 0);
        for (uint32_t j = 0; j < 4; ++j) w16(p + 0x230 + 2 * j, -32000);
    }
    table_begin(text, sizeof text);
    (void)LOOK(59999);
    CHECK(table_most == SUBJECTS); printf("largest look %u bytes\n", table_used);
    CHECK(table_used + 1200u < 24576u);
    /* no room: cut off, never past the end */
    memset(text, '#', 64); table_begin(text, 16); (void)LOOK(1); CHECK(table_used == 16 && text[16] == '#');
    num(INT64_MIN, ""); hex(0xabcdef, 8, "\n"); CHECK(table_used == 16);
    table_begin(text, sizeof text); memset(text, 0, 64); num(-9223372036854775807LL - 1, "|"); hex(0xabcdef, 8, "|"); num(0, "");
    CHECK(!strcmp(text, "-9223372036854775808|00abcdef|0"));
    puts("face table ok");
    return 0;
}
