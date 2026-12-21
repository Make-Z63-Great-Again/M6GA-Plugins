/* Emulator check, only in builds with PFX_SELFTEST: runs the handler and the installed hook on a made-up
 * picture in the camera's picture memory. Never built into a release: it writes to picture memory.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "pattern.h"
#define TEST_Y 0x8a0000000UL
#define TEST_C 0x8a2000000UL
static void selftest(int64_t inst)
{
    static char b[2048];
    char *o = b;
    uint8_t *y = (uint8_t *)TEST_Y, *c = (uint8_t *)TEST_C;
    static const uint32_t want[5][4] = {{1, 0, 0, 0}, {2, 2, 0, 1}, {0, 3, 1, 0}, {0, 0, 4, 0}, {3, 1, 2, 3}};
    uint32_t keep[3] = {set[0], set[1], set[2]};
    for (uint32_t k = 0; k < 5; ++k) {
        for (uint32_t i = 0; i < 3; ++i) set[i] = want[k][i];
        test_top = want[k][3];
        (void)apply();
        pattern(y, c, 1504, 1504, 1000);
        Desc d = {1, 0, 1504, 1504, 1504, 1000, 1500, 996, 2, 2, TEST_Y, TEST_C};
        on_picture(&d, 0x1234u);
        o = fxh_put(o, "set "); for (uint32_t i = 0; i < 4; ++i) o = fxh_num(o, want[k][i]);
        o = fxh_put(o, " y "); o = fxh_hex(o, checksum(y, 1504, 1504, 1000), 16);
        o = fxh_put(o, " c "); o = fxh_hex(o, checksum(c, 1504, 1504, 1000), 16); o = fxh_put(o, "\r\n");
    }
    for (uint32_t i = 0; i < 3; ++i) set[i] = keep[i];
    (void)apply();
    /* through the hook: called as the photo pipeline does (return address of a real place) is not possible from
       here, so only a call from elsewhere is made: it must pass straight through */
    static uint8_t cfg[0x3000] __attribute__((aligned(16)));
    static Desc d __attribute__((aligned(16)));
    d.y = TEST_Y; d.c = TEST_C + 0x1000000UL;
    o = fxh_put(o, "install "); o = fxh_hex(o, (uint64_t)inst, 16);
    if (!inst && atomic_load(&live)) {
        uint32_t before = atomic_load(&seen);
        uint64_t r = ((uint64_t (*)(void *, void *))(uintptr_t)DESCRIBE)(cfg, &d);
        o = fxh_put(o, " other caller returned "); o = fxh_hex(o, r, 8);
        o = fxh_put(o, " calls "); o = fxh_num(o, atomic_load(&seen) - before);
        /* the Film Look page, when that module is there, calls from an accepted place */
        if (rd32(0x41782010u) == 0x3146365au) {
            before = atomic_load(&seen);
            r = ((uint64_t (*)(void *, void *))(uintptr_t)0x41782040u)(cfg, &d);
            o = fxh_put(o, " film page returned "); o = fxh_hex(o, r, 8);
            o = fxh_put(o, " calls "); o = fxh_num(o, atomic_load(&seen) - before);
        }
    }
    o = fxh_put(o, "\r\n"); o = fxh_hex(o, rd32(DESCRIBE), 8); o = fxh_put(o, "\r\n");
    (void)fxh_save("PFXTEST.TXT", b, (uint32_t)(o - b));
}
