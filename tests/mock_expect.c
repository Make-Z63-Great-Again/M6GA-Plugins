/* What the native version 0.2.0 made of a picture (compiled with the old photofx.h, see run_tests.sh).
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdlib.h>
#include "photofx.h"
#include "mock_expect.h"
int mock_expect(uint8_t *y, uint8_t *c, uint32_t stride, uint32_t w, uint32_t h, uint32_t flags, uint32_t posture)
{
    static const uint8_t side[4] = {PFX_TOP, PFX_RIGHT, PFX_LEFT, PFX_BOTTOM};
    static PfxWork k;
    const char *s = getenv("MOCK_SET");
    (void)flags;
    if (w < 640u || h < 400u || w > PFX_MAX || h > PFX_MAX) return 0;
    PfxImage im = {y, c, stride, stride, w, h, s[3] == 'C'};
    const PfxSet set = {(uint32_t)(s[0] - '0'), (uint32_t)(s[1] - '0'), (uint32_t)(s[2] - '0')};
    if (!pfx_begin(&k, &im, &set, set.mini && posture <= 3u ? side[posture] : (uint32_t)PFX_TOP)) return 0;
    pfx_rows(&k, h);
    return 1;
}
