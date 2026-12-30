/* Face registration (人脸登记) as a portable Fenestra module (facereg.wlm): register a few people, and let the autofocus
 * follow them first when the camera finds several.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The camera finds faces and eyes and gives each subject a number, but does not know who it is. The Port reads its
 * table and its small tracking image (include/port_subjects.h) and can ask the autofocus for one of the subjects it
 * has found (include/port_subject_prefer.h). This module compares: face_model.c two faces, people.c who it is.
 * Optional service camera.display.scene v1 (with FX_SCENE_CAP_VIEW) draws lightweight 4-corner brackets over the
 * recognized target when enabled; if absent, facereg degrades gracefully to menu/AF-priority mode.
 *
 * Rows:  "优先对焦: ..."  "登记人脸: ..."  "对象: ..."  "删除: ..."  "测试样张: ..."  "调试显示: ..."  "状态: ..."
 * Everything is off at first. What is kept is on the card only, in A:\FENESTRA:
 *   FACES.DAT             up to four people, 3 new prints each (reads up to 5, no picture)
 *   FACEREG.CFG           settings with CRC-16 checksum (backward compatible with legacy 4-byte format)
 *   FACE00.PGM ..         only after "测试样张": small pictures to judge the comparison with, at most 24 and an overview
 * Deleting empties the file; the card may still hold old copies elsewhere. */
#include "fxhost.h"
#include "fenestra_z63_menu3.h"
#include "people.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"
#include "port_scene_view.h"

enum { ROW_PRIORITY, ROW_REGISTER, ROW_WHO, ROW_DELETE, ROW_SAMPLES, ROW_DEBUG, ROW_STATE, ROWS };
enum { PICTURE = 168, HEAD = 2560,                          /* side of a cut-out; text before a sample's picture */
       CLASS_FACE = 0, CLASS_HEAD = 2, CLASS_EYE_A = 4, CLASS_EYE_B = 5,
       LOOP_MS = 200, LEAVE_MS = 5000, REGISTER_MS = 45000, SAMPLE_MS = 2000, SAMPLES_MS = 60000,
       SAMPLES_ONCE = 8, SAMPLES_MAX = 24, OVERVIEW = 99, LEASE_MS = 1000, CONFIRM_MS = 8000, CHOOSE_MS = 3000,
       VIEW_MS = 200 };
enum { IDLE, REGISTERING, SAMPLING };

/* Optional camera.events v1 read-only DSID query (not a required binding so older
 * Ports still run). AF subject detection key 0x0600058d: Off=0, Auto=1, People=2,
 * Animal=3, Vehicle=4, Birds=5, Airplanes=6. */
enum { EVENTS_VERSION = 1u, EVENTS_SETTING_GET = 2u, SUBJECT_KEY = 0x0600058du };
enum { DETECT_OFF = 0u, DETECT_AUTO = 1u, DETECT_PEOPLE = 2u, DETECT_LAST = 6u };
enum { EMPTY_CONFIRM_MS = 1200u, EMPTY_LEGACY_MS = 3000u, DETECT_POLL_MS = 500u, EVENTS_RETRY_MS = 5000u };

#define COLOR_LOCKED 0x22ff66u
#define COLOR_OCCLUDED 0xffe066u

static People people;
static Track tracks[TRACKS_MAX];
static TargetLock picker;
static Subject subjects[SUBJECTS_MAX];
static SubjectsLook look;
static uint8_t file[HEAD + PICTURE * PICTURE];
static uint8_t *const picture = file + HEAD;
static uint64_t eyes_of, wishes, scene, events;             /* subjects/prefer required; scene/events optional */
static uint32_t scene_tried, scene_able, scene_refused, scene_drawn, scene_live, scene_view_ms;
static uint32_t empty_ms, detect_known, detect_val, detect_ms, events_retry_ms;
static FxSceneView scene_view;
static FxSceneCommand scene_cmd[FACEREG_CORNER_RECTS + 1u];
static uint32_t priority, who, samples, debug_mode;         /* who: 0 everybody, else person + 1 */
static uint32_t work, work_ms, step_ms, taken, live, live_frame, live_ms;
static uint32_t confirm_ms, choice, choice_ms;              /* a second press deletes; what the samples row will do */
static const char *message;                                 /* of the last registration, sampling or deletion */
static const char save_failed[] = "保存失败";
static const char af_failed[] = "优先对焦不可用";
static const char face_missing[] = "未看到人脸, 请正对镜头";
static const char wrong_subject[] = "主体侦测请设为人物或自动";
static Person fresh;
static uint64_t fresh_birth;
static int32_t fresh_id;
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
    if (ask(eyes_of, SUBJECTS_LOOK, &q, (uint32_t)sizeof q, &look, (uint32_t)sizeof look) != FX_OK ||
        !look.frame || look.written > SUBJECTS_MAX) return live = 0;
    if (look.frame != live_frame) {
        /* The first image after OK may still be the frozen menu frame. */
        live = work != REGISTERING || live_frame != 0u;
        live_frame = look.frame; live_ms = fxh_ms();
    }
    else if (fxh_ms() - live_ms > 600u) live = 0;
    return (int)live;
}
static int has(const Subject *s, uint32_t class) { return (int)(s->parts >> class & 1u) && s->part[class].w > 0 && s->part[class].h > 0; }
static int eyes(const Subject *s) { return has(s, CLASS_FACE) && has(s, CLASS_EYE_A) && has(s, CLASS_EYE_B); }

