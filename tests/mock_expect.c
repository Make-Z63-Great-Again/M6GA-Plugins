/* What the native version 0.1.0 made of a picture (compiled with the old lut.h, see run_tests.sh). Reads the settings
 * file as it is at that moment, so changes made by presses count too.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lut.h"
#include "mock_expect.h"
int mock_expect(uint8_t *y, uint8_t *c, uint32_t stride, uint32_t w, uint32_t h, uint32_t flags, uint32_t posture)
{
    static const uint32_t percent[4] = {100u, 75u, 50u, 25u};
    static uint16_t nodes[65 * 65 * 65 * 3];
    static LutTable t; static LutFile f;
    static char held[256];
    char s[256] = {0}, path[600], *name[2];
    (void)posture;
    snprintf(path, sizeof path, "%s/PHOTOLUT.CFG", getenv("MOCK_CARD"));
    FILE *o = fopen(path, "rb");
    if (!o || !fread(s, 1, sizeof s - 1u, o)) { printf("PHOTO: no settings\n"); exit(1); }
    fclose(o);
    const uint32_t k = s[3] == '1', is = (flags & 1u) != 0u;
    if (k != is) return 0;
    char whole[256]; memcpy(whole, s, sizeof s);
    name[0] = strchr(s, '\n') + 1; name[1] = strchr(name[0], '\n') + 1;
    name[k][strcspn(name[k], "\r\n")] = 0;
    if (!*name[k]) return 0;
    if (strcmp(held, whole)) {
        uint8_t b[1000]; size_t n;
        snprintf(path, sizeof path, "%s/LUTS/%s%s", getenv("MOCK_CARD"), k ? "NLOG/" : "", name[k]);
        if (!(o = fopen(path, "rb"))) { printf("PHOTO: no LUT\n"); exit(1); }
        lut_begin(&f, nodes, 65 * 65 * 65);
        while ((n = fread(b, 1, sizeof b, o)) > 0) lut_feed(&f, b, (uint32_t)n);
        fclose(o);
        if (lut_end(&f)) { printf("PHOTO: bad LUT\n"); exit(1); }
        for (uint32_t i = 0; i < LUT_GRID; ++i) lut_bake(&t, &f, percent[s[1] - '0'], i);
        strcpy(held, whole);
        printf("expected from now on: %s, %u%%\n", name[k], percent[s[1] - '0']);
    }
    lut_rows(&t, y, c, stride, stride, w, h, s[4] == 'C');
    return 1;
}
