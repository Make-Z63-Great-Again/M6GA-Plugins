#!/usr/bin/env python3
"""Runs the sound pump of src/module.c on the PC against a made-up player that reads the ring in real time.
usage: pc_ring.py WORK_DIR (needs clang). SPDX-License-Identifier: GPL-2.0-or-later"""
import pathlib, subprocess, sys
here = pathlib.Path(__file__).resolve().parent.parent
s = (here / 'src/module.c').read_text(encoding='utf8')
part = s[s.index('#define SOUND_PLAY'):s.index('static void renew(void)')]
a, b = part.index('static void sound_install'), part.index('static uint32_t word(')
part = part[:a] + part[b:]
part = part.replace('static uint32_t word(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }', '')
part = part.replace('*(uint8_t *volatile const *)(uintptr_t)(SLOTS + 0x40u * i)', 'slot_buffer(i)')
part = part.replace('((uint32_t (*)(uint32_t, uint32_t, uint32_t, void *))(uintptr_t)SOUND_PLAY)', 'fake_play')
part = part.replace('((uint32_t (*)(void))(uintptr_t)SOUND_STOP)', 'fake_stop').replace('__asm__ volatile("dmb ish");', '')
part = part.replace('static uint8_t *ring;', 'static uint8_t ring[32768];')
c = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static double now; static uint32_t playing, queued, played, mixed, bad, silent, order_errors, last_value; static double from;
static uint32_t now_ms(void) { return (uint32_t)now; }
static void flush(const void *p, uint32_t n) { (void)p; (void)n; }
static struct { uint32_t sound; } keys_, *keys = &keys_;
static uint32_t word(uint64_t a); static uint8_t *slot_buffer(uint32_t i);
static uint32_t fake_play(uint32_t a, uint32_t b, uint32_t c, void *d) { (void)a; (void)b; (void)c; (void)d; playing = 1; queued = 1; from = now; return 1; }
static uint32_t fake_stop(void) { playing = 0; return 1; }
static void fxh_sleep(uint32_t ms) { now += ms; }
void snd_mix(int16_t *out, uint32_t frames) { ++mixed; for (uint32_t i = 0; i < 2 * frames; ++i) out[i] = (int16_t)(1 + mixed % 30000); }
''' + part + r'''
static uint32_t word(uint64_t a) { return a == SOUND_STATE ? playing : a == SOUND_NOW ? SOUND_ID : a >= SLOTS ? queued % CHUNKS : 3; }
static uint8_t *slot_buffer(uint32_t i) { return i == 0 && playing ? ring : 0; }
static void advance(double ms)
{   /* the player: a chunk every 10.667 ms, next one queued 2.7 ms before the end; looks at each chunk when it starts */
    for (double end = now + ms; now < end; now += 0.25) {
        if (!playing) continue;
        double t = now - from; uint32_t cur = (uint32_t)(t / (512. / 48.)), q = (uint32_t)((t + 2.7) / (512. / 48.)) + 1;
        queued = q;
        if (cur != played) { played = cur; const int16_t *p = (const int16_t *)(ring + cur % CHUNKS * CHUNK_BYTES);
            uint32_t v = (uint32_t)p[0]; for (uint32_t i = 0; i < 1024; ++i) if ((uint32_t)p[i] != v) { ++bad; break; }
            if (!v) ++silent; else { if (last_value && v != last_value + 1) ++order_errors; last_value = v; } }
    }
}
static void run(const char *name, int kind)
{
    playing = queued = played = mixed = bad = silent = order_errors = last_value = 0; now = 1000; sound_ok = sound_on = 1; sound_run = 0;
    last_try = last_pump = 0; gaps = starts = longest = 0; srand(1);
    for (int i = 0; i < 4000; ++i) {
        pump();
        advance(kind == 0 ? 28 : kind == 1 ? 5 + rand() % 40 : i % 50 == 49 ? 60 + rand() % 400 : 28);
    }
    printf("%-22s chunks %u silent %u repeated/skipped %u torn %u gaps %u longest %u\n", name, played, silent, order_errors, bad, gaps, longest);
    if (bad || (kind < 2 && (order_errors || gaps || silent > 4))) exit(1);
}
int main(void) { run("steady 28 ms", 0); run("5..44 ms", 1); run("stalls up to 460 ms", 2); sound_stop(); return playing; }
'''
w = pathlib.Path(sys.argv[1]); w.mkdir(parents=True, exist_ok=True)
(w / 'ring.c').write_text(c, encoding='utf8')
subprocess.run(['clang', '-O1', '-w', '-o', str(w / 'ring.exe'), str(w / 'ring.c')], check=True)
sys.exit(subprocess.run([str(w / 'ring.exe')]).returncode)
