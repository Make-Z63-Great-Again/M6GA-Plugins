#include <assert.h>
#include <string.h>
#include "module.c"

/* Only synthetic files. Drive the real polling loop past the capture deadline. */
static unsigned tick, taps, removals, saves;
static int fail_remove, fail_load, fail_save, ignore_remove;
static unsigned char pgm[100];
static int faces, read_only;
static char labels[ROWS][128];
static unsigned variant;
static int has_events, dsid_ok = 1;
static uint32_t dsid_value = 2u;
enum { EVENTS_BINDING = 99u };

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
int fxh_can_write(void) { return !read_only; }
int fxh_stopping(void) { return tick >= 2; }
uint32_t fxh_ms(void) { return tick == 2 ? 4000 : 100; }
void fxh_sleep(uint32_t ms) { (void)ms; ++tick; }
uint32_t fxh_presses(uint32_t row) { return tick && row == ROW_SAMPLES ? taps : 0; }
int fxh_gate_enabled(void) { return 1; }
int fxh_entry(const FxModuleServices *b, const FxhConfig *c) { (void)b; (void)c; return 0; }
FxResult fxh_open_service(const char *n, uint32_t v, uint64_t *b)
{
    if (!strcmp(n, "camera.events")) {
        if (!has_events) { *b = 0; return FX_CAPABILITY; }
        *b = EVENTS_BINDING;
        return FX_OK;
    }
    *b = v;
    return FX_OK;
}
FxResult fxh_call(uint64_t b, uint32_t op, const void *d, uint32_t n, const FxServiceReply **r)
{
    static FxServiceReply reply;
    if (b == EVENTS_BINDING) {
        if (op != 2u || n != 4u || *(const uint32_t *)d != 0x0600058du) return FX_ARGUMENT;
        if (!dsid_ok) return FX_STATE;
        memcpy(reply.data, &dsid_value, sizeof dsid_value);
        reply.bytes = sizeof dsid_value;
        *r = &reply;
        return FX_OK;
    }
    if (b != eyes_of || op != SUBJECTS_AREA || n != sizeof(SubjectsArea)) return FX_EMPTY;
    const SubjectsArea *q = d;
    assert(q->step == 1 && q->w * q->h <= (int)q->bytes);
    unsigned seed = 1234 + variant;
    uint8_t *pixels = (void *)(uintptr_t)q->address;
    for (int y = 0; y < q->h; ++y) for (int x = 0; x < q->w; ++x) {
        unsigned i = (y + q->y) * 160 + x + q->x;
        seed = 1664525u * seed + 1013904223u;
        *pixels++ = 20 + (i * 29u + i / 83u) % 158 + (seed >> 27);
    }
    SubjectsImage image = {.frame=q->frame, .bytes=q->w*q->h};
    memcpy(reply.data, &image, sizeof image);
    reply.bytes = sizeof image;
    *r = &reply;
    return FX_OK;
}
FxSdkClient *fxh_client(void) { return 0; }
const FxServiceModule *fxh_api(void) { return 0; }
FxResult fxh_wait_reply(const FxServiceReply **r) { (void)r; return FX_EMPTY; }
char *fxh_put(char *p, const char *s) { return strcpy(p, s) + strlen(s); }
char *fxh_num(char *p, uint64_t v) { (void)v; *p = 0; return p; }
char *fxh_hex(char *p, uint64_t v, uint32_t n) { (void)n; return fxh_num(p, v); }
void fxh_row(uint32_t row, const char *s) { assert(strlen(s) < sizeof labels[row]); strcpy(labels[row], s); }
void fxh_rows2(uint32_t row, const char *a, const char *b) { (void)row; (void)a; (void)b; }
int fxh_rows_show(void) { return 1; }

static void registration(void)
{
    eyes_of = 1; read_only = 1;
    pressed(ROW_REGISTER, 100);
    assert(!work && !saves && message && strstr(message, "存储卡"));
    read_only = 0; eyes_of = 0;
    pressed(ROW_REGISTER, 200); show();
    assert(work == REGISTERING && eyes_of && strstr(labels[ROW_REGISTER], "取景"));
    live = 1; look.written = 1; look.af_id = -1;
    subjects[0] = (Subject){.birth=9, .id=2, .parts=1, .part={{80,80,64,80,1}}};
    register_step(6200); show();
    assert(strstr(labels[ROW_STATE], "双眼"));
    register_step(47000); show();
    assert(!work && !saves && !people_count(&people) && strstr(labels[ROW_STATE], "双眼"));
    pressed(ROW_REGISTER, 48000);
    pressed(ROW_REGISTER, 48500);
    assert(!work && !saves && !strcmp(message, "已取消"));
    pressed(ROW_REGISTER, 49000);
    live = 1; look.width = look.height = 160;
    subjects[0].parts |= (1u << CLASS_EYE_A) | (1u << CLASS_EYE_B);
    subjects[0].part[CLASS_EYE_A] = (SubjectPart){68,68,6,5,1};
    subjects[0].part[CLASS_EYE_B] = (SubjectPart){92,68,6,5,1};
    for (unsigned i = 0; i < 4; ++i) {
        look.frame = i + 1;
        variant = i ? i - 1 : 0;  /* A duplicate cannot complete registration. */
        register_step(50000 + i * 800);
        if (i < 3) assert(work == REGISTERING && !saves);
    }
    assert(!work && saves == 1 && people.person[0].prints == PRINTS_MIN && people_valid(&people, sizeof people));
    pressed(ROW_PRIORITY, 54000); show();  /* PREFER_STATUS replies FX_EMPTY */
    assert(!priority && saves == 1 && strstr(labels[ROW_STATE], "对焦"));
    people = (People){0}; message = 0; live = saves = 0;
}

