/* Host replay. Input and outputs are packed little-endian RGB16, without headers. */
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "vcl_lut3d.h"

static vcl_lut3d_state grid;

static int read_cube(void *file, uint8_t *dst, uint32_t cap)
{
    int n = (int)fread(dst, 1, cap, file);
    return ferror(file) ? -1 : n;
}

int main(int argc, char **argv)
{
    const uint16_t one = 1;
    if (argc != 3 || *(const uint8_t *)&one != 1 || argv[1][0] < '0' ||
        argv[1][0] > '1' || argv[1][1])
        return 1;
    FILE *cube = fopen(argv[2], "rb");
    if (!cube)
        return 2;
    vcl_lut3d_init(&grid);
    int result = vcl_lut3d_parse_stream(&grid, read_cube, cube, NULL);
    if (fclose(cube) || result)
        return 3;
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) < 0 || _setmode(_fileno(stdout), _O_BINARY) < 0)
        return 4;
#endif
    /* One 64-pixel input line produces a monitor line followed by a record line. */
    uint16_t src[3 * 64], mapped[3 * 64];
    size_t bytes;
    while ((bytes = fread(src, 1, sizeof(src), stdin)) != 0) {
        vcl_lut3d_outputs out;
        if (bytes != sizeof(src) || !vcl_lut3d_render_rgb16(&grid, grid.generation,
                argv[1][0] - '0', 100, src, 64, mapped, 64, &out) ||
            fwrite(out.monitor, 1, bytes, stdout) != bytes ||
            out.record != src || fwrite(out.record, 1, bytes, stdout) != bytes)
            return 5;
    }
    return ferror(stdin) || fflush(stdout) != 0;
}