/* ---- optional camera.display.scene corner brackets ---- */
static void scene_hide(void)
{
    if (scene && scene_drawn) (void)fxh_call(scene, FX_SCENE_HIDE, 0, 0u, 0);
    scene_drawn = 0u;
}
static void scene_prepare(void)
{
    if (scene_tried || scene_refused) return;
    scene_tried = 1u;
    const FxResult open_e = fxh_open_service("camera.display.scene", 1u, &scene);
    if (open_e != FX_OK || !scene) { scene = 0u; scene_refused = 1u; return; }
    FxSceneInfo info;
    if (ask(scene, FX_SCENE_QUERY, 0, 0u, &info, (uint32_t)sizeof info) != FX_OK) {
        scene_refused = 1u;
        return;
    }
    const uint32_t need = FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW;
    scene_able = (info.capabilities & need) == need && info.max_commands > FACEREG_CORNER_RECTS;
    if (!scene_able) scene_refused = 1u;
}
static void scene_draw_target(const Track *target, uint32_t now)
{
    if (!(debug_mode & FACEREG_DBG_BOX) || !priority || work || !live) {
        scene_hide();
        return;
    }
    if (!scene_tried) scene_prepare();
    if (!scene_able || scene_refused || !scene) return;
    if (!scene_view_ms || now - scene_view_ms >= VIEW_MS) {
        const FxServiceReply *r;
        scene_view_ms = now | 1u;
        if (fxh_call(scene, FX_SCENE_VIEW, 0, 0u, &r) != FX_OK || fx_sdk_scene_take_view(r, &scene_view) != FX_OK) {
            scene_live = 0u;
            scene_drawn = 0u;
            return;
        }
        scene_live = (scene_view.flags & FX_SCENE_VIEW_LIVE) != 0u;
    }
    if (!scene_live || !target || !target->birth || !look.width || !look.height) {
        scene_hide();
        return;
    }
    const Subject *sub = 0;
    for (uint32_t i = 0; i < look.written; ++i) {
        if (subjects[i].birth == target->birth && subjects[i].id == target->id) { sub = &subjects[i]; break; }
    }
    if (!sub) { scene_hide(); return; }
    const uint32_t cls = has(sub, CLASS_FACE) ? CLASS_FACE : has(sub, CLASS_HEAD) ? CLASS_HEAD : SUBJECT_CLASSES;
    if (cls >= SUBJECT_CLASSES) { scene_hide(); return; }
    const SubjectPart *pt = &sub->part[cls];
    FaceregRect rects[FACEREG_CORNER_RECTS];
    const uint32_t n = facereg_corner_brackets(pt->x, pt->y, pt->w, pt->h,
                                               look.width, look.height,
                                               scene_view.x, scene_view.y, scene_view.w, scene_view.h,
                                               rects);
    if (!n) { scene_hide(); return; }
    const uint32_t rgb = picker.lock_occluded ? COLOR_OCCLUDED : COLOR_LOCKED;
    scene_cmd[0] = (FxSceneCommand){FX_SCENE_CLEAR, 0u, 0u, 0u, FX_SCENE_CLEAR_TRANSPARENT, 0u};
    for (uint32_t i = 0; i < n; ++i)
        scene_cmd[i + 1u] = fx_scene_rectangle(rects[i].x, rects[i].y, rects[i].w, rects[i].h, rgb);
    if (fx_sdk_scene_submit_global(fxh_client(), fxh_api(), scene, scene_view.width, scene_view.height, scene_cmd, n + 1u) == FX_OK) {
        const FxServiceReply *r;
        if (fxh_wait_reply(&r) == FX_OK) scene_drawn = 1u;
        else scene_live = 0u;
    }
}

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
    return ask(eyes_of, SUBJECTS_AREA, &q, (uint32_t)sizeof q, &r, (uint32_t)sizeof r) == FX_OK &&
           !r.torn && r.frame == frame && r.bytes == (uint32_t)(c->w * c->h);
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
static int drop(const char *name)
{
    uint8_t b;
    const int n = fxh_load(name, &b, 1u);
    return n == 0 || (n > 0 && !fxh_remove(name) && fxh_load(name, &b, 1u) == 0);
}
static void sample_name(char *t, uint32_t i)
{
    char *o = fxh_put(t, "FACE");
    *o++ = (char)('0' + i / 10u); *o++ = (char)('0' + i % 10u);
    (void)fxh_put(o, ".PGM");
}
static int save_settings(void)
{
    char b[FACEREG_CFG_BYTES];
    const FaceregConfig cfg = {priority, who, samples, debug_mode, 0u};
    const uint32_t n = facereg_cfg_encode(&cfg, b);
    if (n && !fxh_save("FACEREG.CFG", b, n)) return 1;
    message = save_failed;
    return 0;
}
static int save_people(void) { people_seal(&people); return fxh_save("FACES.DAT", &people, (uint32_t)sizeof people) == 0; }
static void load(void)
{
    char b[FACEREG_CFG_BYTES + 4u] = {0};
    const int n = fxh_load("FACES.DAT", &people, (uint32_t)sizeof people);
    if (n <= 0 || !people_valid(&people, (uint32_t)n)) {
        if (n > 0) message = "登记数据不能用";
        for (uint32_t i = 0; i < sizeof people; ++i) ((uint8_t *)&people)[i] = 0u;
    }
    const int cn = fxh_load("FACEREG.CFG", b, sizeof b);
    if (cn <= 0) return;
    FaceregConfig cfg = {0};
    if (!facereg_cfg_decode(b, (uint32_t)cn, SAMPLES_MAX, &cfg)) {
        message = "配置校验失败, 已重置";
        priority = 0u; who = 0u; samples = 0u; debug_mode = FACEREG_DBG_OFF;
        return;
    }
    if (cfg.who > 0u && cfg.who <= PEOPLE_MAX && people.person[cfg.who - 1u].prints) who = cfg.who;
    priority = cfg.priority && people_count(&people);
    samples = cfg.samples;
    debug_mode = cfg.debug_mode;
    if (cfg.is_legacy) save_settings();                     /* upgrade valid legacy 4-byte record to checksummed form */
}
static int delete_samples(void)
{
    char t[16];
    if (!samples) return 1;
    if (samples > SAMPLES_MAX) return 0;
    /* Keep the high-water mark until every tracked file is confirmed empty. */
    for (uint32_t i = 0; i < samples; ++i) {
        sample_name(t, i);
        if (!drop(t)) return 0;
    }
    sample_name(t, OVERVIEW);
    if (!drop(t)) return 0;
    const uint32_t previous = samples;
    samples = 0;
    if (save_settings()) return 1;
    samples = previous;
    return 0;
}

