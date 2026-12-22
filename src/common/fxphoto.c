/* See fxphoto.h.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxphoto.h"
#include <stdatomic.h>

#define SHOTS 16u
typedef struct { FxZ63Photo p; uint32_t changed, ms, luma, cb, cr, note[2]; } Shot;

uint32_t fxp_set[FXP_ROWS], fxp_swap;
uintptr_t fxp_finish, fxp_log;
static const FxpModule *m;
static Shot shots[SHOTS];
static _Atomic uint32_t active, seen, done, refused, last_ms;    /* refused: why the last such picture was */
static int64_t registered = FX_CAPABILITY;   /* FX_OK while the Port calls us, else its last answer */

static uint64_t ticks(void) { uint64_t c; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c)); return c; }
static uint64_t rate(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 24000000u; }

int fxp_busy(void) { return atomic_load(&active) != 0u; }
void fxp_wait(void) { while (fxp_busy()) fxh_sleep(10u); }
uint32_t fxp_done(void) { return atomic_load(&done); }
void fxp_breathe(uint32_t row) { if ((row & 127u) == 96u && !fxh_stopping()) fxh_sleep(1u); }

static uint32_t on_picture(void *context, const FxZ63Photo *p)
{
    (void)context;
    uint32_t changed = 0;
    atomic_fetch_add(&active, 1u);
    if (!fxh_stopping() && p->abi == FX_Z63_PHOTO_ABI && p->bytes >= sizeof *p) {
        Shot *s = &shots[atomic_load(&seen) % SHOTS];
        *s = (Shot){.p = *p};
        if (!p->refused) {
            uint64_t t0 = ticks(), sum[3] = {0}, n = 0;      /* mean colour before: shows the chroma order */
            for (uint32_t r = 0; r < p->height; r += 64u)
                for (uint32_t i = 0; i + 1u < p->width; i += 64u, ++n) {
                    sum[0] += p->y[(uint64_t)r * p->y_stride + i];
                    sum[1] += p->c[(uint64_t)r * p->c_stride + i];
                    sum[2] += p->c[(uint64_t)r * p->c_stride + i + 1u];
                }
            s->luma = (uint32_t)(sum[0] * 10u / n); s->cb = (uint32_t)(sum[1] * 10u / n); s->cr = (uint32_t)(sum[2] * 10u / n);
            changed = m->work(p, s->note);
            s->ms = (uint32_t)((ticks() - t0) * 1000u / rate());
            s->changed = changed;
            if (changed) { atomic_store(&last_ms, s->ms); atomic_fetch_add(&done, 1u); }
        } else atomic_store(&refused, p->refused);
        atomic_fetch_add(&seen, 1u);
    }
    atomic_fetch_sub(&active, 1u);
    return changed;
}

/* registered only while something is switched on: with no module left the camera runs its own code */
static void use(int on)
{
    int64_t (*finish)(uint64_t, const FxZ63PhotoHandler *) = (int64_t (*)(uint64_t, const FxZ63PhotoHandler *))fxp_finish;
    if (!finish) return;
    if (on && registered != FX_OK) {
        FxZ63PhotoHandler h = {FX_Z63_PHOTO_ABI, m->order, on_picture, 0};
        registered = finish(fxh_owner(), &h);
    } else if (!on && registered == FX_OK) {
        while (finish(fxh_owner(), 0) == FX_BUSY) fxh_sleep(20u);     /* a picture is still inside */
        registered = FX_CAPABILITY;
    }
}

/* ---- settings: one digit per row, then C when the chroma order is Cr Cb ---- */
static void load(void)
{
    if (m->load) { m->load(); return; }
    char b[8] = {0};
    int n = fxh_load(m->cfg, b, sizeof b);
    for (int i = 0; i < (int)m->rows && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < m->count((uint32_t)i)) fxp_set[i] = (uint32_t)(b[i] - '0');
    fxp_swap = n > (int)m->rows && b[m->rows] == 'C';
}
static void save(void)
{
    if (m->save) { m->save(); return; }
    char b[8]; uint32_t n = 0;
    for (; n < m->rows; ++n) b[n] = (char)('0' + fxp_set[n]);
    if (fxp_swap) b[n++] = 'C';
    b[n++] = '\r'; b[n++] = '\n';
    (void)fxh_save(m->cfg, b, n);
}

