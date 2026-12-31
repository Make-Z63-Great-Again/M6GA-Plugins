/* See fxphoto.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxphoto.h"
#include "fenestra_z63_menu3.h"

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
static uint32_t lost, wrote;                 /* interrupted lease, contiguous rows written */
static int retry_done;                       /* finished work, but DONE was not acknowledged */
static uint32_t next_sample, samples;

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
    /* STOP has a bounded call budget. Never start modifying an untouched lease during cleanup. */
    if (!wrote && fxh_stopping()) return 0;
    const FxPhotoRows q = {.lease = now.lease, .first = first, .rows = rows, .every = every, .stride = stride,
                           .y = (uintptr_t)y, .c = (uintptr_t)c};
    if (!lost && fxh_call(finish_service, op, &q, (uint32_t)sizeof q, 0) != FX_OK) lost = 1u;
    return !lost;
}
int fxp_read(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c, uint32_t stride)
{
    if (!rows_call(FX_PHOTO_READ, first, rows, every, y, c, stride) || (!wrote && fxh_stopping())) return 0;
    /* Gather the log's original colour samples on ordinary reads, once per row. */
    if (every == 1u && y && c && first <= next_sample) {
        Shot *s = &shots[seen % SHOTS];
        for (; next_sample - first < rows; next_sample += 64u) {
            const uint64_t off = (uint64_t)(next_sample - first) * stride;
            for (uint32_t i = 0u; i + 1u < now.width; i += 64u) {
                s->luma += y[off + i]; s->cb += c[off + i]; s->cr += c[off + i + 1u];
                ++samples;
            }
        }
    }
    return 1;
}
int fxp_write(uint32_t first, uint32_t rows, const uint8_t *y, const uint8_t *c, uint32_t stride)
{
    if (first != wrote || !rows || rows > now.height - wrote) { lost = 1u; return 0; }
    const int ok = rows_call(FX_PHOTO_WRITE, first, rows, 1u, y, c, stride);
    if (ok) wrote += rows;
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

static FxResult finish_picture(void)
{
    /* v1 retains rows already written. Downstream modules must see that fact. */
    const FxPhotoDone q = {now.lease, wrote != 0u};
    return fxh_call(finish_service, FX_PHOTO_DONE, &q, (uint32_t)sizeof q, 0);
}

static void on_picture(void)
{
    Shot *s = &shots[seen % SHOTS];
    *s = (Shot){.p = now};
    retry_done = 0;
    if (now.lease) {
        const uint32_t t0 = fxh_ms();
        lost = wrote = next_sample = samples = 0u;
        if (!now.refused && !now.format && now.width >= 16u && now.height >= 16u && !(now.width & 1u)) {
            s->changed = m->work(&now, s->note) && wrote == now.height;
            if (wrote && !s->changed) lost = 1u;
        }
        if (finish_picture() != FX_OK) {
            /* A failed transfer with no writes may safely start over on a repeated TAKE. */
            retry_done = wrote || !lost;
            lost = 1u;
        }
        if (samples) {
            s->luma = s->luma * 10u / samples;
            s->cb = s->cb * 10u / samples;
            s->cr = s->cr * 10u / samples;
        }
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
    /* A TAKE arriving with STOP still needs DONE. Only drain a frame already being written. */
    while (registered == FX_OK && !fxh_stopping()) {
        const FxServiceReply *a;
        const FxResult r = fxh_call(finish_service, FX_PHOTO_TAKE, 0, 0u, &a);
        if (r == FX_STATE || r == FX_STALE) registered = FX_BUSY;
        if (r != FX_OK || a->bytes != sizeof now) return;
        const uint32_t lease = now.lease, sequence = now.sequence;
        for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = a->data[i];
        /* Only retry the acknowledgement for the very same open lease. */
        if (retry_done && now.lease && now.lease == lease && now.sequence == sequence) {
            retry_done = finish_picture() != FX_OK;
            return;
        }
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

static uint64_t m3_port;
static uint32_t m3_h[1]; /* 0: INSERT_ROW subpage on 2:0x0056 (Picture Control) */

static void m3_zero(void *p, uint32_t n) { for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)p)[i] = 0u; }
static void m3_cstr(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0;
}
static void m3_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0u;
}
static void m3_open_rows(void) {
    if (m3_h[0]) return;
    if (!m3_port && fxh_open_service("z63.menu", 1u, &m3_port) != FX_OK) { m3_port = 0u; return; }
    const FxServiceReply *r = 0;
    FxZ63Menu3Insert ins;
    m3_zero(&ins, (uint32_t)sizeof ins);
    ins.size = (uint32_t)sizeof ins;
    ins.version = FX_Z63_MENU3_VERSION;
    ins.group = 2u;
    ins.page_id = FX_Z63_M3_PAGE_PHOTO_PICTURE_CTRL;
    ins.position = FX_Z63_M3_POS_APPEND;
    ins.control = 5u; /* SUBPAGE -> photo_look OWN_PAGE */
    ins.order = 50;
    m3_cstr(ins.id, FX_Z63_MENU3_ID_BYTES, "photolook.pc");
    m3_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"照片风格");
    m3_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"Photo look");
    m3_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"套用预设色调、3D LUT 与柔焦。");
    m3_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Apply color looks & 3D LUT.");
    if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW),
                 &ins, (uint32_t)sizeof ins, &r) == FX_OK && r) {
        m3_h[0] = (uint32_t)r->value[0];
    }
}
static int m3_close_rows(void) {
    if (m3_port && m3_h[0]) {
        uint32_t h = m3_h[0];
        for (uint32_t i = 0u; i < 50u; ++i) {
            const FxResult r = fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER),
                                        &h, 4u, 0);
            if (r == FX_OK) {
                m3_h[0] = 0u;
                m3_port = 0u;
                return 1;
            }
            if (r != FX_BUSY && r != FX_TIMEOUT && r != FX_INTERRUPTED) break;
            fxh_sleep(20u);
        }
        return 0;
    }
    m3_port = 0u;
    return 1;
}

void fxp_main(const FxpModule *module)
{
    m = module;
    if (!fxh_wait_ui(180000u) && fxh_stopping()) return;
    (void)service(&finish_service, FX_PHOTO_FINISH_BINDING);
    load();
    int memory = m->apply() != 0;
    int was_on = fxh_gate_enabled();
    use(memory && m->on() && was_on);
    write_log();
    show(memory);
    (void)fxh_rows_show();
    if (was_on) m3_open_rows();
    uint32_t presses[FXP_ROWS], shown = seen, logged = seen, quiet = fxh_ms();
    for (uint32_t i = 0; i < m->rows; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(50u);
        if (fxh_stopping()) break;
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            if (!now_on) {
                m3_close_rows();
                use(0);
            } else {
                memory = m->apply() != 0;
                use(memory && m->on());
                m3_open_rows();
            }
            show(memory);
        }
        if (was_on) pictures();
        if (fxh_stopping()) break;   /* no queued settings, table rebuild or card I/O after the frame */
        uint32_t changed = 0u;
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
            use(memory && m->on() && was_on);
            save();
            show(memory);
        }
        if (registered == FX_BUSY && memory && m->on() && was_on) {
            use(1);
            if (registered != FX_BUSY) show(memory);
        }
        if (seen != shown) { show(memory); shown = seen; quiet = fxh_ms(); }
        else if (seen != logged && fxh_ms() - quiet >= 3000u) {
            write_log();
            logged = seen;
        }
    }
    m3_close_rows();
    use(0);
}
