#include "af_overlay_scene.h"

enum { CLASS_FACE = 0u, CLASS_HEAD = 2u, CLASS_EYE_A = 4u, CLASS_EYE_B = 5u };

typedef struct {
    uint32_t index;
    uint32_t cls;
    int32_t priority;   /* 3: active af_id, 2: face, 1: head, 0: other */
    int32_t area;
} Candidate;

static int valid_part(const Subject *s, uint32_t c)
{
    return c < SUBJECT_CLASSES && ((s->parts >> c) & 1u) != 0u &&
           s->part[c].w > 0 && s->part[c].h > 0;
}

static uint32_t pick_part(const Subject *s)
{
    if (valid_part(s, CLASS_FACE)) return CLASS_FACE;
    if (valid_part(s, CLASS_HEAD)) return CLASS_HEAD;
    for (uint32_t c = 0u; c < SUBJECT_CLASSES; ++c) {
        if (c == CLASS_EYE_A || c == CLASS_EYE_B) continue;
        if (valid_part(s, c)) return c;
    }
    return SUBJECT_CLASSES;
}

static uint32_t make_clamped(AfOverlayRect *dst, uint32_t cap, uint32_t count,
                             int32_t x, int32_t y, int32_t w, int32_t h,
                             int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y,
                             uint32_t rgb)
{
    if (count >= cap) return count;
    int32_t x0 = x < min_x ? min_x : x;
    int32_t y0 = y < min_y ? min_y : y;
    int32_t x1 = x + w > max_x ? max_x : x + w;
    int32_t y1 = y + h > max_y ? max_y : y + h;
    if (x1 <= x0 || y1 <= y0) return count;
    dst[count].x = (uint16_t)x0;
    dst[count].y = (uint16_t)y0;
    dst[count].w = (uint16_t)(x1 - x0);
    dst[count].h = (uint16_t)(y1 - y0);
    dst[count].rgb = rgb;
    return count + 1u;
}

static uint32_t rect_pixels(const AfOverlayRect *r, uint32_t n)
{
    uint32_t sum = 0u;
    for (uint32_t i = 0u; i < n; ++i) sum += (uint32_t)r[i].w * r[i].h;
    return sum;
}

static uint32_t emit_corners(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                             int32_t vx, int32_t vy, int32_t max_x, int32_t max_y,
                             int32_t t, uint32_t rgb, AfOverlayRect tmp[AF_OVERLAY_CORNER_RECTS])
{
    const int32_t ow = x1 - x0, oh = y1 - y0;
    if (ow < 6 || oh < 6) return 0u;
    if (ow < 12 || oh < 12) t = 1;
    int32_t ax = ow / 4, ay = oh / 4;
    if (ax < 6) ax = 6;
    if (ay < 6) ay = 6;
    if (ax > 18) ax = 18;
    if (ay > 18) ay = 18;
    if (ax * 2 > ow) ax = ow / 2;
    if (ay * 2 > oh) ay = oh / 2;
    if (ax <= t || ay <= t) return 0u;

    uint32_t n = 0u;
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x0, y0, ax, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x0, y0 + t, t, ay - t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x1 - ax, y0, ax, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x1 - t, y0 + t, t, ay - t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x0, y1 - t, ax, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x0, y1 - ay, t, ay - t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x1 - ax, y1 - t, ax, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_CORNER_RECTS, n, x1 - t, y1 - ay, t, ay - t, vx, vy, max_x, max_y, rgb);
    return n;
}

