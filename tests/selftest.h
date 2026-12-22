/* Emulator check, only in builds with FXP_SELFTEST: sends made-up pictures through the Port's own dispatcher, as the
 * photo pipeline would, with whatever photo modules are loaded. Never built into a release: it writes to picture
 * memory. SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "pattern.h"
#define TEST_Y 0x8a0000000UL
#define TEST_C 0x8a2000000UL
#define PORT_PAGE 0x41785000UL
typedef struct { uint32_t type, format; uint16_t ys, cs, w, h, iw, ih, ix, iy; uint64_t y, c; } TestDesc;
static uint32_t word_at(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
static void selftest(void)
{
    static char b[2048];
    static uint8_t shot[2][0x2000] __attribute__((aligned(16)));
    char *o = b;
    uint8_t *y = (uint8_t *)TEST_Y, *c = (uint8_t *)TEST_C;
    for (uint32_t i = 0; i < 150u && !fxh_stopping(); ++i) fxh_sleep(100u);      /* the other modules register */
    o = fxh_put(o, "sites "); o = fxh_hex(o, word_at(0x41057aecUL), 8);
    o = fxh_put(o, " "); o = fxh_hex(o, word_at(0x4104bc5cUL), 8); o = fxh_put(o, "\r\n");
    if (word_at(PORT_PAGE) == 0x4850365au) {
        void (*finish)(const void *, const void *, uint64_t) = (void (*)(const void *, const void *, uint64_t))(uintptr_t)*(volatile const uint64_t *)(PORT_PAGE + 0xf0u);
        uint32_t (*tone)(const void *, uint32_t) = (uint32_t (*)(const void *, uint32_t))(uintptr_t)*(volatile const uint64_t *)(PORT_PAGE + 0xf8u);
        /* the real words in the page, called from a place that is not one of the pipeline's: passes straight on */
        static TestDesc blank __attribute__((aligned(16)));
        uint64_t r = ((uint64_t (*)(void *, void *))0x41057aecUL)(shot[0], &blank);
        o = fxh_put(o, "other caller returned "); o = fxh_hex(o, r, 8); o = fxh_put(o, "\r\n");
        for (uint32_t k = 0; k < 3u; ++k) {                 /* ordinary, N-Log, a format nobody handles */
            o = fxh_put(o, "tone "); o = fxh_num(o, tone(shot[k & 1u], k == 1u ? 0u : 2u));
            pattern(y, c, 1504, 1504, 1000);
            TestDesc d = {1, k == 2u ? 3u : 0u, 1504, 1504, 1504, 1000, 1500, 996, 2, 2, TEST_Y, TEST_C};
            finish(&d, shot[k & 1u], 0x40e8dc1cu);
            o = fxh_put(o, " y "); o = fxh_hex(o, checksum(y, 1504, 1504, 1000), 16);
            o = fxh_put(o, " c "); o = fxh_hex(o, checksum(c, 1504, 1504, 1000), 16); o = fxh_put(o, "\r\n");
        }
    }
    (void)fxh_save("PLUTTEST.TXT", b, (uint32_t)(o - b));
}
