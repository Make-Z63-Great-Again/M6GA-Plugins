/* Face registration (人脸登记) as a portable Fenestra module (facereg.wlm): register a few people, and let the autofocus
 * follow them first when the camera finds several.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The camera finds faces and eyes and gives each subject a number, but does not know who it is. The Port reads its
 * table and its small tracking image (include/port_subjects.h) and can ask the autofocus for one of the subjects it
 * has found (include/port_subject_prefer.h). This module compares: face_model.c two faces, people.c who it is.
 *
 * Rows:  "优先对焦: ..."  "登记人脸: ..."  "对象: ..."  "删除: ..."  "采集样张: ..."  "状态: ..."
 * Everything is off at first. What is kept is on the card only, in A:\FENESTRA:
 *   FACES.DAT             up to four people, 3..5 prints each (numbers made from a face, no picture)
 *   FACEREG.CFG           priority on or off, and for whom
 *   FACE00.PGM ..         only after "采集样张": small pictures to judge the comparison with, at most 24 and an overview
 * Deleting overwrites the file, then empties it; the card may still hold old copies elsewhere. */
#include "fxhost.h"
#include "people.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"

enum { ROW_PRIORITY, ROW_REGISTER, ROW_WHO, ROW_DELETE, ROW_SAMPLES, ROW_STATE, ROWS };
enum { PICTURE = 168, HEAD = 2560,                          /* side of a cut-out; text before a sample's picture */
       CLASS_FACE = 0, CLASS_HEAD = 2, CLASS_EYE_A = 4, CLASS_EYE_B = 5,
       LOOP_MS = 200, LEAVE_MS = 5000, REGISTER_MS = 40000, SAMPLE_MS = 2000, SAMPLES_MS = 60000,
       SAMPLES_ONCE = 8, SAMPLES_MAX = 24, OVERVIEW = 99, LEASE_MS = 1000, GONE_MS = 2000, CONFIRM_MS = 8000, CHOOSE_MS = 3000 };
enum { IDLE, REGISTERING, SAMPLING };

static People people;
static Track tracks[TRACKS_MAX];
static Subject subjects[SUBJECTS_MAX];
static SubjectsLook look;
static uint8_t file[HEAD + PICTURE * PICTURE];
static uint8_t *const picture = file + HEAD;
static uint64_t eyes_of, wishes;                            /* the two services */
static uint32_t priority, who, samples;                     /* who: 0 everybody, else person + 1 */
static uint32_t work, work_ms, step_ms, taken, live, live_frame, live_ms;
static uint32_t confirm_ms, choice, choice_ms;              /* a second press deletes; what the samples row will do */
static const char *message;                                 /* of the last registration, sampling or deletion */
static Person fresh;
static uint64_t fresh_birth;
static PreferStatus wish;
static uint32_t wished;

/* ---- the Port ---- */
static FxResult ask(uint64_t service, uint32_t op, const void *data, uint32_t bytes, void *out, uint32_t room)
{
    const FxServiceReply *r;
    if (!service) return FX_CAPABILITY;
    const FxResult e = fxh_call(service, op, data, bytes, &r);
    if (e != FX_OK) return e;
    if (r->bytes < room) return FX_INTEGRITY;
    for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    return FX_OK;
}
/* the camera's subjects; 0 when it has no new picture for a while, as in the menu and in playback */
static int see(void)
{
    const SubjectsBuffer q = {(uintptr_t)subjects, (uint32_t)sizeof subjects, 0u};
    if (ask(eyes_of, SUBJECTS_LOOK, &q, (uint32_t)sizeof q, &look, (uint32_t)sizeof look) != FX_OK || look.written > SUBJECTS_MAX) return live = 0;
    if (look.frame != live_frame) { live_frame = look.frame; live_ms = fxh_ms(); live = 1; }
    else if (fxh_ms() - live_ms > 600u) live = 0;
    return (int)live;
}
static int has(const Subject *s, uint32_t class) { return (int)(s->parts >> class & 1u) && s->part[class].w > 0 && s->part[class].h > 0; }
static int eyes(const Subject *s) { return has(s, CLASS_FACE) && has(s, CLASS_EYE_A) && has(s, CLASS_EYE_B); }

/* Cuts x0..x1, y0..y1 out of the tracking image of `frame` and tells its size and what became of the point 0, 0.
 * 0: not possible now. */
