#include <assert.h>
#include <string.h>
#include "module.c"

/* Only synthetic files. Drive the real polling loop past the capture deadline. */
static unsigned tick, taps, removals, saves;
static int fail_remove, fail_load, fail_save, ignore_remove;
static unsigned char pgm[100];
static int faces;

static unsigned index_of(const char *path)
{
    unsigned i = 10u * (path[4] - '0') + path[5] - '0';
    char expected[16];
    assert(i < SAMPLES_MAX || i == OVERVIEW);
    sample_name(expected, i);
    assert(!strcmp(path, expected));
    return i;
}
int fxh_load(const char *path, void *buf, uint32_t cap)
{
    if (!strcmp(path, "FACEREG.CFG")) {
        assert(cap >= FACEREG_CFG_BYTES);
        return facereg_cfg_encode(&(FaceregConfig){.samples = samples}, buf);
    }
    if (!strcmp(path, "FACES.DAT")) return faces;
    return fail_load ? -1 : pgm[index_of(path)];
}
int fxh_remove(const char *path)
{
    ++removals;
    if (fail_remove == (int)removals) return -1;
    if (!strcmp(path, "FACES.DAT")) faces = 0;
    else if (!ignore_remove) pgm[index_of(path)] = 0;
    return 0;
}
int fxh_save(const char *path, const void *buf, uint32_t len)
{
    assert(buf && len && (!strcmp(path, "FACEREG.CFG") || !strcmp(path, "FACES.DAT")));
    ++saves;
    return fail_save ? -1 : 0;
}
int fxh_wait_ui(uint32_t ms) { return !!ms; }
int fxh_stopping(void) { return tick >= 2; }
uint32_t fxh_ms(void) { return tick == 2 ? 4000 : 100; }
void fxh_sleep(uint32_t ms) { (void)ms; ++tick; }
uint32_t fxh_presses(uint32_t row) { return tick && row == ROW_SAMPLES ? taps : 0; }
int fxh_gate_enabled(void) { return 1; }
int fxh_entry(const FxModuleServices *b, const FxhConfig *c) { (void)b; (void)c; return 0; }
FxResult fxh_open_service(const char *n, uint32_t v, uint64_t *b) { (void)n; *b = v; return FX_OK; }
FxResult fxh_call(uint64_t b, uint32_t op, const void *d, uint32_t n, const FxServiceReply **r)
{ (void)b; (void)op; (void)d; (void)n; (void)r; return FX_EMPTY; }
FxSdkClient *fxh_client(void) { return 0; }
const FxServiceModule *fxh_api(void) { return 0; }
FxResult fxh_wait_reply(const FxServiceReply **r) { (void)r; return FX_EMPTY; }
char *fxh_put(char *p, const char *s) { return strcpy(p, s) + strlen(s); }
char *fxh_num(char *p, uint64_t v) { (void)v; *p = 0; return p; }
char *fxh_hex(char *p, uint64_t v, uint32_t n) { (void)n; return fxh_num(p, v); }
void fxh_row(uint32_t row, const char *s) { (void)row; (void)s; }
void fxh_rows2(uint32_t row, const char *a, const char *b) { (void)row; (void)a; (void)b; }
int fxh_rows_show(void) { return 1; }

static void confirm_samples(void)
{
    pressed(ROW_SAMPLES, 5000);
    pressed(ROW_SAMPLES, 5300);
    assert(choice == 2);
    pressed(ROW_DELETE, 5600);
}

int main(void)
{
    memset(pgm, 1, sizeof pgm);
    samples = SAMPLES_MAX;
    taps = 1;
    body();
    assert(samples == SAMPLES_MAX && !removals && !saves && !work && !choice && message);
    tick = 0; taps = 2; samples = 3;
    body();
    assert(samples == 3 && !removals && !saves && !work && !choice);
    tick = 0; taps = 1;
    body();
    assert(work == SAMPLING && !removals && !saves);
    pressed(ROW_SAMPLES, 4100);
    assert(!work && !choice);
    saves = 0;
    pressed(ROW_SAMPLES, 4200); pressed(ROW_SAMPLES, 4400); pressed(ROW_DELETE, 7500);
    assert(!removals && !saves && !confirm_ms);
    /* A clock reset or coalesced input cannot constitute an independent confirmation. */
    pressed(ROW_SAMPLES, 8100); pressed(ROW_SAMPLES, 8300); pressed(ROW_DELETE, 200);
    assert(samples == 3 && !removals && !saves && !choice);
    pressed(ROW_SAMPLES, 400); pressed(ROW_SAMPLES, 600); pressed(ROW_DELETE, 600);
    assert(samples == 3 && !removals && !saves && !choice);

    samples = SAMPLES_MAX;
    people.person[0].prints = PRINTS_MIN; faces = 1;
    /* A stale individual selection must never broaden to the only remaining person. */
    who = 2;
    pressed(ROW_DELETE, 1000); pressed(ROW_DELETE, 1400);
    assert(faces && people_count(&people) == 1 && !removals && !saves);
    who = 0;
    fail_remove = 1;
    confirm_samples();
    assert(removals == 1 && !saves && samples == SAMPLES_MAX && !strcmp(message, "保存失败"));
    fail_load = 1;
    confirm_samples();
    assert(removals == 1 && samples == SAMPLES_MAX && !saves);
    fail_load = 0; ignore_remove = 1;
    confirm_samples();
    assert(removals == 2 && samples == SAMPLES_MAX && !saves);
    ignore_remove = 0; fail_remove = removals + SAMPLES_MAX + 1;
    confirm_samples();
    assert(samples == SAMPLES_MAX && pgm[OVERVIEW] && !saves);
    fail_save = 1;
    confirm_samples();
    assert(samples == SAMPLES_MAX && saves == 1 && !strcmp(message, "保存失败"));
    fail_save = 0;
    confirm_samples();
    assert(!samples && !pgm[OVERVIEW] && saves == 2 && !strcmp(message, "样张已删除"));
    assert(faces && people_count(&people) == 1);

    pressed(ROW_DELETE, 6000); pressed(ROW_DELETE, 16000);
    assert(faces && people_count(&people) == 1);
    fail_remove = removals + 1;
    pressed(ROW_DELETE, 16400);
    assert(faces && people_count(&people) == 1 && !strcmp(message, "保存失败"));
    who = 1; people.person[1].prints = PRINTS_MIN; fail_save = 1;
    pressed(ROW_DELETE, 17000); pressed(ROW_DELETE, 17400);
    assert(who == 1 && people_count(&people) == 2 && !strcmp(message, "保存失败"));
    return 0;
}
