/* Read a tiny layout through the production file checker and transaction sender. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "theme_file.c"
#include "theme_send.c"
#include "theme_text.c"

static struct {
    ThemeHeader header;
    ThemeSection section;
    uint32_t layout[16]; /* screen header, one place and one move */
} input;
static uint32_t pos, commits, aborts;
static uint8_t sample[420];
static int use_sample, fail_commit;
static uint32_t registered, removed, motions;
int fxh_open(const char *path, int mode) { (void)path; assert(mode == HOST_READ); pos = 0u; return 1; }
int fxh_close(int fd) { (void)fd; return 0; }
int64_t fxh_seek(int fd, int64_t off) { (void)fd; return pos = (uint32_t)off; }
int fxh_read(int fd, void *dst, uint32_t n)
{
    (void)fd;
    const uint32_t size = use_sample ? sizeof sample : sizeof input;
    if (pos >= size) return 0;
    if (n > size - pos) n = size - pos;
    memcpy(dst, (use_sample ? sample : (const uint8_t *)&input) + pos, n);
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
    if (!strcmp(name, "z63.menu") && version == 1) { *binding = 2; return FX_OK; }
    assert(!strcmp(name, PORT_THEME_SERVICE) && version == PORT_THEME_VERSION);
    *binding = 1u;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    static FxServiceReply r;
    r = (FxServiceReply){0};
    if (reply) *reply = &r;
    if (binding == 2) {
        assert(op >> 8 == 3);
        if ((op & 255) == OVERRIDE_TEXT) {
            const TextOverride *t = data;
            assert(bytes == sizeof *t && t->group == 2 && t->page == 278 && t->row == 12729 && t->zh[0]);
            r.value[0] = ++registered;
        } else if ((op & 255) == UNREGISTER) ++removed;
        else assert((op & 255) == BATCH_BEGIN || (op & 255) == BATCH_COMMIT);
        return FX_OK;
    }
    assert(binding == 1u);
    if (op == PORT_THEME_BEGIN) r.value[0] = 7u;
    else if (op == PORT_THEME_COMMIT) { if (fail_commit) return FX_STATE; ++commits; }
    else if (op == PORT_THEME_COLOURS) assert(bytes == 24 && ((const PortThemeColours *)data)->colour[0].number == 39);
    else if (op == PORT_THEME_MOTION) {
        const PortThemeMotion *m = data;
        assert(bytes == sizeof *m && m->transaction == 7 && m->count == 1 && m->item[0].slot == 39);
        ++motions;
    }
    else if (op == PORT_THEME_REVERT) assert(removed == 2);
    else if (op == PORT_THEME_ABORT) ++aborts;
    else assert(op == PORT_THEME_LAYOUT && bytes == sizeof(PortThemeLayout));
    return FX_OK;
}

int main(int argc, char **argv)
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
    if (argc == 2) {
        FILE *fp = fopen(argv[1], "rb");
        assert(fp && fread(sample, 1, sizeof sample, fp) == sizeof sample && fgetc(fp) == EOF);
        fclose(fp);
        use_sample = 1;
        camera.icons = 6626; camera.icon_table_crc = 0xaa8c3d5b; camera.colours = 561;
        camera.parts = PORT_THEME_PART_COLOURS;
        assert(theme_check(&t, "sample", &camera) == TH_NO_SERVICE);
        camera.parts |= PORT_THEME_PART_MOTION;
        assert(theme_check(&t, "sample", &camera) == 0);
        fail_commit = 1;
        assert(theme_send(&t, "sample", "Carbon", &camera, &left) == TH_REFUSED);
        assert(registered == 1 && removed == 1 && motions == 1);
        fail_commit = 0;
        assert(!theme_send(&t, "sample", "Carbon", &camera, &left));
        assert(registered == 2 && commits == 2 && motions == 2 && !left);
        assert(!theme_revert());
        sample[148] ^= 1;
        assert(theme_check(&t, "sample", &camera) == TH_SECTION);
        sample[132] = 9;
        assert(theme_check(&t, "sample", &camera) == TH_SECTION);
    }
    return 0;
}