typedef struct { int32_t x, y, step, w, h; } Cut;
static int cut(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t frame, Cut *c)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > look.width) x1 = look.width;
    if (y1 > look.height) y1 = look.height;
    if (x1 - x0 < 16 || y1 - y0 < 16) return 0;
    int32_t step = 1;
    while (step < 8 && (x1 - x0 > PICTURE * step || y1 - y0 > PICTURE * step)) ++step;
    c->x = x0; c->y = y0; c->step = step; c->w = (x1 - x0) / step; c->h = (y1 - y0) / step;
    if (c->w > PICTURE || c->h > PICTURE) return 0;
    const SubjectsArea q = {.address = (uintptr_t)picture, .bytes = PICTURE * PICTURE, .frame = frame, .x = x0, .y = y0,
                            .w = c->w * step, .h = c->h * step, .step = (uint32_t)step};
    SubjectsImage r;
    return ask(eyes_of, SUBJECTS_AREA, &q, (uint32_t)sizeof q, &r, (uint32_t)sizeof r) == FX_OK && !r.torn;
}
/* the middle of a whole pixel in the tracking image, in 1/16 pixel of the cut-out */
static int32_t place(int32_t v, int32_t from, int32_t step) { return ((v - from) * 16 + 8) / step - 8; }

/* The eyes, left and right for an upright face: with the camera held upright the image is turned, and what is below
 * the eyes, the middle of the face, tells which way. */
typedef struct { const SubjectPart *left, *right; } Eyes;
static Eyes eyes_in_order(const Subject *s)
{
    const SubjectPart *a = &s->part[CLASS_EYE_A], *b = &s->part[CLASS_EYE_B], *f = &s->part[CLASS_FACE];
    const int32_t rx = b->x - a->x, ry = b->y - a->y, dx = 2 * f->x - a->x - b->x, dy = 2 * f->y - a->y - b->y;
    return rx * dy - ry * dx >= 0 ? (Eyes){a, b} : (Eyes){b, a};
}
/* the surroundings of a face, big enough to turn it: a square around the middle of the picture face_print() makes */
static int around_eyes(const Eyes e, Cut *c)
{
    const int32_t rx = e.right->x - e.left->x, ry = e.right->y - e.left->y, ax = rx < 0 ? -rx : rx, ay = ry < 0 ? -ry : ry;
    const int32_t d = ax > ay ? ax + ay * 2 / 5 : ay + ax * 2 / 5, r = d * 2 + 3;
    const int32_t mx = (e.left->x + e.right->x - ry) / 2, my = (e.left->y + e.right->y + rx) / 2;
    return cut(mx - r, my - r, mx + r, my + r, look.frame, c);
}
static uint32_t print_of(const Subject *s, FacePrint *f)
{
    Cut c;
    const Eyes e = eyes_in_order(s);
    const SubjectPart *a = e.left, *b = e.right;
    if (!around_eyes(e, &c)) return FACE_CUT;
    const FacePicture p = {picture, c.w, c.h, place(a->x, c.x, c.step), place(a->y, c.y, c.step), place(b->x, c.x, c.step), place(b->y, c.y, c.step)};
    return face_print(&p, f);
}

/* ---- the card ---- */
/* The file is empty afterwards. Its old place on the card is free but keeps the bytes until something else is written
 * there: the card service always writes to a new place, so overwriting with zeros from here would not reach them. */
static void drop(const char *name)
{
    uint8_t b[4];
    if (fxh_load(name, b, sizeof b) > 0) (void)fxh_remove(name);
}
static void sample_name(char *t, uint32_t i)
{
    char *o = fxh_put(t, "FACE");
    *o++ = (char)('0' + i / 10u); *o++ = (char)('0' + i % 10u);
    (void)fxh_put(o, ".PGM");
}
static void save_settings(void)
{
    const char b[6] = {(char)('0' + priority), (char)('0' + who), (char)('0' + samples / 10u), (char)('0' + samples % 10u), '\r', '\n'};
    (void)fxh_save("FACEREG.CFG", b, sizeof b);
}
static int save_people(void) { people_seal(&people); return fxh_save("FACES.DAT", &people, (uint32_t)sizeof people) == 0; }
static void load(void)
{
    char b[6] = {0};
    const int n = fxh_load("FACES.DAT", &people, (uint32_t)sizeof people);
    if (n <= 0 || !people_valid(&people, (uint32_t)n)) {
        if (n > 0) message = "登记资料不能用";
        for (uint32_t i = 0; i < sizeof people; ++i) ((uint8_t *)&people)[i] = 0u;
    }
    if (fxh_load("FACEREG.CFG", b, sizeof b) < 4) return;
    if (b[1] > '0' && b[1] <= (char)('0' + PEOPLE_MAX) && people.person[b[1] - '1'].prints) who = (uint32_t)(b[1] - '0');
    priority = b[0] == '1' && people_count(&people);
    if (b[2] >= '0' && b[2] <= '9' && b[3] >= '0' && b[3] <= '9') samples = (uint32_t)(b[2] - '0') * 10u + (uint32_t)(b[3] - '0');
    if (samples > SAMPLES_MAX) samples = SAMPLES_MAX;
}
static void delete_samples(void)
{
    char t[16];
    for (uint32_t i = 0; i < SAMPLES_MAX; ++i) { sample_name(t, i); drop(t); }
    sample_name(t, OVERVIEW); drop(t);
    samples = 0;
}