/* ---- the menu ---- */
static char *person_name(char *o, uint32_t i) { o = fxh_put(o, "人物 "); return fxh_num(o, i); }
static char *put_score(char *o, int32_t sc)
{
    o = fxh_put(o, " (");
    if (sc < 0) { o = fxh_put(o, "-"); sc = -sc; }
    o = fxh_num(o, (uint32_t)sc);
    return fxh_put(o, ")");
}
static const Track *status_target(int32_t *best_score_out)
{
    const Track *best = 0;
    int32_t best_sc = -1000;
    if (picker.lock_birth && picker.lock_who && (!who || who == picker.lock_who)) {
        for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
            if (tracks[i].birth == picker.lock_birth && tracks[i].id == picker.lock_id) {
                best = &tracks[i];
                best_sc = picker.lock_score;
                break;
            }
        }
    }
    if (!best) {
        for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
            if (!tracks[i].birth || !tracks[i].who || (who && who != tracks[i].who)) continue;
            const int32_t sc = track_mean(&tracks[i], tracks[i].who - 1u);
            if (!best || sc > best_sc) { best = &tracks[i]; best_sc = sc; }
        }
    }
    if (!best && (debug_mode & FACEREG_DBG_SCORE)) {
        for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
            if (!tracks[i].birth || !tracks[i].looks) continue;
            for (uint32_t k = 0; k < PEOPLE_MAX; ++k) {
                if (!people.person[k].prints || (who && who != k + 1u)) continue;
                const int32_t sc = track_mean(&tracks[i], k);
                if (sc > best_sc) best_sc = sc;
            }
        }
    }
    if (best_score_out) *best_score_out = best_sc;
    return best;
}
static void show(void)
{
    char t[96], *o;
    fxh_rows2(ROW_PRIORITY, "优先对焦: ", priority ? "开启" : "关闭");
    o = fxh_put(t, "登记人脸: ");
    if (work == REGISTERING) {
        o = fxh_put(o, !live ? "回到取景 " : fresh.prints ? "稍转头 " : "正对镜头 ");
        o = fxh_num(o, fresh.prints); o = fxh_put(o, "/"); (void)fxh_num(o, PRINTS_MIN);
    } else if (!people_count(&people)) (void)fxh_put(o, "按OK后回到取景");
    else { o = fxh_put(o, "已有 "); o = fxh_num(o, people_count(&people)); (void)fxh_put(o, " 人"); }
    fxh_row(ROW_REGISTER, t);
    o = fxh_put(t, "对象: ");
    if (who) (void)person_name(o, who); else (void)fxh_put(o, "全部");
    fxh_row(ROW_WHO, t);
    o = fxh_put(t, "删除: ");
    if (confirm_ms) (void)fxh_put(o, "再按一次确认"); else if (!people_count(&people) && !samples) (void)fxh_put(o, "没有记录");
    else if (who) (void)person_name(o, who); else (void)fxh_put(o, "全部记录");
    fxh_row(ROW_DELETE, t);
    o = fxh_put(t, "测试样张: ");
    if (work == SAMPLING) { o = fxh_put(o, "进行中 "); (void)fxh_num(o, taken); }
    else if (choice) (void)fxh_put(o, choice == 1u ? "开始, 8 张" : "删除样张");
    else { o = fxh_put(o, "已有 "); o = fxh_num(o, samples); (void)fxh_put(o, " 张"); }
    fxh_row(ROW_SAMPLES, t);
    o = fxh_put(t, "调试显示: ");
    if (debug_mode == FACEREG_DBG_OFF) (void)fxh_put(o, "关闭");
    else if (debug_mode == FACEREG_DBG_SCORE) (void)fxh_put(o, "分数");
    else if (debug_mode == FACEREG_DBG_BOX) (void)fxh_put(o, scene_refused ? "角标(不可用)" : "角标");
    else (void)fxh_put(o, scene_refused ? "分数(无角标)" : "分数+角标");
    fxh_row(ROW_DEBUG, t);

    o = fxh_put(t, "状态: ");
    if (!eyes_of) (void)fxh_put(o, "人脸侦测不可用, 请重试");
    else if (work == REGISTERING) (void)fxh_put(o, !live ? "回到拍摄画面继续登记" : message ? message : "单人正视镜头后稍转头");
    else if (work) (void)fxh_put(o, fxh_ms() - work_ms < LEAVE_MS || !live ? "请返回拍摄画面" : "请正视镜头");
    else if (message) (void)fxh_put(o, message);
    else if (!priority) (void)fxh_put(o, people_count(&people) ? "关闭" : "还没有登记");
    else if (wish.reason != PREFER_READY) (void)fxh_put(o, af_failed);
    else if (!live) (void)fxh_put(o, "等待拍摄画面");
    else {
        int32_t best_sc = -1000;
        const Track *best = status_target(&best_sc);
        if (best) {
            const uint32_t label = best->who ? best->who : picker.lock_who;
            o = person_name(o, label);
            if (picker.lock_occluded && best->birth == picker.lock_birth && best->id == picker.lock_id)
                o = fxh_put(o, " 保持");
            else if (!wished || wish.id != best->id || wish.birth != best->birth || wish.last == PREFER_NONE ||
                     wish.last == PREFER_GONE || wish.last == PREFER_OLD) o = fxh_put(o, " 等待对焦");
            else if (wish.last == PREFER_OTHER_MODE) o = fxh_put(o, " 请用自动区域");
            else o = fxh_put(o, wish.last == PREFER_USERS_CHOICE ? " 手动优先" : wish.last == PREFER_NOT_OFFERED ? " 不可选" :
                             wish.last == PREFER_NOT_PEOPLE ? " 未检测人" : wish.last == PREFER_FOCUSING ? " 对焦中" : " 优先");
            if ((debug_mode & FACEREG_DBG_SCORE) && best_sc > -1000) (void)put_score(o, best_sc);
        } else {
            uint32_t s = TRACK_NEW, any = 0;
            for (uint32_t i = 0; i < TRACKS_MAX; ++i) if (tracks[i].birth) { const uint32_t v = track_state(&tracks[i], &people); any = 1; if (v == TRACK_UNSURE || s == TRACK_NEW) s = v; }
            o = fxh_put(o, !any ? "没有看到人脸" : s == TRACK_UNSURE ? "不能确定" : s == TRACK_NOBODY ? "没有登记的人" : "正在辨认");
            if (any && (debug_mode & FACEREG_DBG_SCORE) && best_sc > -1000) (void)put_score(o, best_sc);
        }
    }
    fxh_row(ROW_STATE, t);
}

