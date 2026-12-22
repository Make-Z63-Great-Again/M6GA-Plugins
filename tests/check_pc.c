/* Checks the text the recorder makes of subjects built here. No camera data. SPDX-License-Identifier: CC-BY-NC-SA-4.0,
 * with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *   gcc -O1 -Wall -Wextra -Werror -Isrc -Iinclude tests/check_pc.c src/table.c -o check_pc && ./check_pc
 * The expected lines are those the native version gave for the same table. */
#include <stdio.h>
#include <string.h>
#include "table.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static char text[65536];
static Subject s[SUBJECTS_MAX];
int main(void)
{
    SubjectsLook l = {.frame = 77, .total = 2, .af_request = 1, .af_mode = 3, .af_id = 9, .af_ready = 1};
    table_begin(text, sizeof text);
    CHECK(table_sample(&l, s, 5) == 0 && table_samples == 1 && table_most == 0);
    CHECK(!strcmp(text, "S 5 77 2 1 3 9 1\r\n"));
    table_begin(text, sizeof text); memset(text, 0, sizeof text);
    l.written = 1;
    s[0] = (Subject){.number = 3, .id = -1, .role = 4, .kind = 6, .blocked = 1, .parts = 5};
    s[0].part[0] = (SubjectPart){-20, 30, 40, 50, 1}; s[0].part[2] = (SubjectPart){1, 2, 3, 4, 2};
    CHECK(table_sample(&l, s, 6) == 2 && table_most == 1);
    CHECK(!strcmp(text, "S 6 77 2 1 3 9 1\r\nT 3 -1 4 6 1 0:-20,30,40,50/1 2:1,2,3,4/2\r\n"));
    /* a full table with the longest numbers must fit into what the module keeps free, with an image entry */
    l.written = SUBJECTS_MAX;
    for (uint32_t i = 0; i < SUBJECTS_MAX; ++i) {
        s[i] = (Subject){i, -2000000000, 4000000000u, 4000000000u, 255, (1u << SUBJECT_CLASSES) - 1u, {{0}}};
        for (uint32_t c = 0; c < SUBJECT_CLASSES; ++c) s[i].part[c] = (SubjectPart){-32000, -32000, -32000, -32000, 4000000000u};
    }
    table_begin(text, sizeof text);
    (void)table_sample(&l, s, 59999);
    CHECK(table_most == SUBJECTS_MAX); printf("largest look %u bytes\n", table_used);
    CHECK(table_used + 1200u < 24576u);
    memset(text, '#', 64); table_begin(text, 16); (void)table_sample(&l, s, 1); CHECK(table_used == 16 && text[16] == '#');
    num(INT64_MIN, ""); hex(0xabcdef, 8, "\n"); CHECK(table_used == 16);
    table_begin(text, sizeof text); memset(text, 0, 64); num(INT64_MIN, "|"); hex(0xabcdef, 8, "|"); num(0, "");
    CHECK(!strcmp(text, "-9223372036854775808|00abcdef|0"));
    puts("face table ok");
    return 0;
}