/* ---- the menu ---- */
static char *person_name(char *o, uint32_t i) { o = fxh_put(o, "人物 "); return fxh_num(o, i); }
static void show(void)
{
    char t[96], *o;
    fxh_rows2(ROW_PRIORITY, "优先对焦: ", priority ? "开启" : "关闭");
    o = fxh_put(t, "登记人脸: ");
    if (work == REGISTERING) { o = fxh_put(o, "进行中 "); o = fxh_num(o, fresh.prints); o = fxh_put(o, "/"); (void)fxh_num(o, PRINTS_MAX); }
    else { o = fxh_put(o, "已有 "); o = fxh_num(o, people_count(&people)); (void)fxh_put(o, " 人"); }
    fxh_row(ROW_REGISTER, t);
    o = fxh_put(t, "对象: ");
    if (who) (void)person_name(o, who); else (void)fxh_put(o, "全部");
    fxh_row(ROW_WHO, t);
    o = fxh_put(t, "删除: ");
    if (confirm_ms) (void)fxh_put(o, "再按一次确认"); else if (!people_count(&people) && !samples) (void)fxh_put(o, "没有资料");
    else if (who) (void)person_name(o, who); else (void)fxh_put(o, "全部资料");
    fxh_row(ROW_DELETE, t);
    o = fxh_put(t, "采集样张: ");
    if (work == SAMPLING) { o = fxh_put(o, "进行中 "); (void)fxh_num(o, taken); }
    else if (choice) (void)fxh_put(o, choice == 1u ? "开始, 8 张" : "删除样张");
    else { o = fxh_put(o, "已有 "); o = fxh_num(o, samples); (void)fxh_put(o, " 张"); }
    fxh_row(ROW_SAMPLES, t);

    o = fxh_put(t, "状态: ");
    if (!eyes_of) (void)fxh_put(o, "需要新版 Port");
    else if (work) (void)fxh_put(o, fxh_ms() - work_ms < LEAVE_MS || !live ? "请返回拍摄画面" : "请看着镜头");
    else if (message) (void)fxh_put(o, message);
    else if (!priority) (void)fxh_put(o, people_count(&people) ? "关闭" : "还没有登记");
    else if (wish.reason != PREFER_READY) (void)fxh_put(o, "对焦接口不可用");
    else if (!live) (void)fxh_put(o, "等待拍摄画面");
    else {
        const Track *best = 0;
        for (uint32_t i = 0; i < TRACKS_MAX; ++i) if (tracks[i].birth && tracks[i].who && (!who || who == tracks[i].who)) best = &tracks[i];
        if (best) {
            o = person_name(o, best->who);
            if (wish.last == PREFER_OTHER_MODE) { o = fxh_put(o, " 方式 "); (void)fxh_num(o, wish.mode); }   /* for the camera test */
            else (void)fxh_put(o, wish.last == PREFER_USERS_CHOICE ? " 手动优先" : wish.last == PREFER_NOT_OFFERED ? " 不可选" :
                             wish.last == PREFER_NOT_PEOPLE ? " 未检测人" : wish.last == PREFER_FOCUSING ? " 对焦中" : " 优先");
        } else {
            uint32_t s = TRACK_NEW, any = 0;
            for (uint32_t i = 0; i < TRACKS_MAX; ++i) if (tracks[i].birth) { const uint32_t v = track_state(&tracks[i], &people); any = 1; if (v == TRACK_UNSURE || s == TRACK_NEW) s = v; }
            (void)fxh_put(o, !any ? "没有看到人脸" : s == TRACK_UNSURE ? "不能确定" : s == TRACK_NOBODY ? "没有登记的人" : "正在辨认");
        }
    }
    fxh_row(ROW_STATE, t);
}

