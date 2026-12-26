/* Read a tiny layout through the production file checker and transaction sender. */
#include <assert.h>
#include <string.h>
#include "theme_file.c"
#include "theme_send.c"

static struct {
    ThemeHeader header;
    ThemeSection section;
    uint32_t layout[16]; /* screen header, one place and one move */
} input;
static uint32_t pos, commits, aborts;
int fxh_open(const char *path, int mode) { (void)path; assert(mode == HOST_READ); pos = 0u; return 1; }
int fxh_close(int fd) { (void)fd; return 0; }
int64_t fxh_seek(int fd, int64_t off) { (void)fd; return pos = (uint32_t)off; }
int fxh_read(int fd, void *dst, uint32_t n)
{
    (void)fd;
    if (pos >= sizeof input) return 0;
    if (n > sizeof input - pos) n = sizeof input - pos;
    memcpy(dst, (const uint8_t *)&input + pos, n);
    pos += n;
    return (int)n;
}
int fxh_stopping(void) { return 0; }
void fxh_sleep(uint32_t ms) { (void)ms; }
void fxh_log(const char *s) { (void)s; }
void fxh_log_num(const char *s, uint64_t v) { (void)s; (void)v; }
void fxh_log_hex(const char *s, uint64_t v) { (void)s; (void)v; }
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding)
{
    assert(!strcmp(name, PORT_THEME_SERVICE) && version == PORT_THEME_VERSION);
    *binding = 1u;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    static FxServiceReply r;
    (void)data;
    assert(binding == 1u);
    r = (FxServiceReply){0};
    if (reply) *reply = &r;
    if (op == PORT_THEME_BEGIN) r.value[0] = 7u;
    else if (op == PORT_THEME_COMMIT) ++commits;
    else if (op == PORT_THEME_ABORT) ++aborts;
    else assert(op == PORT_THEME_LAYOUT && bytes == sizeof(PortThemeLayout));
    return FX_OK;
}

int main(void)
{
    ThemeFile t;
    PortThemeInfo camera = {.icons = 1u, .parts = PORT_THEME_PART_LAYOUT, .piece_max = 4096u};
    uint32_t left;
    input.header = (ThemeHeader){.magic = FILE_MAGIC, .version = 3u, .bytes = 128u, .icons = 1u,
                                 .data_off = 128u, .layt_off = 128u};
    input.section = (ThemeSection){.magic = LAYT_MAGIC, .count = 1u, .bytes = sizeof input.layout};
    input.layout[1] = 1u | 1u << 16;
    input.layout[3] = 1u;
    crc_add(&input.section.crc, (const uint8_t *)input.layout, sizeof input.layout);
    assert(theme_check(&t, "test", &camera) == 0);
    assert(theme_send(&t, "test", "test", &camera, &left) == 0 && commits == 1u);
    /* The file was replaced between check and reopen. */
    input.layout[1] = 1u | (PORT_THEME_PLACES_MAX + 1u) << 16;
    assert(theme_send(&t, "test", "test", &camera, &left) == TH_LAYOUT);
    assert(aborts == 1u && commits == 1u);
    input.header.data_off = UINT32_MAX;
    input.header.data_bytes = 1u;
    assert(theme_header("test", &t.h, &camera) == TH_HEADER);
    return 0;
}