/* ---- looking, and telling the autofocus ---- */
static void forget(void)
{
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) tracks[i] = (Track){0};
    target_lock_reset(&picker);
    scene_hide();
}
/* 1 when the AF subject detection setting is known to be Auto or People. */
static int people_detection(uint32_t now)
{
    if (!events) {
        if (events_retry_ms && (uint32_t)(now - events_retry_ms) < EVENTS_RETRY_MS) return 0;
        if (fxh_open_service("camera.events", EVENTS_VERSION, &events) != FX_OK || !events) {
            events = 0;
            events_retry_ms = now | 1u;
            return 0;
        }
        detect_ms = 0;                          /* read once as soon as it opens */
    }
    if (!detect_ms || (uint32_t)(now - detect_ms) >= DETECT_POLL_MS) {
        uint32_t key = SUBJECT_KEY, value = 0;
        detect_ms = now | 1u;
        detect_known = ask(events, EVENTS_SETTING_GET, &key, (uint32_t)sizeof key,
                           &value, (uint32_t)sizeof value) == FX_OK;
        if (detect_known) detect_val = value;
    }
    return detect_known && (detect_val == DETECT_AUTO || detect_val == DETECT_PEOPLE);
}
static const char *no_person_hint(uint32_t now)
{
    (void)people_detection(now);
    if (detect_known) {
        if (detect_val == DETECT_OFF) return "请开启人物侦测";
        if (detect_val > DETECT_PEOPLE && detect_val <= DETECT_LAST) return wrong_subject;
        return face_missing;
    }
    /* Without DSID access (older Port), still allow a clearly-off detection to be
     * reported once the empty view persists, but never for a brief dropout. */
    return !events && (uint32_t)(now - empty_ms) >= EMPTY_LEGACY_MS ? "请开启人物侦测" : face_missing;
}
static void release(void) { if (wished) (void)ask(wishes, PREFER_CLEAR, 0, 0u, &wish, (uint32_t)sizeof wish); wished = 0; }