static uint32_t emit_box(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                         int32_t vx, int32_t vy, int32_t max_x, int32_t max_y,
                         int32_t t, uint32_t rgb, AfOverlayRect tmp[AF_OVERLAY_BOX_RECTS])
{
    const int32_t ow = x1 - x0, oh = y1 - y0;
    if (ow < 4 || oh < 4) return 0u;
    if (ow < 10 || oh < 10) t = 1;
    if (t * 2 >= ow || t * 2 >= oh) return 0u;

    uint32_t n = 0u;
    n = make_clamped(tmp, AF_OVERLAY_BOX_RECTS, n, x0, y0, ow, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_BOX_RECTS, n, x0, y1 - t, ow, t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_BOX_RECTS, n, x0, y0 + t, t, oh - 2 * t, vx, vy, max_x, max_y, rgb);
    n = make_clamped(tmp, AF_OVERLAY_BOX_RECTS, n, x1 - t, y0 + t, t, oh - 2 * t, vx, vy, max_x, max_y, rgb);
    return n;
}

static int better(const Candidate *a, const Candidate *b)
{
    if (a->priority != b->priority) return a->priority > b->priority;
    return a->area > b->area;
}

uint32_t af_overlay_build_scene(const Subject *subjects, uint32_t count,
                                int32_t img_w, int32_t img_h, int32_t af_id,
                                const AfOverlayViewArea *view,
                                uint32_t max_rects, uint32_t max_pixels,
                                AfOverlayRect *out, AfOverlayDrawStats *stats)
{
    if (stats) *stats = (AfOverlayDrawStats){0u, 0u, 0u};
    if (!subjects || !view || !out || img_w <= 0 || img_h <= 0 || view->w < 8u || view->h < 8u) return 0u;
    if (max_rects > AF_OVERLAY_MAX_RECTS) max_rects = AF_OVERLAY_MAX_RECTS;
    if (max_pixels > AF_OVERLAY_DS_PIXELS) max_pixels = AF_OVERLAY_DS_PIXELS;
    if (count > SUBJECTS_MAX) count = SUBJECTS_MAX;

    /* Pick top AF_OVERLAY_MAX_SUBJECTS candidates (active af_id first). */
    Candidate top[AF_OVERLAY_MAX_SUBJECTS];
    uint32_t top_n = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        const Subject *s = &subjects[i];
        if (!s->birth || s->blocked) continue;
        const uint32_t cls = pick_part(s);
        if (cls >= SUBJECT_CLASSES) continue;
        const SubjectPart *pt = &s->part[cls];
        Candidate c;
        c.index = i;
        c.cls = cls;
        c.priority = (af_id >= 0 && s->id == af_id) ? 3 : (cls == CLASS_FACE ? 2 : (cls == CLASS_HEAD ? 1 : 0));
        c.area = (int32_t)pt->w * (int32_t)pt->h;

        uint32_t pos = top_n;
        while (pos > 0u && better(&c, &top[pos - 1u])) --pos;
        if (pos >= AF_OVERLAY_MAX_SUBJECTS) continue;
        if (top_n < AF_OVERLAY_MAX_SUBJECTS) ++top_n;
        for (uint32_t k = top_n - 1u; k > pos; --k) top[k] = top[k - 1u];
        top[pos] = c;
    }

    const int32_t vx = view->x, vy = view->y, vw = view->w, vh = view->h;
    const int32_t max_x = vx + vw, max_y = vy + vh;
    uint32_t used_rects = 0u, used_pixels = 0u, drawn = 0u;

    for (uint32_t i = 0u; i < top_n; ++i) {
        const Subject *s = &subjects[top[i].index];
        const SubjectPart *pt = &s->part[top[i].cls];
        int32_t tx0 = (int32_t)pt->x - (int32_t)pt->w / 2;
        int32_t ty0 = (int32_t)pt->y - (int32_t)pt->h / 2;
        int32_t tx1 = tx0 + pt->w, ty1 = ty0 + pt->h;
        if (tx0 < 0) tx0 = 0;
        if (ty0 < 0) ty0 = 0;
        if (tx1 > img_w) tx1 = img_w;
        if (ty1 > img_h) ty1 = img_h;
        if (tx1 <= tx0 || ty1 <= ty0) continue;

        const int32_t x0 = vx + (int32_t)((int64_t)tx0 * vw / img_w);
        const int32_t y0 = vy + (int32_t)((int64_t)ty0 * vh / img_h);
        const int32_t x1 = vx + (int32_t)((int64_t)tx1 * vw / img_w);
        const int32_t y1 = vy + (int32_t)((int64_t)ty1 * vh / img_h);

        const int is_active = (af_id >= 0 && s->id == af_id);
        const uint32_t rgb = is_active ? AF_OVERLAY_COLOR_ACTIVE :
                             (top[i].cls == CLASS_FACE ? AF_OVERLAY_COLOR_FACE : AF_OVERLAY_COLOR_OTHER);

        AfOverlayRect tmp[AF_OVERLAY_CORNER_RECTS];
        uint32_t n = 0u;
        if (is_active && used_rects + AF_OVERLAY_CORNER_RECTS <= max_rects) {
            n = emit_corners(x0, y0, x1, y1, vx, vy, max_x, max_y, 2, rgb, tmp);
            if (n && used_pixels + rect_pixels(tmp, n) > max_pixels)
                n = emit_corners(x0, y0, x1, y1, vx, vy, max_x, max_y, 1, rgb, tmp);
        }
        if (!n && used_rects + AF_OVERLAY_BOX_RECTS <= max_rects) {
            n = emit_box(x0, y0, x1, y1, vx, vy, max_x, max_y, 2, rgb, tmp);
            if (n && used_pixels + rect_pixels(tmp, n) > max_pixels)
                n = emit_box(x0, y0, x1, y1, vx, vy, max_x, max_y, 1, rgb, tmp);
        }
        if (!n) continue;
        const uint32_t px = rect_pixels(tmp, n);
        if (used_rects + n > max_rects || used_pixels + px > max_pixels) continue;
        for (uint32_t k = 0u; k < n; ++k) out[used_rects + k] = tmp[k];
        used_rects += n;
        used_pixels += px;
        ++drawn;
    }

    if (stats) {
        stats->rects = used_rects;
        stats->pixels = used_pixels;
        stats->subjects_drawn = drawn;
    }
    return used_rects;
}