static void show(int memory)
{
    char t[96], *o = t;
    for (uint32_t i = 0; i < m->rows; ++i) fxh_rows2(i, m->label(i), m->choice(i, fxp_set[i]));
    const uint32_t row = m->rows, n = atomic_load(&done), ms = atomic_load(&last_ms), why = atomic_load(&refused);
    const char *trouble = m->trouble ? m->trouble() : 0;
    if (!fxp_finish) fxh_row(row, "状态: 需要新版 Port");
    else if (!memory) fxh_row(row, "状态: 内存不足");
    else if (trouble) fxh_row(row, trouble);
    else if (!m->on()) fxh_row(row, "状态: 关闭, 照片不变");
    else if (registered == FX_BUSY) fxh_row(row, "状态: 稍后自动重试");      /* the loop below does */
    else if (registered == FX_BUDGET) fxh_row(row, "状态: 名额已满, 未安装");
    else if (registered != FX_OK) fxh_row(row, "状态: 已被占用, 未安装");
    else if (!n) fxh_row(row, why == FX_Z63_PHOTO_FORMAT ? "状态: 此格式不处理" : why == FX_Z63_PHOTO_SIZE ? "状态: 此尺寸不处理" :
                              why ? "状态: 照片无法读取" : fxp_busy() ? "状态: 正在处理" :
                              atomic_load(&seen) ? "状态: 照片未改动" : "状态: 等待拍摄");
    else {
        o = fxh_put(o, "状态: 已处理 "); o = fxh_num(o, n); o = fxh_put(o, " 张, 每张 ");
        o = fxh_num(o, ms / 1000u); o = fxh_put(o, "."); o = fxh_num(o, ms / 100u % 10u); (void)fxh_put(o, " 秒");
        fxh_row(row, t);
    }
}

static void write_log(void)
{
    static char b[8192];
    char *o = fxh_put(b, m->version);
    o = fxh_put(o, "\r\nsettings ");
    for (uint32_t i = 0; i < m->rows; ++i) { o = fxh_num(o, fxp_set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "port "); o = fxh_hex(o, (uint64_t)registered, 8);
    const uint32_t end = atomic_load(&seen);
    o = fxh_put(o, " seen "); o = fxh_num(o, end);
    o = fxh_put(o, " done "); o = fxh_num(o, atomic_load(&done)); o = fxh_put(o, "\r\n");
    for (uint32_t i = end > SHOTS ? end - SHOTS : 0u; i < end; ++i) {
        const Shot *s = &shots[i % SHOTS];
        const FxZ63Photo *p = &s->p;
        const struct { const char *name; uint64_t v; uint32_t hex; } f[] = {
            {"#", p->sequence, 0}, {" step ", p->step, 0}, {" flags ", p->flags, 0}, {" refused ", p->refused, 0},
            {" format ", p->format, 0}, {" posture ", p->posture, 0}, {" size ", p->width, 0}, {"x", p->height, 0},
            {" stride ", p->y_stride, 0}, {"/", p->c_stride, 0}, {" y ", (uintptr_t)p->y, 10}, {" c ", (uintptr_t)p->c, 10},
            {" changed ", s->changed, 0}, {" ms ", s->ms, 0}, {" mean10 ", s->luma, 0}, {" ", s->cb, 0}, {" ", s->cr, 0},
            {" note ", s->note[0], 0}, {" ", s->note[1], 0}};
        for (uint32_t k = 0; k < sizeof f / sizeof *f; ++k) {
            o = fxh_put(o, f[k].name);
            o = f[k].hex ? fxh_hex(o, f[k].v, f[k].hex) : fxh_num(o, f[k].v);
        }
        o = fxh_put(o, "\r\n");
    }
    fxh_log_clear();
    fxh_log(b);
    fxh_log_save();
}

void fxp_main(const FxpModule *module)
{
    m = module;
    if (!fxh_wait_ui(180000u)) return;
    load();
    int memory = m->apply() != 0;
    use(memory && m->on());
    if (m->started) m->started();
    write_log();
    show(memory);
    (void)fxh_rows_show();
    uint32_t presses[FXP_ROWS], shown = atomic_load(&seen), logged = shown, quiet = 0;
    for (uint32_t i = 0; i < m->rows; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(100u);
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
            show(memory);                                    /* the new choice at once, then the work */
            memory = m->apply() != 0;
            use(memory && m->on());
            save();
            show(memory);
        }
        if (registered == FX_BUSY && memory && m->on()) {
            use(1);
            if (registered != FX_BUSY) show(memory);
        }
        uint32_t s = atomic_load(&seen);
        if (s != shown || fxp_busy()) { quiet = 0; if (s != shown) show(memory); shown = s; }
        else if (quiet < 30u && ++quiet == 30u) {            /* three seconds after the last picture */
            show(memory);
            if (s != logged) { write_log(); logged = s; }
        }
    }
    use(0);
    fxp_wait();
}
