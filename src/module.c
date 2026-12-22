/* Face recorder (人脸记录), first step of face registration, as a portable Fenestra module (facereg.wlm), Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The firmware finds faces and gives each subject a number, but it has nothing that tells whose face it is.
 * Before a module can do that, the camera has to show what there is to work with: whether the numbers stay with a
 * person, and what the small image the camera tracks subjects in looks like. The Port reads the camera's table and
 * images (include/port_subjects.h) and changes nothing; this module writes them down.
 *
 * Rows:  "记录: ..."   "保存图片: ..."   "状态: ..."
 * After OK on the first row there are five seconds to leave the menu, then one minute is recorded to
 * A:\FENESTRA\FACEREC.TXT, and with the second row on up to eight small images to FACE0.RAW .. FACE7.RAW.
 *
 * Text lines:  S time-ms frame subjects af-request af-mode af-id af-ready
 *              T subject id role kind blocked class:x,y,w,h/source ...      (x, y: centre, in image pixels)
 *              I number time-ms frame width height           then D: the entry the image came from, as words */
#include "fxhost.h"
#include "table.h"

#define IMAGE_MAX   (640u * 480u * 3u)
#define TEXT_MAX    (192u * 1024u)
#define ROOM        24576u               /* more than one look at a full table and one image entry can need */
#define SECONDS     60u
#define IMAGES      8u

static uint8_t image[IMAGE_MAX] __attribute__((aligned(16)));
static char text[TEXT_MAX];
static Subject subjects[SUBJECTS_MAX];
static uint64_t port;
static uint32_t images, save_images, state;   /* state: 0 idle, 1 about to start, 2 recording */
static const char *problem;

static FxResult ask(uint32_t op, void *buffer, uint32_t bytes, void *out, uint32_t room)
{
    const SubjectsBuffer q = {(uintptr_t)buffer, bytes, 0u};
    const FxServiceReply *r;
    const FxResult e = fxh_call(port, op, &q, (uint32_t)sizeof q, &r);
    if (e != FX_OK) return e;
    if (r->bytes < room) return FX_INTEGRITY;
    for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    return FX_OK;
}

/* the newest tracking image to the card; 1 when saved */
static int take_image(uint32_t ms)
{
    static SubjectsImage i;
    if (ask(SUBJECTS_IMAGE, image, IMAGE_MAX, &i, (uint32_t)sizeof i) != FX_OK) { put("I not readable\r\n"); return 0; }
    put("I "); num(images, " "); num(ms, " "); num(i.frame, " "); num(i.width, " "); num(i.height, "\r\nD");
    for (uint32_t k = 0; k < i.words && k < 104u; ++k) { put(" "); hex(i.raw[k], 8, ""); }
    put("\r\n");
    if (i.torn) put("I overwritten while copying\r\n");
    if (!i.bytes || i.bytes > IMAGE_MAX) return 0;
    char name[16], *o = fxh_put(name, "FACE");
    o = fxh_num(o, images); (void)fxh_put(o, ".RAW");
    if (fxh_save(name, image, i.bytes)) { put("I not saved\r\n"); return 0; }
    return 1;
}

static void show(void)
{
    char t[96], *o = t;
    fxh_rows2(0, "记录: ", state ? "进行中" : "关闭");
    fxh_rows2(1, "保存图片: ", save_images ? "开启" : "关闭");
    if (!port) fxh_row(2, "状态: 需要新版 Port");
    else if (problem) fxh_row(2, problem);
    else if (state) fxh_row(2, "状态: 请返回拍摄画面");
    else if (!table_samples) fxh_row(2, "状态: 等待开始");
    else {
        o = fxh_put(o, "状态: 已记录 "); o = fxh_num(o, table_most); o = fxh_put(o, " 个, 图 "); (void)fxh_num(o, images);
        fxh_row(2, t);
    }
}

static void record(void)
{
    problem = 0; images = 0;
    table_begin(text, TEXT_MAX);
    state = 1; show();
    for (uint32_t i = 0; i < 50u && !fxh_stopping(); ++i) fxh_sleep(100u);
    state = 2;
    put("face-register 0.2.0\r\n");
    const uint32_t t0 = fxh_ms();
    uint32_t next_image = 0, waited = 0;
    while (!fxh_stopping()) {
        const uint32_t ms = fxh_ms() - t0;
        if (ms >= SECONDS * 1000u || table_used + ROOM > TEXT_MAX) break;
        SubjectsLook look;
        if (ask(SUBJECTS_LOOK, subjects, (uint32_t)sizeof subjects, &look, (uint32_t)sizeof look) != FX_OK || look.written > SUBJECTS_MAX) ++waited;
        else {
            const uint32_t faces = table_sample(&look, subjects, ms);
            if (faces && save_images && images < IMAGES && ms >= next_image) { images += (uint32_t)take_image(ms); next_image = ms + 5000u; }
        }
        fxh_sleep(200u);
    }
    if (waited) { put("no table "); num(waited, " times\r\n"); }
    if (!table_samples) problem = "状态: 没有识别数据";
    if (fxh_save("FACEREC.TXT", text, table_used)) problem = "状态: 保存失败";
    state = 0;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    (void)fxh_open_service(SUBJECTS_NAME, SUBJECTS_VERSION, &port);
    show();
    (void)fxh_rows_show();
    uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        const uint32_t a = fxh_presses(0), b = fxh_presses(1);
        if (b != p1) { save_images = (save_images + b - p1) & 1u; p1 = b; show(); }
        if (a != p0) { if (port) record(); p0 = fxh_presses(0); show(); }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "facereg", .body = body, .rows = 3u, .status_rows = 1u << 2, .place = FXH_PLACE_FOCUS,
                                .title = "人脸记录", .title_en = "Face recorder"};
    return fxh_entry(base, &c);
}