/* ---- looking, and telling the autofocus ---- */
static void forget(void) { for (uint32_t i = 0; i < TRACKS_MAX; ++i) tracks[i] = (Track){0}; }
static void release(void) { if (wished) (void)ask(wishes, PREFER_CLEAR, 0, 0u, &wish, (uint32_t)sizeof wish); wished = 0; }

static void recognise(uint32_t now)
{
    uint32_t budget = 2u;                                   /* comparisons in one round; each subject about once a second */
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) tracks[i].seen = 0;
    for (uint32_t i = 0; i < look.written; ++i) {
        const Subject *s = &subjects[i];
        if (!s->birth) continue;
        Track *t = track_find(tracks, s->id, s->birth);
        if (!t) continue;
        t->seen = 1; t->seen_ms = now;                      /* a turned head keeps what is known of it */
        if (!budget || !has(s, CLASS_FACE) || !eyes(s) || (t->next_ms && (int32_t)(now - t->next_ms) < 0)) continue;
        FacePrint f;
        --budget;
        t->next_ms = (now + (t->looks < LOOKS_NEEDED ? 500u : 1000u)) | 1u;
        if (print_of(s, &f) == FACE_GOOD) track_add(t, &people, &f);
    }
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) if (!tracks[i].seen && now - tracks[i].seen_ms > GONE_MS) tracks[i] = (Track){0};      /* or its number is somebody else's */
    tracks_judge(tracks, &people);
    const Track *best = 0;
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        const Track *t = &tracks[i];
        if (!t->seen || !t->who || (who && t->who != who)) continue;
        if (!best || t->id == wish.id || (best->id != wish.id && track_mean(t, t->who - 1u) > track_mean(best, best->who - 1u))) best = t;
    }
    if (best) {
        const PreferSubject q = {best->birth, best->id, LEASE_MS};
        if (ask(wishes, PREFER_SET, &q, (uint32_t)sizeof q, &wish, (uint32_t)sizeof wish) == FX_OK) wished = 1;
    }                                                       /* nobody: the last wish ends by itself */
}

/* the subject the camera itself has chosen, or the only one; 0 when it is not clear whom to register */
static const Subject *in_front(int need_eyes)
{
    const Subject *one = 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < look.written; ++i) {
        const Subject *s = &subjects[i];
        if (!(need_eyes ? eyes(s) : has(s, CLASS_FACE) || has(s, CLASS_HEAD))) continue;
        if (s->id == look.af_id) return s;
        one = s; ++n;
    }
    return n == 1u ? one : 0;
}

static void finish(const char *what) { work = IDLE; message = what; }
static void registered(void)
{
    if (fresh.prints < PRINTS_MIN) { finish("没有看清人脸"); return; }
    uint32_t to = PEOPLE_MAX, same = PEOPLE_MAX;
    int32_t best = FACE_SAME - 1;
    for (uint32_t i = 0; i < PEOPLE_MAX; ++i) {
        if (!people.person[i].prints) { if (to == PEOPLE_MAX) to = i; continue; }
        int32_t s = 0;
        for (uint32_t k = 0; k < fresh.prints; ++k) s += person_score(&people.person[i], &fresh.print[k]);
        s /= (int32_t)fresh.prints;
        if (s > best) { best = s; same = i; }
    }
    if (same < PEOPLE_MAX) to = same;                       /* registered already: the new prints replace the old ones */
    if (to == PEOPLE_MAX) { finish("已满, 请先删除"); return; }
    const Person was = people.person[to];
    people.person[to] = fresh;
    if (!save_people()) { people.person[to] = was; finish("保存失败"); return; }
    forget();
    static char t[32];
    (void)fxh_put(person_name(fxh_put(t, same < PEOPLE_MAX ? "已更新" : "已登记"), to + 1u), "");
    finish(t);
}
static void register_step(uint32_t now)
{
    if (now - work_ms > LEAVE_MS + REGISTER_MS) { registered(); return; }
    if (!live || now - work_ms < LEAVE_MS || (int32_t)(now - step_ms) < 0) return;
    const Subject *s = in_front(1);
    if (!s) return;
    FacePrint f;
    if (fresh_birth != s->birth) {                          /* somebody else, or lost for a moment: start again */
        fresh = (Person){0}; fresh_birth = s->birth;
    }
    if (print_of(s, &f) != FACE_GOOD) return;
    const int kept = person_add(&fresh, &f);
    if (kept < 0) { if (++taken > 6u) { taken = 0; fresh = (Person){0}; } }        /* the first one was a bad one */
    step_ms = now + 700u;
    if (fresh.prints == PRINTS_MAX) registered();
}