static void recognise(uint32_t now)
{
    uint32_t budget = 2u;                                   /* comparisons in one round; each subject about once a second */
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) tracks[i].seen = 0;
    for (uint32_t i = 0; i < look.written; ++i) {
        const Subject *s = &subjects[i];
        if (!s->birth) continue;
        (void)track_clear_reused(tracks, s->id, s->birth);  /* camera reused id for another birth */
        Track *t = track_find(tracks, s->id, s->birth);
        if (!t) continue;
        t->seen = 1; t->seen_ms = now;                      /* a turned head keeps what is known of it */
        if (!budget || !has(s, CLASS_FACE) || !eyes(s) || (t->next_ms && (int32_t)(now - t->next_ms) < 0)) continue;
        FacePrint f;
        --budget;
        t->next_ms = (now + (t->looks < LOOKS_NEEDED ? 500u : 1000u)) | 1u;
        if (print_of(s, &f) == FACE_GOOD) track_add(t, &people, &f);
    }
    for (uint32_t i = 0; i < TRACKS_MAX; ++i)
        if (!tracks[i].seen && now - tracks[i].seen_ms > RECONNECT_MS) tracks[i] = (Track){0};
    tracks_judge(tracks, &people);
    const Track *best = target_lock_update(&picker, tracks, &people, who, now);
    if (best) {
        const PreferSubject q = {best->birth, best->id, LEASE_MS};
        if (ask(wishes, PREFER_SET, &q, (uint32_t)sizeof q, &wish, (uint32_t)sizeof wish) != FX_OK) {
            release(); wish.reason = PREFER_FAILED; scene_hide();
            return;
        }
        wished = 1;
        scene_draw_target(best, now);
    } else if (picker.lock_birth && picker.lock_occluded) {
        /* Briefly occluded: retain lock identity for reconnect without sending stale PREFER_SET. */
        scene_hide();
    } else {
        if (wished) release();
        scene_hide();
    }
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
    if (!save_people()) { people.person[to] = was; people_seal(&people); finish(save_failed); return; }
    forget();
    static char t[32];
    (void)fxh_put(person_name(fxh_put(t, same < PEOPLE_MAX ? "已更新" : "已登记"), to + 1u), "");
    finish(t);
}
static void register_step(uint32_t now)
{
    if (now - work_ms > REGISTER_MS) {
        static char timeout[64];
        /* Menu2 leaves eight characters for the reason after the timeout prefix. */
        const char *reason = message ? message : "请回到取景";
        if (reason == face_missing) reason = "未看到人脸";
        if (reason == wrong_subject) reason = "请设为人物或自动";
        (void)fxh_put(fxh_put(timeout, "未登记 "), reason);
        finish(timeout);
        return;
    }
    if (!live) { empty_ms = 0; return; }
    if ((int32_t)(now - step_ms) < 0) return;
    const Subject *s = in_front(1);
    if (!s || !s->birth) {
        if (look.written > 1u) {
            empty_ms = 0;
            message = "请只拍一人";
            return;
        }
        if (in_front(0)) {
            empty_ms = 0;
            message = "请让双眼清晰可见";
            return;
        }
        /* Brief empty tables are normal right after a shutter release, focus
         * search, or returning from the menu. Do not report them as detection off. */
        if (!empty_ms) empty_ms = now ? now : 1u;
        message = (uint32_t)(now - empty_ms) >= EMPTY_CONFIRM_MS ? no_person_hint(now) : face_missing;
        return;
    }
    empty_ms = 0;
    FacePrint f;
    if (fresh_birth != s->birth || fresh_id != s->id) {
        fresh = (Person){0}; fresh_birth = s->birth; fresh_id = s->id; taken = 0;
    }
    const uint32_t result = print_of(s, &f);
    if (result != FACE_GOOD) {
        message = result == FACE_SMALL ? "请移近镜头" : result == FACE_FLAT ? "请调整光线或对焦" : "请正对镜头重试";
        return;
    }
    const int kept = person_add(&fresh, &f);
    message = kept < 0 ? "请保持同一人入镜" : "请稍微转头";
    if (kept < 0) { if (++taken > 6u) { taken = 0; fresh = (Person){0}; } }        /* the first one was a bad one */
    step_ms = now + 700u;
    if (fresh.prints >= PRINTS_MIN) registered();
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
    char name[16], *o = fxh_put((char *)file, "P5\n# facereg 0.4.0 model ");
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
    if (samples >= SAMPLES_MAX) { finish("样张已满"); return; }
    if (now - work_ms > LEAVE_MS + SAMPLES_MS) { finish(taken ? "样张已保存" : "没有拍到人脸"); save_settings(); return; }
    if (!live || now - work_ms < LEAVE_MS || (int32_t)(now - step_ms) < 0) return;
    const Subject *s = in_front(0);
    Cut c;
    if (!s) return;
    if (!taken && !cut(0, 0, look.width, look.height, look.frame, &c)) return;
    if (!taken && !save_picture(OVERVIEW, &c, 0, now)) { finish(save_failed); return; }
    if (eyes(s)) { if (!around_eyes(eyes_in_order(s), &c)) return; }
    else {
        const SubjectPart *p = &s->part[has(s, CLASS_FACE) ? CLASS_FACE : CLASS_HEAD];
        if (!cut(p->x - p->w, p->y - p->h, p->x + p->w, p->y + p->h, look.frame, &c)) return;
    }
    if (!save_picture(samples, &c, s, now)) { finish(save_failed); save_settings(); return; }
    ++samples; ++taken; step_ms = now + SAMPLE_MS;
    if (taken == SAMPLES_ONCE || samples == SAMPLES_MAX) { finish("样张已保存"); save_settings(); }
}

