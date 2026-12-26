/* See fxphoto.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxphoto.h"

#define SHOTS 16u
#define BAND 32u
typedef struct { FxPhotoPicture p; uint32_t changed, cut, ms, luma, cb, cr, note[2]; } Shot;

uint32_t fxp_set[FXP_ROWS], fxp_swap;
static const FxpModule *m;
static Shot shots[SHOTS];
static uint32_t seen, done, refused, last_ms, last_cut;
static uint64_t finish_service, log_service;
static int log_missing;                      /* 1 once camera.photo.log returned FX_CAPABILITY */
static FxResult registered = FX_CAPABILITY;  /* FX_OK while the Port hands us pictures, else its last answer */
static FxPhotoPicture now;                   /* the picture in work() */
static uint32_t lost, wrote;                 /* the camera went on without us; rows were written */

uint32_t fxp_seen(void) { return seen; }
int fxp_log_available(void) { return log_service != 0u; }

static FxResult service(uint64_t *binding, const char *name)
{
    FxResult r = FX_OK;
    for (uint32_t i = 0; !*binding && i < 50u && !fxh_stopping(); ++i) {
        r = fxh_open_service(name, 1u, binding);
        if (r != FX_BUSY) break;
        fxh_sleep(20u);
    }
    return *binding ? FX_OK : r == FX_OK ? FX_CAPABILITY : r;
}

FxResult fxp_log(uint32_t on)
{
    if (log_missing) return FX_CAPABILITY;
    const FxPhotoLog q = {on, 0u};
    const FxResult r = service(&log_service, FX_PHOTO_LOG_BINDING);
    if (r == FX_CAPABILITY) { log_missing = 1; return FX_CAPABILITY; }
    return r == FX_OK ? fxh_call(log_service, FX_PHOTO_LOG_SET, &q, (uint32_t)sizeof q, 0) : r;
}

/* ---- rows of the picture ---- */
static int rows_call(uint32_t op, uint32_t first, uint32_t rows, uint32_t every, const uint8_t *y, const uint8_t *c, uint32_t stride)
{
    const FxPhotoRows q = {.lease = now.lease, .first = first, .rows = rows, .every = every, .stride = stride,
                           .y = (uintptr_t)y, .c = (uintptr_t)c};
    if (!lost && fxh_call(finish_service, op, &q, (uint32_t)sizeof q, 0) != FX_OK) lost = 1u;
    return !lost;
}
int fxp_read(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c, uint32_t stride)
{
    return rows_call(FX_PHOTO_READ, first, rows, every, y, c, stride);
}
int fxp_write(uint32_t first, uint32_t rows, const uint8_t *y, const uint8_t *c, uint32_t stride)
{
    const int ok = rows_call(FX_PHOTO_WRITE, first, rows, 1u, y, c, stride);
    if (ok) wrote = 1u;
    return ok;
}
int fxp_next(FxpBand *b)
{
    if (b->rows && !fxp_write(b->first, b->rows, b->y, b->c, b->stride)) return 0;
    const uint32_t room = m->window_bytes / (2u * now.width);
    const uint32_t most = m->band ? m->band : BAND, first = b->first + b->rows, rows = room < most ? room : most;
    if (!rows || first >= now.height) return 0;
    *b = (FxpBand){m->window, m->window + (uint64_t)rows * now.width, now.width, first,
                   now.height - first < rows ? now.height - first : rows};
    return fxp_read(b->first, b->rows, 1u, b->y, b->c, b->stride);
}

/* mean colour before the work, from every 64th row: shows the chroma order */
static void mean(Shot *s)
{
    const uint32_t w = now.width, lines = (now.height + 63u) / 64u;
    uint32_t room = m->window_bytes / (2u * w);
    if (room > FX_PHOTO_ROWS_MAX) room = FX_PHOTO_ROWS_MAX;
    uint64_t sum[3] = {0}, n = 0;
    for (uint32_t at = 0; room && at < lines;) {
        const uint32_t k = lines - at < room ? lines - at : room;
        const uint8_t *y = m->window, *c = y + (uint64_t)k * w;
        if (!fxp_read(at * 64u, k, 64u, m->window, m->window + (uint64_t)k * w, w)) return;
        for (uint32_t r = 0; r < k; ++r)
            for (uint32_t i = 0; i + 1u < w; i += 64u, ++n) {
                sum[0] += y[(uint64_t)r * w + i];
                sum[1] += c[(uint64_t)r * w + i];
                sum[2] += c[(uint64_t)r * w + i + 1u];
            }
        at += k;
    }
    if (!n) return;
    s->luma = (uint32_t)(sum[0] * 10u / n); s->cb = (uint32_t)(sum[1] * 10u / n); s->cr = (uint32_t)(sum[2] * 10u / n);
}

