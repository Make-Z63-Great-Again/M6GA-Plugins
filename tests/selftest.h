/* Emulator check, only in builds with RFX_SELFTEST: runs the handler and both installed hooks on a made-up sound in
 * free memory. Never built into a release: it writes to picture memory and to the sound service's settings.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "tone.h"
#define TEST_AT 0x8b0000000UL
static void selftest(int64_t inst)
{
    static char b[2048];
    char *o = b;
    static const uint32_t want[5][3] = {{1, 0, 0}, {3, 1, 0}, {0, 3, 2}, {4, 2, 3}, {2, 0, 1}};
    int16_t *p = (int16_t *)TEST_AT; int32_t *q = (int32_t *)(TEST_AT + 0x100000UL);
    uint32_t keep = atomic_load(&live);
    for (uint32_t k = 0; k < 5; ++k) {
        RfxSet s = {want[k][0], want[k][1], want[k][2]};
        static RfxState t;
        t = (RfxState){0}; rfx_reset(&t);
        tone16(p, 8192); for (uint32_t i = 0; i < 8; ++i) rfx_run16(&t, &s, p + 2048 * i, 1024);
        o = fxh_put(o, "set "); for (uint32_t i = 0; i < 3; ++i) o = fxh_num(o, want[k][i]);
        o = fxh_put(o, " 16 "); o = fxh_hex(o, sum_bytes(p, 32768), 16);
        rfx_reset(&t); tone32(q, 8192); rfx_run32(&t, &s, q, 8192);
        o = fxh_put(o, " 32 "); o = fxh_hex(o, sum_bytes(q, 65536), 16); o = fxh_put(o, "\r\n");
    }
    /* the handler as the recorder would reach it: set 100, a main AAC stream, then a main and a second PCM stream */
    atomic_store(&live, 1u);
    uint32_t aac = rd32(AAC_MODE), pcm = rd32(PCM_MODE);
    if (!aac && !pcm) {
        static RfxState t;
        RfxSet s = {1, 0, 0};
        tone16(p, 8192); for (uint32_t i = 0; i < 8; ++i) on_sound(TEST_AT + 4096u * i, 4096u, COPY_MAIN, SITE_AAC + 4u);
        uint64_t x = sum_bytes(p, 32768);
        rfx_reset(&t); tone16(p, 8192); rfx_run16(&t, &s, p, 8192);
        o = fxh_put(o, x == sum_bytes(p, 32768) ? "aac same" : "aac DIFFERENT");
        tone32(q, 8192); on_sound((uint64_t)(uintptr_t)q, 65536u, COPY_MAIN, SITE_PCM + 4u); x = sum_bytes(q, 65536);
        rfx_reset(&t); tone32(q, 8192); rfx_run32(&t, &s, q, 8192);
        o = fxh_put(o, x == sum_bytes(q, 65536) ? " pcm same" : " pcm DIFFERENT");
        tone16(p, 1024); x = sum_bytes(p, 4096); on_sound(TEST_AT, 4096u, 0x40cfd0c4u, SITE_AAC + 4u);       /* playback */
        o = fxh_put(o, x == sum_bytes(p, 4096) ? " playback untouched" : " playback CHANGED");
        o = fxh_put(o, " takes "); o = fxh_num(o, atomic_load(&takes));
        /* through the installed page, called the way the two places call it */
        if (!inst) {
            register uint64_t x0 __asm__("x0") = TEST_AT, x1 __asm__("x1") = TEST_AT + 0x200000UL, x8 __asm__("x8") = (uint64_t)(uintptr_t)test_copy;
            register uint32_t w2 __asm__("w2") = 4096u;
            tone16((int16_t *)(TEST_AT + 0x200000UL), 1024);
            uint64_t to = CAVE_RECFX_HOOK, sp0, sp1;
            __asm__ volatile("mov %[a], sp\n blr %[to]\n mov %[b], sp" : [a] "=&r"(sp0), [b] "=&r"(sp1), "+r"(x0), "+r"(x1), "+r"(w2), "+r"(x8)
                             : [to] "r"(to) : "x3", "x4", "x5", "x6", "x7", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x30", "memory", "cc",
                               "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26",
                               "v27", "v28", "v29", "v30", "v31");
            x = sum_bytes(p, 4096);
            rfx_reset(&t); tone16(p, 1024); rfx_run16(&t, &s, p, 1024);
            o = fxh_put(o, x == sum_bytes(p, 4096) && sp0 == sp1 ? " page same" : " page DIFFERENT");
        }
    } else o = fxh_put(o, "modes are set, handler not run");
    atomic_store(&live, keep);
    o = fxh_put(o, "\r\ninstall "); o = fxh_hex(o, (uint64_t)inst, 16);
    for (uint32_t i = 0; i < SITES; ++i) { o = fxh_put(o, " "); o = fxh_hex(o, rd32(sites[i]), 8); }
    o = fxh_put(o, "\r\n");
    (void)fxh_save("RFXTEST.TXT", b, (uint32_t)(o - b));
}