/* ---- presses ---- */
static void begin(uint32_t what, uint32_t now)
{
    release(); forget();
    work = what; work_ms = now; step_ms = now; taken = 0; message = 0; fresh = (Person){0}; fresh_birth = 0;
    empty_ms = 0;
    if (what == REGISTERING) live = live_frame = 0;
}
static void delete_now(void)
{
    message = save_failed;
    if (who && (who > PEOPLE_MAX || !people.person[who - 1u].prints)) return;
    if (!who && !delete_samples()) return;
    if (who && people_count(&people) > 1u) {
        fresh = people.person[who - 1u];
        people.person[who - 1u] = (Person){0};
        if (!save_people()) {
            people.person[who - 1u] = fresh;
            people_seal(&people);
            return;
        }
    } else {
        if (people_count(&people) && !drop("FACES.DAT")) return;
        people = (People){0};
        priority = 0;
    }
    who = 0;
    release(); forget();
    if (save_settings()) message = "已删除";
}
static void pressed(uint32_t row, uint32_t now)
{
    const uint32_t stamp = now | 1u; /* zero is the inactive sentinel */
    if (row != ROW_DELETE || stamp - confirm_ms > CONFIRM_MS) confirm_ms = 0;
    const int confirm_samples = row == ROW_DELETE && choice == 2u;
    const uint32_t age = stamp - choice_ms;
    const int expired = !choice_ms || age > CHOOSE_MS;
    if (row != ROW_SAMPLES || expired) choice = choice_ms = 0;
    if (!eyes_of && fxh_open_service(SUBJECTS_NAME, SUBJECTS_VERSION, &eyes_of) != FX_OK) return;
    if (work) {                                             /* any of the two rows ends it */
        if (row == ROW_REGISTER || row == ROW_SAMPLES) {
            const int sampling = work == SAMPLING;
            finish("已取消");
            if (sampling) save_settings();
        }
        return;
    }
    message = 0;
    if (row == ROW_PRIORITY) {
        if (!people_count(&people)) { message = "请先登记人脸"; return; }
        if (!priority) {
            if (!wishes) (void)fxh_open_service(PREFER_NAME, PREFER_VERSION, &wishes);
            if (ask(wishes, PREFER_STATUS, 0, 0u, &wish, (uint32_t)sizeof wish) != FX_OK || wish.reason != PREFER_READY) {
                message = af_failed;
                return;
            }
        }
        priority ^= 1u; forget();
        if (!save_settings()) priority = 0;
        if (!priority) release();
    } else if (row == ROW_REGISTER) {
        if (!fxh_can_write()) { message = "存储卡不可写"; return; }
        begin(REGISTERING, now);
    } else if (row == ROW_WHO) {
        const uint32_t previous = who;
        do who = (who + 1u) % (PEOPLE_MAX + 1u); while (who && !people.person[who - 1u].prints);
        if (!save_settings()) { who = previous; return; }
        release(); target_lock_reset(&picker); scene_hide();
    } else if (row == ROW_DELETE) {
        if (confirm_samples) {
            if (expired || !age) { message = "已取消"; return; }
            message = delete_samples() ? "样张已删除" : save_failed;
            return;
        }
        if (!people_count(&people) && !samples) return;
        if (!confirm_ms) { confirm_ms = stamp; return; }
        if (stamp == confirm_ms) return;
        confirm_ms = 0; delete_now();
    } else if (row == ROW_SAMPLES) {
        if (choice == 2u || (choice && !samples)) { choice = choice_ms = 0; return; }
        if (choice_ms) { choice = 2u; message = "按删除确认"; }
        else if (samples >= SAMPLES_MAX) message = "样张已满";
        else choice = 1u;
        choice_ms = stamp;
    } else if (row == ROW_DEBUG) {
        debug_mode = (debug_mode + 1u) & 3u;
        if (!(debug_mode & FACEREG_DBG_BOX)) scene_hide();
        else if (!scene_tried) scene_prepare();
        save_settings();
    }
}