static void on_picture(void)
{
    Shot *s = &shots[seen % SHOTS];
    *s = (Shot){.p = now};
    if (now.lease) {
        const uint32_t t0 = fxh_ms();
        lost = wrote = 0u;
        if (!now.refused && !now.format && now.width >= 16u && now.height >= 16u && !(now.width & 1u)) {
            mean(s);
            if (!lost) s->changed = m->work(&now, s->note) && wrote;
        }
        const FxPhotoDone q = {now.lease, wrote};
        if (fxh_call(finish_service, FX_PHOTO_DONE, &q, (uint32_t)sizeof q, 0) != FX_OK) lost = 1u;
        s->ms = fxh_ms() - t0;
        s->cut = lost;
        if (lost) s->changed = 0u;
        if (s->changed) { last_ms = s->ms; ++done; }
        refused = 0u;
        last_cut = !lost ? 0u : wrote ? 2u : 1u;
    } else refused = now.refused;
    ++seen;
}

static void pictures(void)
{
    while (registered == FX_OK && !fxh_stopping()) {
        const FxServiceReply *a;
        const FxResult r = fxh_call(finish_service, FX_PHOTO_TAKE, 0, 0u, &a);
        if (r == FX_STATE || r == FX_STALE) registered = FX_BUSY;
        if (r != FX_OK || a->bytes != sizeof now) return;
        for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = a->data[i];
        on_picture();
    }
}

/* registered only while something is switched on: with no module left the camera runs its own code */
static void use(int on)
{
    if (on && registered != FX_OK) {
        const FxPhotoRegister q = {m->order, FX_PHOTO_LIMIT_MAX_MS, {0u, 0u}};
        registered = service(&finish_service, FX_PHOTO_FINISH_BINDING);
        if (registered == FX_OK) registered = fxh_call(finish_service, FX_PHOTO_REGISTER, &q, (uint32_t)sizeof q, 0);
        if (registered == FX_TIMEOUT || registered == FX_INTERRUPTED) registered = FX_BUSY;
    } else if (!on && registered != FX_CAPABILITY) {
        if (finish_service)
            for (uint32_t i = 0; i < 50u; ++i) {
                const FxResult r = fxh_call(finish_service, FX_PHOTO_UNREGISTER, 0, 0u, 0);
                if (r != FX_BUSY && r != FX_TIMEOUT) break;
                fxh_sleep(20u);
            }
        registered = FX_CAPABILITY;
    }
}
void fxp_pause(void) { use(0); }

/* ---- settings: one digit per row, then C when the chroma order is Cr Cb ---- */
static void load(void)
{
    if (m->load) { m->load(); return; }
    char b[16] = {0};
    int n = fxh_load(m->cfg, b, sizeof b);
    for (int i = 0; i < (int)m->rows && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < m->count((uint32_t)i)) fxp_set[i] = (uint32_t)(b[i] - '0');
    fxp_swap = n > (int)m->rows && b[m->rows] == 'C';
}
static void save(void)
{
    if (m->save) { m->save(); return; }
    char b[16]; uint32_t n = 0;
    for (; n < m->rows; ++n) b[n] = (char)('0' + fxp_set[n]);
    if (fxp_swap) b[n++] = 'C';
    b[n++] = '\r'; b[n++] = '\n';
    (void)fxh_save(m->cfg, b, n);
}

