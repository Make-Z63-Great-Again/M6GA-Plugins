/* The theme page: reading the folder again keeps a choice that is waiting. */
#include <stdio.h>
#include <string.h>
#include "../plugins/theme/src/module.c"

uint8_t theme_buf[THEME_BUF], theme_buf2[THEME_BUF2];
static uint32_t now, presses[3], files, first = 1u, applied, sends, reverts, failures;
static uint32_t look = PORT_THEME_LOOK_THEME, key_on = 101u;
static uint32_t script, last_sel_step;
static char row0[80];

static void expect(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) ++failures; }

int32_t theme_query(PortThemeInfo *i) { memset(i, 0, sizeof *i); i->abi = 1u; i->look = look; i->key = key_on; return 0; }
int32_t theme_header(const char *path, ThemeHeader *h, const PortThemeInfo *c) {
    (void)c; memset(h, 0, sizeof *h); h->name[0] = path[7]; h->table_crc = 100u + (uint32_t)(path[7] - '0'); return 0; }
uint32_t theme_id(const ThemeHeader *h) { return h->table_crc; }
int32_t theme_check(ThemeFile *t, const char *path, const PortThemeInfo *c) { return theme_header(path, &t->h, c); }
int32_t theme_send(const ThemeFile *t, const char *p, const char *n, const PortThemeInfo *c, uint32_t *left) {
    (void)p; (void)n; (void)c; *left = 0u; key_on = applied = theme_id(&t->h); look = PORT_THEME_LOOK_THEME; ++sends; return 0; }
int32_t theme_revert(void) { look = 0u; key_on = applied = 0u; ++reverts; return 0; }
int32_t fxd_list(const char *d, uint32_t k, char (*names)[FXD_NAME_MAX], uint64_t *s, uint32_t max) {
    (void)d; (void)k; (void)s; (void)max;
    for (uint32_t i = 0u; i < files; ++i) { memcpy(names[i], "0.Z6T", 6u); names[i][0] = (char)('0' + first + i); }
    return (int32_t)files; }
int (*fxd_keep)(const char *);
int fxh_entry(const FxModuleServices *b, const FxhConfig *c) { (void)b; (void)c; return 0; }
FxResult fxh_open_service(const char *n, uint32_t v, uint64_t *b) { (void)n; (void)v; *b = 0u; return FX_CAPABILITY; }
FxResult fxh_call(uint64_t b, uint32_t o, const void *d, uint32_t n, const FxServiceReply **r) { (void)b; (void)o; (void)d; (void)n; (void)r; return FX_CAPABILITY; }
int fxh_load(const char *p, void *b, uint32_t c) { (void)p; (void)b; (void)c; return -1; }
int fxh_save(const char *p, const void *b, uint32_t n) { (void)p; (void)b; (void)n; return 0; }
int fxh_wait_ui(uint32_t m) { (void)m; return 1; }
void fxh_row(uint32_t r, const char *s) { (void)r; (void)s; }
void fxh_rows2(uint32_t r, const char *a, const char *b) { (void)a; if (r == ROW_THEME) snprintf(row0, sizeof row0, "%s", b); }
int fxh_rows_show(void) { return 1; }
uint32_t fxh_presses(uint32_t r) { return presses[r]; }
void fxh_log_clear(void) { }
void fxh_log(const char *s) { (void)s; }
void fxh_log_num(const char *s, uint64_t v) { (void)s; (void)v; }
void fxh_log_save(void) { }
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
char *fxh_num(char *o, uint64_t v) { return o + snprintf(o, 12u, "%u", (unsigned)v); }
int fxh_stopping(void) { return script > 9u; }
/* the user, one step each 100 ms */
void fxh_sleep(uint32_t ms) {
    now += ms;
    const uint32_t t = now - last_sel_step;
#define NEXT do { ++script; last_sel_step = now; } while (0)
    switch (script) {
    case 0: files = 3u; ++presses[ROW_THEME]; NEXT; break;                   /* 1 -> 2 */
    case 1: if (t >= 300u) { ++presses[ROW_READ]; NEXT; } break;             /* before it is applied */
    case 2: if (t >= 300u) { expect(applied == 102u && row0[0] == '2', "re-read keeps and applies the new choice"); ++presses[ROW_READ]; NEXT; } break;
    case 3: if (t >= 2000u) { expect(sends == 1u && row0[0] == '2', "re-read without a choice changes nothing"); presses[ROW_THEME] += 2u; NEXT; } break;   /* 3, own look */
    case 4: if (t >= 300u) { ++presses[ROW_READ]; NEXT; } break;
    case 5: if (t >= 300u) { expect(reverts == 1u && row0[0] == 'N', "the camera's own look is kept as well"); presses[ROW_THEME] += 3u; NEXT; } break;     /* 1, 2, 3 */
    case 6: if (t >= 300u) { files = 2u; ++presses[ROW_READ]; NEXT; } break;                                                                               /* file 3 removed */
    case 7: if (t >= 2000u) { expect(sends == 1u && row0[0] == 'N', "a removed file falls back to what is shown"); ++presses[ROW_THEME]; NEXT; } break;
    case 8: if (t >= 2000u) { expect(applied == 101u && sends == 2u, "a choice left alone applies itself"); ++presses[ROW_THEME]; NEXT; } break;
    case 9: if (t >= 300u) { first = 0u; files = 3u; ++presses[ROW_READ]; NEXT; } break;                                                        /* a new file sorts in front */
    default: break;
    }
}

int main(void) {
    files = 3u;
    body();
    /* the list moved by one: the waiting choice is followed by its key, not its place */
    list();
    expect(find(102u) == 2u && find(999u) == count, "a theme is found by its key");
    printf("%s theme-module\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