static uint64_t m3_port;
static uint32_t m3_h[2];

static void m3_zero(void *p, uint32_t n) { for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)p)[i] = 0u; }
static void m3_cstr(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0;
}
static void m3_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0u;
}
static void m3_open_rows(void) {
    if (!m3_port && fxh_open_service("z63.menu", 1u, &m3_port) != FX_OK) { m3_port = 0u; return; }
    static const uint32_t k_pages[2] = {0x0092u, 0x016Au};
    static const char *const k_ids[2] = {"facereg.p92", "facereg.p16a"};
    const FxServiceReply *r = 0;
    for (uint32_t i = 0u; i < 2u; ++i) {
        if (m3_h[i]) continue;
        FxZ63Menu3Insert ins;
        m3_zero(&ins, (uint32_t)sizeof ins);
        ins.size = (uint32_t)sizeof ins;
        ins.version = FX_Z63_MENU3_VERSION;
        ins.group = 2u;
        ins.page_id = k_pages[i];
        ins.position = FX_Z63_M3_POS_APPEND;
        ins.control = 5u; /* SUBPAGE -> facereg OWN_PAGE */
        ins.order = 60;
        m3_cstr(ins.id, FX_Z63_MENU3_ID_BYTES, k_ids[i]);
        m3_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"人脸登记");
        m3_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"Face registration");
        m3_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"先登记人脸, 再开启优先对焦。");
        m3_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Register, then enable face AF.");
        if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW),
                     &ins, (uint32_t)sizeof ins, &r) == FX_OK && r) {
            m3_h[i] = (uint32_t)r->value[0];
        }
    }
}
static void m3_close_rows(void) {
    for (uint32_t i = 0u; i < 2u; ++i) {
        if (m3_port && m3_h[i]) {
            uint32_t h = m3_h[i];
            (void)fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), &h, 4u, 0);
            m3_h[i] = 0u;
        }
    }
    m3_port = 0u;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    (void)fxh_open_service(SUBJECTS_NAME, SUBJECTS_VERSION, &eyes_of);
    (void)fxh_open_service(PREFER_NAME, PREFER_VERSION, &wishes);
    if (ask(wishes, PREFER_STATUS, 0, 0u, &wish, (uint32_t)sizeof wish) != FX_OK) wish.reason = PREFER_FAILED;
    int was_on = fxh_gate_enabled();
    if (was_on && (debug_mode & FACEREG_DBG_BOX)) scene_prepare();
    show();
    (void)fxh_rows_show();
    if (was_on) m3_open_rows();
    uint32_t presses[ROWS], last = fxh_ms(), said_ms = 0;
    const char *said = 0;
    for (uint32_t i = 0; i < ROWS; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(work || priority ? 100u : 200u);
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            if (!now_on) {
                if (work == REGISTERING) finish("已取消");
                choice = choice_ms = confirm_ms = 0;
                m3_close_rows();
                scene_hide();
                release();
                forget();
            } else {
                if (debug_mode & FACEREG_DBG_BOX) scene_prepare();
                m3_open_rows();
            }
            show();
        }
        const uint32_t now = fxh_ms();
        uint32_t changed = 0;
        for (uint32_t i = 0; i < ROW_STATE; ++i) {
            if (!was_on) { presses[i] = fxh_presses(i); continue; }
            for (; presses[i] != fxh_presses(i); ++presses[i]) { pressed(i, now); changed = 1; }
        }
        if (confirm_ms && (now | 1u) - confirm_ms > CONFIRM_MS) { confirm_ms = 0; changed = 1; }
        if (choice_ms && (now | 1u) - choice_ms > CHOOSE_MS) {
            if (choice == 1u && samples < SAMPLES_MAX) begin(SAMPLING, now);
            else if (choice == 2u) message = "已取消";
            choice = choice_ms = 0; changed = 1;
        }
        if (was_on && (work || priority) && now - last >= LOOP_MS) {
            last = now; changed = 1;
            (void)see();
            if (work == REGISTERING) register_step(now);
            else if (work == SAMPLING) sample_step(now);
            else if (live) recognise(now);
            else { release(); forget(); }
        }
        if (message != said) { said = message; said_ms = now; }
        if (!work && message && message != save_failed && priority && now - said_ms > 8000u) { message = 0; changed = 1; }
        if (changed) show();
    }
    m3_close_rows();
    scene_hide();
    release();
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "先登记人脸。自动选择主体时优先对焦登记人物。",
        "按OK后退出菜单, 单人正视镜头后稍转头。再按取消。",
        "选择要优先或编辑的已登记人物。",
        "删除所选人物的登记数据。",
        "仅保存测试图像, 不会登记人脸。",
        "在取景画面显示人脸识别调试信息。",
        "显示人脸登记与服务当前状态。"
    };
    static const char *const k_help_en[] = {
        "Register before enabling AF.",
        "OK, exit menu, turn slightly.",
        "Pick registered face target.",
        "Delete selected face entry.",
        "Save test images only.",
        "Show face debug overlay.",
        "Face registry status."
    };
    static const FxhConfig c = {.id = "facereg", .body = body, .rows = ROWS, .status_rows = 1u << ROW_STATE, .place = 0u,
                                .title = "人脸登记", .title_en = "Face registration",
        .help_zh = "开启后到AF主体侦测中登记人脸。", .help_en = "Go to AF subject detection.",
        .gate_place = FXH_PLACE_FOCUS,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .no_menu2_page = 1u,
    };
    return fxh_entry(base, &c);
}