static void show(int memory)
{
    char t[96], *o = t;
    for (uint32_t i = 0; i < m->rows; ++i) fxh_rows2(i, m->label(i), m->choice(i, fxp_set[i]));
    const uint32_t row = m->rows;                             /* a status value has room for 12 characters */
    const char *trouble = m->trouble ? m->trouble() : 0;
    if (!finish_service) fxh_row(row, "状态: 需要新版 Port");
    else if (!memory) fxh_row(row, "状态: 内存不足");
    else if (trouble) fxh_row(row, trouble);
    else if (!m->on()) fxh_row(row, "状态: 关闭, 照片不变");
    else if (registered == FX_BUSY) fxh_row(row, "状态: 稍后自动重试");
    else if (registered == FX_BUDGET) fxh_row(row, "状态: 名额已满, 未安装");
    else if (registered != FX_OK) fxh_row(row, "状态: 已被占用, 未安装");
    else if (refused == FX_PHOTO_BURST) fxh_row(row, "状态: 连拍时不处理");
    else if (last_cut) fxh_row(row, last_cut == 2u ? "状态: 超时, 只处理一部分" : "状态: 超时, 照片未改动");
    else if (!done) fxh_row(row, refused == FX_PHOTO_FORMAT ? "状态: 此格式不处理" : refused == FX_PHOTO_SIZE ? "状态: 此尺寸不处理" :
                                 refused ? "状态: 照片无法读取" : seen ? "状态: 照片未改动" : "状态: 等待拍摄");
    else {
        o = fxh_put(o, "状态: "); o = fxh_num(o, done); o = fxh_put(o, "张 每张");
        o = fxh_num(o, last_ms / 1000u); o = fxh_put(o, "."); o = fxh_num(o, last_ms / 100u % 10u); (void)fxh_put(o, "秒");
        fxh_row(row, t);
    }
}

static void write_log(void)
{
    static char b[512];
    fxh_log_clear();
    char *o = fxh_put(b, m->version);
    o = fxh_put(o, "\r\nsettings ");
    for (uint32_t i = 0; i < m->rows; ++i) { o = fxh_num(o, fxp_set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "port "); o = fxh_num(o, (uint64_t)registered);
    o = fxh_put(o, " nlog "); o = fxh_num(o, (uint64_t)(log_service != 0u));
    o = fxh_put(o, " seen "); o = fxh_num(o, seen);
    o = fxh_put(o, " done "); o = fxh_num(o, done); (void)fxh_put(o, "\r\n");
    fxh_log(b);
    for (uint32_t i = seen > SHOTS ? seen - SHOTS : 0u; i < seen; ++i) {
        const Shot *s = &shots[i % SHOTS];
        const FxPhotoPicture *p = &s->p;
        const struct { const char *name; uint32_t v; } f[] = {
            {"#", p->sequence}, {" step ", p->step}, {" flags ", p->flags}, {" refused ", p->refused},
            {" format ", p->format}, {" posture ", p->posture}, {" size ", p->width}, {"x", p->height},
            {" changed ", s->changed}, {" cut ", s->cut}, {" ms ", s->ms}, {" mean10 ", s->luma}, {" ", s->cb}, {" ", s->cr},
            {" note ", s->note[0]}, {" ", s->note[1]}};
        o = b;
        for (uint32_t k = 0; k < sizeof f / sizeof *f; ++k) { o = fxh_put(o, f[k].name); o = fxh_num(o, f[k].v); }
        (void)fxh_put(o, "\r\n");
        fxh_log(b);
    }
    fxh_log_save();
}

void fxp_main(const FxpModule *module)
{
    m = module;
    if (!fxh_wait_ui(180000u) && fxh_stopping()) return;
    (void)service(&finish_service, FX_PHOTO_FINISH_BINDING);
    load();
    int memory = m->apply() != 0;
    use(memory && m->on());
    write_log();
    show(memory);
    (void)fxh_rows_show();
    uint32_t presses[FXP_ROWS], shown = seen, logged = seen, quiet = fxh_ms();
    for (uint32_t i = 0; i < m->rows; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(50u);
        pictures();
        uint32_t changed = 0;
        for (uint32_t i = 0; i < m->rows; ++i) {
            uint32_t p = fxh_presses(i), n = p - presses[i], c = m->count(i);
            if (!n) continue;
            presses[i] = p;
            if (!c) continue;
            fxp_set[i] = (fxp_set[i] + n) % c;
            if (m->pressed) m->pressed(i);
            changed = 1;
        }
        if (changed) {
            show(memory);
            memory = m->apply() != 0;
            use(memory && m->on());
            save();
            show(memory);
        }
        if (registered == FX_BUSY && memory && m->on()) {
            use(1);
            if (registered != FX_BUSY) show(memory);
        }
        if (seen != shown) { show(memory); shown = seen; quiet = fxh_ms(); }
        else if (seen != logged && fxh_ms() - quiet >= 3000u) {
            write_log();
            logged = seen;
        }
    }
    use(0);
}
