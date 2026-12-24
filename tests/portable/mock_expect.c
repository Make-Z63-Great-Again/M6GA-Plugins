/* What the native version 0.2.0 made of a picture (compiled with the old film.h, see run_tests.sh).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdlib.h>
#include "film.h"
#include "mock_expect.h"
int mock_expect(uint8_t *y, uint8_t *c, uint32_t stride, uint32_t w, uint32_t h, uint32_t flags, uint32_t posture)
{
    static FilmTables t; static FilmWork k; static int made;
    const char *s = getenv("MOCK_SET");
    FilmAir air;
    (void)flags; (void)posture;
    if (w < 640u || h < 400u || w > 8256u || h > 8256u) return 0;
    if (!made) { film_work_init(&k); film_tables(&t, s[0] - '0', s[1] - '0', s[2] - '0'); made = 1; }
    FilmImage im = {y, c, stride, stride, w, h, s[3] == 'C'};
    const int haze = film_haze_measure(&im, &t, &k, &air);
    film_rows(&im, &t, &k, haze ? &air : 0, 9u, 0, h);
    return 1;
}
