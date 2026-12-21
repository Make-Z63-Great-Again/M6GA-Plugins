/* DOOM's engine and picture code on the PC: runs demos or a list of button presses with a clock of its own and
 * writes pictures of the camera's screen layer. SPDX-License-Identifier: GPL-2.0-or-later
 * usage: pcdoom WAD FOLDER ZONE_KIB SCRIPT|- [doom arguments]
 * SCRIPT: "MS:HELD[:DIAL]" (HELD hex, see plat.h), "MS:shot=NAME", "MS:quit", separated by commas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "video.h"
int pc_argc; char **pc_argv;
static FILE *files[8]; static uint32_t now_us, frames; static int zone_kib; static char *script; static uint32_t heap, heap_max;
static uint8_t colour[SCR_H * C_STRIDE], alpha[SCR_H * A_STRIDE]; static int cleared; static uint64_t hash = 1469598103934665603ull;
int plat_open(const char *p, int w) { for (int i = 1; i < 8; ++i) if (!files[i]) return (files[i] = fopen(p, w ? "wb" : "rb")) ? i : -1; return -1; }
int plat_read(int f, void *b, int n) { return (int)fread(b, 1, (size_t)n, files[f]); }
int plat_write(int f, const void *b, int n) { return (int)fwrite(b, 1, (size_t)n, files[f]); }
int plat_seek(int f, int o) { return fseek(files[f], o, SEEK_SET) ? -1 : o; }
int plat_size(int f) { long a = ftell(files[f]); fseek(files[f], 0, SEEK_END); long n = ftell(files[f]); fseek(files[f], a, SEEK_SET); return (int)n; }
int plat_close(int f) { int r = fclose(files[f]); files[f] = 0; return r; }
void *plat_alloc(uint32_t n) { uint64_t *p = malloc(n + 16); if (!p) return 0; p[0] = n; heap += n; if (heap > heap_max) heap_max = heap; memset(p + 2, 0xa5, n); return p + 2; }
void plat_free(void *p) { if (p) { uint64_t *q = (uint64_t *)p - 2; heap -= (uint32_t)q[0]; free(q); } }
void *plat_zone(int *n) { *n = zone_kib * 1024; return plat_alloc((uint32_t)*n); }
uint32_t plat_ms(void) { now_us += 3; return now_us / 1000u; }
void plat_sleep(uint32_t ms) { now_us += ms * 1000u; }
void plat_log(const char *t) { fputs(t, stdout); }
int plat_stop(void) { return 0; }
static void ppm(const char *name)
{
    FILE *f = fopen(name, "wb"); fprintf(f, "P6\n%u %u\n255\n", SCR_W, SCR_H);
    for (uint32_t y = 0; y < SCR_H; ++y) for (uint32_t x = 0; x < SCR_W; ++x) {
        const uint8_t *q = colour + y * C_STRIDE + (x >> 1) * 4u;
        int Y = 256 * q[x & 1], u = q[2] - 128, v = q[3] - 128, c[3] = {(Y + 359 * v + 128) >> 8, (Y - 88 * u - 183 * v + 128) >> 8, (Y + 454 * u + 128) >> 8};
        for (int i = 0; i < 3; ++i) fputc(c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i], f);
    }
    fclose(f);
}
static unsigned long long state = 1469598103934665603ull;
int plat_keys(PlatKeys *k)
{
    while (script && *script) {
        char *e; uint32_t at = (uint32_t)strtoul(script, &e, 10);
        if (now_us / 1000u < at || *e != ':') return 0;
        char item[80]; size_t n = strcspn(++e, ","); memcpy(item, e, n); item[n] = 0; script = e + n + (e[n] == ',');
        if (!strncmp(item, "shot=", 5)) { ppm(item + 5); continue; }
        if (!strcmp(item, "quit")) { printf("frames %u state %016llx picture %016llx heap %u ms %u\n", frames, state, (unsigned long long)hash, heap_max, now_us / 1000u); fflush(stdout); exit(0); }
        k->held = (uint32_t)strtoul(item, &e, 16); k->dial = *e == ':' ? atoi(e + 1) : 0;
        return 1;
    }
    return 0;
}
static void none(const void *p, uint32_t n) { (void)p; (void)n; }
void plat_palette(const uint8_t *p) { vid_palette(p); for (int i = 0; i < 768; ++i) hash = (hash ^ p[i]) * 1099511628211ull; }
/* The game's own state. Pictures of two runs may differ in a pixel: the original draws a byte from past the end of a
   sprite column now and then (R_DrawColumn, index -1 & 127), and what lies there can be an address. */
unsigned long long pc_state(void);
void plat_frame(const uint8_t *s)
{
    state = (state ^ pc_state()) * 1099511628211ull;
    if (!cleared) { vid_clear(colour, alpha, none); cleared = 1; }
    vid_draw(colour, s, none); ++frames; now_us += 5000;
    static FILE *all; if (!all && getenv("FRAMES")) all = fopen(getenv("FRAMES"), "wb");      /* every picture, to compare runs */
    if (all) fwrite(s, 1, 64000, all);
    static FILE *snd; static uint32_t heard; if (!snd && getenv("SOUND")) snd = fopen(getenv("SOUND"), "wb");               /* raw 48 kHz stereo */
    uint32_t want = (uint32_t)((uint64_t)now_us * 48u / 1000u);
    if (want - heard > 9600u) heard = want - 9600u;
    while (heard < want) { int16_t b[512 * 2]; uint32_t n = want - heard > 512u ? 512u : want - heard; snd_mix(b, n); if (snd) fwrite(b, 4, n, snd); heard += n; }
    for (int i = 0; i < 64000; ++i) hash = (hash ^ s[i]) * 1099511628211ull;
}
int main(int c, char **v)
{
    if (c < 5) return 2;
    for (uint32_t t = 0; t < 200u; ++t) {                   /* pack and unpack on made-up planes */
        static uint32_t a[4096], b[4096], o[9000]; uint32_t n = 1u + (uint32_t)rand() % 4096u;
        for (uint32_t i = 0; i < n; ++i) a[i] = (uint32_t)rand() % (1u + t % 5u);
        uint32_t k = vid_pack((uint8_t *)a, n * 4u, o, 9000u); memset(b, 0xee, sizeof b); vid_unpack((uint8_t *)b, n * 4u, o);
        if (!k || memcmp(a, b, n * 4u)) { puts("pack test failed"); return 1; }
    }
    zone_kib = atoi(v[3]); script = strcmp(v[4], "-") ? v[4] : 0; pc_argv = v + 4; pc_argc = c - 4;
    int r = doom_run(v[1], v[2]);
    printf("end %d '%s' frames %u hash %016llx heap %u\n", r, doom_error, frames, (unsigned long long)hash, heap_max);
    return r;
}