/* ---- pictures to judge the comparison with ---- */
static char *part_text(char *o, const Subject *s)
{
    o = fxh_put(o, "# subject "); o = fxh_num(o, (uint32_t)s->id); o = fxh_put(o, " role "); o = fxh_num(o, s->role); o = fxh_put(o, " birth "); o = fxh_num(o, s->birth);
    for (uint32_t c = 0; c < SUBJECT_CLASSES; ++c) {
        if (!(s->parts >> c & 1u)) continue;
        const int16_t v[4] = {s->part[c].x, s->part[c].y, s->part[c].w, s->part[c].h};
        o = fxh_put(o, " "); o = fxh_num(o, c); o = fxh_put(o, ":");
        for (uint32_t k = 0; k < 4u; ++k) { if (v[k] < 0) o = fxh_put(o, "-"); o = fxh_num(o, (uint32_t)(v[k] < 0 ? -v[k] : v[k])); if (k < 3u) o = fxh_put(o, ","); }
    }
    return fxh_put(o, "\n");
}
static int save_picture(uint32_t number, const Cut *c, const Subject *s, uint32_t now)
{
    static SubjectsEntry e;
    char name[16], *o = fxh_put((char *)file, "P5\n# facereg 0.3.0 model ");
    o = fxh_num(o, FACE_MODEL); o = fxh_put(o, " ms "); o = fxh_num(o, now); o = fxh_put(o, " frame "); o = fxh_num(o, look.frame);
    o = fxh_put(o, " image "); o = fxh_num(o, (uint32_t)look.width); o = fxh_put(o, "x"); o = fxh_num(o, (uint32_t)look.height);
    o = fxh_put(o, " from "); o = fxh_num(o, (uint32_t)c->x); o = fxh_put(o, ","); o = fxh_num(o, (uint32_t)c->y); o = fxh_put(o, " step "); o = fxh_num(o, (uint32_t)c->step);
    o = fxh_put(o, " af "); o = fxh_num(o, look.af_request); o = fxh_put(o, " "); o = fxh_num(o, look.af_mode); o = fxh_put(o, " "); o = fxh_num(o, (uint32_t)(look.af_id + 1)); o = fxh_put(o, "\n");
    if (s) o = part_text(o, s);
    else {
        for (uint32_t i = 0; i < look.written && i < 6u; ++i) o = part_text(o, &subjects[i]);
        if (ask(eyes_of, SUBJECTS_ENTRY, 0, 0u, &e, (uint32_t)sizeof e) == FX_OK) {
            o = fxh_put(o, "# entry");
            for (uint32_t i = 0; i < e.words && i < 104u; ++i) { o = fxh_put(o, " "); o = fxh_hex(o, e.raw[i], 8u); }
            o = fxh_put(o, "\n");
        }
    }
    o = fxh_num(o, (uint32_t)c->w); o = fxh_put(o, " "); o = fxh_num(o, (uint32_t)c->h); o = fxh_put(o, "\n255\n");
    const uint32_t head = (uint32_t)(o - (char *)file), bytes = (uint32_t)(c->w * c->h);
    if (head > HEAD) return 0;
    for (uint32_t i = 0; i < bytes; ++i) file[head + i] = picture[i];            /* towards the start: no overlap trouble */
    sample_name(name, number);
    return fxh_save(name, file, head + bytes) == 0;
}
static void sample_step(uint32_t now)
{
    if (now - work_ms > LEAVE_MS + SAMPLES_MS) { finish(taken ? "样张已保存" : "没有拍到人脸"); save_settings(); return; }
    if (!live || now - work_ms < LEAVE_MS || (int32_t)(now - step_ms) < 0) return;
    const Subject *s = in_front(0);
    Cut c;
    if (!s) return;
    if (!taken && !cut(0, 0, look.width, look.height, look.frame, &c)) return;
    if (!taken && !save_picture(OVERVIEW, &c, 0, now)) { finish("保存失败"); return; }
    if (eyes(s)) { if (!around_eyes(eyes_in_order(s), &c)) return; }
    else {
        const SubjectPart *p = &s->part[has(s, CLASS_FACE) ? CLASS_FACE : CLASS_HEAD];
        if (!cut(p->x - p->w, p->y - p->h, p->x + p->w, p->y + p->h, look.frame, &c)) return;
    }
    if (!save_picture(samples, &c, s, now)) { finish("保存失败"); save_settings(); return; }
    ++samples; ++taken; step_ms = now + SAMPLE_MS;
    if (taken == SAMPLES_ONCE || samples == SAMPLES_MAX) { finish("样张已保存"); save_settings(); }
}

