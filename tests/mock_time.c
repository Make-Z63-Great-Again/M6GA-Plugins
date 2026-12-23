/* SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
/* Longest time the module ran without giving control back, over one run of the mock. Link with
 * -Wl,--wrap=fenestra_module_entry. SLICE_LIMIT_US (environment): the program ends with 1 when it took longer. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
int __real_fenestra_module_entry(const void *base);
static double longest;
static uint32_t at, number;
static void report(void)
{
    const char *limit = getenv("SLICE_LIMIT_US");
    printf("longest run %.0f us (run %u of %u)\n", longest, (unsigned)at, (unsigned)number);
    if (limit && longest > atof(limit)) { printf("FAIL a run took more than %s us\n", limit); fflush(stdout); _Exit(1); }
}
int __wrap_fenestra_module_entry(const void *base)
{
    LARGE_INTEGER a, b, f;
    if (!number++) atexit(report);
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    const int r = __real_fenestra_module_entry(base);
    QueryPerformanceCounter(&b);
    const double us = (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)f.QuadPart;
    if (us > longest) { longest = us; at = number; }
    return r;
}