uint32_t af_overlay_build_stock_box(const Subject *subjects, uint32_t count,
                                   int32_t img_w, int32_t img_h, int32_t af_id,
                                   const AfOverlayViewArea *view,
                                   uint32_t max_rects, uint32_t max_pixels,
                                   AfOverlayRect *out, AfOverlayDrawStats *stats)
{
    const Subject *best = 0;
    if (stats) *stats = (AfOverlayDrawStats){0};
    if (!subjects || count > SUBJECTS_MAX || !view || !out) return 0u;
    for (uint32_t i = 0; i < count; ++i) {
        const Subject *s = &subjects[i];
        const uint32_t c = pick_part(s);
        if (s->blocked || !s->birth || s->id < 0 || s->number >= SUBJECTS_MAX ||
            c >= SUBJECT_CLASSES) continue;
        const SubjectPart *p = &s->part[c];
        if ((p->source != 1u && p->source != 2u) || p->w > img_w || p->h > img_h ||
            p->x < 0 || p->x >= img_w || p->y < 0 || p->y >= img_h) continue;
        if (!best || s->id == af_id) best = s;
        if (s->id == af_id) break;
    }
    if (!best) return 0u;
    const uint32_t n = af_overlay_build_scene(best, 1u, img_w, img_h, af_id, view,
                                               max_rects, max_pixels, out, 0);
    uint32_t pixels = 0u;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t x0 = out[i].x & ~1u;
        const uint32_t x1 = (out[i].x + out[i].w + 1u) & ~1u;
        if (x0 < view->x || x1 > view->x + view->w) return 0u;
        pixels += (x1 - x0) * out[i].h;
    }
    if (!n || pixels > max_pixels) return 0u;
    if (stats) *stats = (AfOverlayDrawStats){n, pixels, 1u};
    return n;
}