/* ---- presses ---- */
static void begin(uint32_t what, uint32_t now)
{
    release(); forget();
    work = what; work_ms = now; step_ms = now; taken = 0; message = 0; fresh = (Person){0}; fresh_birth = 0;
}
static void delete_now(void)
{
    if (who) { people.person[who - 1u] = (Person){0}; }
    else { people = (People){0}; delete_samples(); }
    who = 0;
    release(); forget();
    int done = 1;
    if (people_count(&people)) done = save_people(); else { drop("FACES.DAT"); priority = 0; }
    save_settings();
    message = done ? "已删除" : "保存失败";
}
static void pressed(uint32_t row, uint32_t now)
{
    if (row != ROW_DELETE) confirm_ms = 0;
    if (row != ROW_SAMPLES) choice = 0;
    if (!eyes_of) return;
    if (work) {                                             /* any of the two rows ends it */
        if (row == ROW_REGISTER || row == ROW_SAMPLES) { if (work == SAMPLING) save_settings(); finish("已取消"); }
        return;
    }
    message = 0;
    if (row == ROW_PRIORITY) {
        if (!people_count(&people)) { message = "请先登记人脸"; return; }
        priority ^= 1u; forget(); save_settings();
        if (!priority) release();
        else (void)ask(wishes, PREFER_STATUS, 0, 0u, &wish, (uint32_t)sizeof wish);
    } else if (row == ROW_REGISTER) begin(REGISTERING, now);
    else if (row == ROW_WHO) {
        do who = (who + 1u) % (PEOPLE_MAX + 1u); while (who && !people.person[who - 1u].prints);
        release(); save_settings();
    } else if (row == ROW_DELETE) {
        if (!people_count(&people) && !samples) return;
        if (!confirm_ms) { confirm_ms = now | 1u; return; }
        confirm_ms = 0; delete_now();
    } else if (row == ROW_SAMPLES) {
        choice = (choice + 1u) % 3u; choice_ms = now;
        if (choice == 1u && samples >= SAMPLES_MAX) choice = 2u;
        if (choice == 2u && !samples) choice = 0u;
    }
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    (void)fxh_open_service(SUBJECTS_NAME, SUBJECTS_VERSION, &eyes_of);
    (void)fxh_open_service(PREFER_NAME, PREFER_VERSION, &wishes);
    if (ask(wishes, PREFER_STATUS, 0, 0u, &wish, (uint32_t)sizeof wish) != FX_OK) wish.reason = PREFER_FAILED;
    show();
    (void)fxh_rows_show();
    uint32_t presses[ROWS], last = fxh_ms(), said_ms = 0;
    const char *said = 0;
    for (uint32_t i = 0; i < ROWS; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(work || priority ? 100u : 200u);
        const uint32_t now = fxh_ms();
        uint32_t changed = 0;
        for (uint32_t i = 0; i < ROW_STATE; ++i) for (; presses[i] != fxh_presses(i); ++presses[i]) { pressed(i, now); changed = 1; }
        if (confirm_ms && (int32_t)(now - confirm_ms) > CONFIRM_MS) { confirm_ms = 0; changed = 1; }
        if (choice && now - choice_ms > CHOOSE_MS) {
            if (choice == 1u) begin(SAMPLING, now); else { delete_samples(); save_settings(); message = "样张已删除"; }
            choice = 0; changed = 1;
        }
        if ((work || priority) && now - last >= LOOP_MS) {
            last = now; changed = 1;
            (void)see();
            if (work == REGISTERING) register_step(now);
            else if (work == SAMPLING) sample_step(now);
            else if (live) recognise(now);
            else forget();
        }
        if (message != said) { said = message; said_ms = now; }
        if (message && priority && now - said_ms > 8000u) { message = 0; changed = 1; }    /* back to what goes on */
        if (changed) show();
    }
    release();
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "facereg", .body = body, .rows = ROWS, .status_rows = 1u << ROW_STATE, .place = FXH_PLACE_FOCUS,
                                .title = "人脸登记", .title_en = "Face registration"};
    return fxh_entry(base, &c);
}