static void registration_detection_hint(void)
{
    /* People or Auto detection on: brief empty frames (after a shutter release or
     * menu exit) must never claim detection is off. */
    has_events = 1; dsid_ok = 1; dsid_value = 2u; events = detect_known = detect_ms = detect_val = 0; message = 0;
    pressed(ROW_REGISTER, 60000);
    assert(work == REGISTERING);
    live = 1; look.frame = 10; look.written = 0; look.width = look.height = 160;
    for (unsigned i = 0; i < 6; ++i) {
        register_step(60200u + i * 200u);
        show();
        assert(message && strcmp(message, "请开启人物侦测") != 0);
        assert(strstr(labels[ROW_STATE], "请开启人物侦测") == 0);
    }
    /* Auto (1) is also people detection on. */
    dsid_value = 1u;
    register_step(61500);
    show();
    assert(message && strcmp(message, "请开启人物侦测") != 0);
    /* Off (0): persistent absence reports detection off only after confirmation delay. */
    dsid_value = 0u;
    empty_ms = 0; register_step(62000);
    register_step(62100);
    assert(!message || strcmp(message, "请开启人物侦测") != 0);
    empty_ms = 62000u;
    register_step(63300);
    assert(message && !strcmp(message, "请开启人物侦测"));
    /* A failed refresh cannot confirm the previous Off value. */
    dsid_value = 2u; dsid_ok = 0;
    register_step(63900);
    assert(!strcmp(message, "未看到人脸, 请正对镜头"));
    register_step(65100);
    assert(!strcmp(message, "未看到人脸, 请正对镜头"));
    dsid_ok = 1;
    /* Animal detection: tell the user to choose People or Auto. */
    dsid_value = 3u;
    register_step(65700);
    assert(message && !strcmp(message, "主体侦测请设为人物或自动"));
    register_step(105001); show();
    assert(!work && !strcmp(labels[ROW_STATE], "状态: 未登记 请设为人物或自动"));

    /* Menu/frozen frame: status must guide back to live view, not show a stale hint. */
    pressed(ROW_REGISTER, 106000);
    message = "请开启人物侦测"; live = 0;
    register_step(106200);
    show();
    assert(strstr(labels[ROW_STATE], "回到拍摄画面") != 0);
    assert(strstr(labels[ROW_STATE], "请开启人物侦测") == 0);

    /* Older Port without camera.events: brief dropouts stay quiet, long ones report. */
    has_events = 0; events = detect_known = 0; events_retry_ms = 0;
    live = 1;
    empty_ms = 0;
    register_step(107000);
    assert(message && !strcmp(message, "未看到人脸, 请正对镜头"));
    register_step(108500);
    assert(message && !strcmp(message, "未看到人脸, 请正对镜头"));
    register_step(110500);
    assert(message && !strcmp(message, "请开启人物侦测"));

    /* Timeout prefers the last specific reason, never a leftover misleading one. */
    has_events = 1; events = 0; detect_known = 0; dsid_value = 2u;
    finish("已取消"); work = REGISTERING; work_ms = 1000; step_ms = 0; empty_ms = 0; message = 0; live = 1;
    look.written = 0;
    register_step(2500);
    assert(work == REGISTERING && message && !strcmp(message, "未看到人脸, 请正对镜头"));
    register_step(46500); show();
    assert(!work && !strcmp(labels[ROW_STATE], "状态: 未登记 未看到人脸"));

    finish("已取消");
    has_events = 0; events = detect_known = empty_ms = 0;
}

static void confirm_samples(void)
{
    pressed(ROW_SAMPLES, 5000);
    pressed(ROW_SAMPLES, 5300);
    assert(choice == 2);
    pressed(ROW_DELETE, 5600);
}

int main(void)
{
    registration();
    registration_detection_hint();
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
