/* See guide_record.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * GUIDEn.DAT keeps the layout of the native version, so the same reader opens both: a 64-byte note, a 4096-byte
 * state page, the chip looks, the sensor positions, and the Port's recorder from GR_FRONT on. What only the native
 * version knew (display registers, code callers, the chip looks) stays 0; the looks say so with their result. */
#include "fxhost.h"
#include "guide_record.h"

#define PAGE  64u                        /* the state page in the file */
#define LOOK  (PAGE + 4096u)
#define POS   (LOOK + 32u + 7u * 2u * 128u)
_Static_assert(POS + 8u + 8u * GM_POSITIONS <= GR_FRONT, "fits");
_Static_assert(sizeof(struct gm_log) == 16u && sizeof(struct gm_pos) == 8u, "wire forms");

static void put32(uint8_t *b, uint32_t at, uint32_t v) { for (uint32_t i = 0; i < 4u; ++i) b[at + i] = (uint8_t)(v >> 8u * i); }
static void put64(uint8_t *b, uint32_t at, uint64_t v) { put32(b, at, (uint32_t)v); put32(b, at + 4u, (uint32_t)(v >> 32)); }
static void copy(uint8_t *d, const void *s, uint32_t n) { for (uint32_t i = 0; i < n; ++i) d[i] = ((const uint8_t *)s)[i]; }

void record_front(uint8_t b[GR_FRONT], const SgStatus *s, const struct motion *m)
{
    for (uint32_t i = 0; i < GR_FRONT; ++i) b[i] = 0u;
    const uint32_t a = s->active, hold = (a & SG_HOLD_CENTER) != 0u, steady = (a & SG_STEADY_PIXEL_SHIFT) != 0u;
    put32(b, 0, 0x46454447u); put32(b, 4, 1u); put32(b, 8, (uint32_t)m->hz); put32(b, 12, 4096u);      /* 'GDEF' */
    put64(b, 16, m->last_report > m->last_shot ? m->last_report : m->last_shot);
    put32(b, 24, GM_X); put32(b, 28, GM_Y); put32(b, 32, GM_LIMIT_PX); put32(b, 36, 2304u);
    put32(b, 40, hold | steady << 1 | hold << 2 | (uint32_t)((a & SG_SLOW_DRIFT) != 0u) << 3 | steady << 4 | steady << 5);
    put32(b, 44, s->sport_as_normal); put32(b, 48, s->shift_as_normal);

    uint8_t *g = b + PAGE;
    put32(g, 0, 0x31545347u); put32(g, 4, (a & SG_ENABLE) != 0u);                                       /* 'GST1' */
    put64(g, 0x10, m->hz); put64(g, 0x18, m->last_shot); put64(g, 0x20, m->last_report); put64(g, 0x28, m->t0); put64(g, 0x30, m->prev_t);
    put32(g, 0x38, m->expect); put32(g, 0x3c, m->shots); put32(g, 0x40, m->bursts); put32(g, 0x44, m->have_prev);
    put32(g, 0x48, (uint32_t)m->prev_a); put32(g, 0x4c, (uint32_t)m->prev_b); put64(g, 0x50, (uint64_t)m->sum_a); put64(g, 0x58, (uint64_t)m->sum_b);
    put32(g, 0x60, (uint32_t)m->img_x); put32(g, 0x64, (uint32_t)m->img_y); put32(g, 0x68, (uint32_t)m->max_x); put32(g, 0x6c, (uint32_t)m->max_y);
    put32(g, 0x70, (uint32_t)m->dot_x); put32(g, 0x74, (uint32_t)m->dot_y); put32(g, 0x88, (uint32_t)m->dot_x); put32(g, 0x8c, (uint32_t)m->dot_y);
    put32(g, 0x94, s->draws); put32(g, 0x98, s->draws_refused); put32(g, 0xa0, m->reports); put32(g, 0xa4, m->exposures); put32(g, 0xac, m->log_n);
    copy(g + 0x100, m->log, (uint32_t)sizeof m->log);
    /* what the display notes of the native version say about a long exposure */
    put32(g, 0x924, (a & SG_SCREEN_PIXEL_SHIFT) != 0u); put32(g, 0x928, s->shift_screen_kept);
    put64(g, 0xf48, m->blank_end); put32(g, 0xf50, m->blank); put32(g, 0xf54, m->end); put32(g, 0xf58, m->blank_reports);
    put32(g, 0xf5c, (a & SG_SCREEN_EXPOSURE) != 0u); put32(g, 0xf60, s->exposure_screen_kept); put32(g, 0xf74, m->kept); put32(g, 0xf98, m->sensor_entries);

    put32(b, LOOK, 0x4b4c5256u); put32(b, LOOK + 4u, 7u); put32(b, LOOK + 8u, 2u); put32(b, LOOK + 12u, 128u);      /* 'VRLK' */
    put32(b, LOOK + 16u, (uint32_t)-50);                                                              /* not read */
    put32(b, POS, 0x31534f50u); put32(b, POS + 4u, m->pos_n);                                           /* 'POS1' */
    copy(b + POS + 8u, m->pos, (uint32_t)sizeof m->pos);
}

static int32_t new_file(const char *stem, int *fd)
{
    if (!fxh_can_write()) return GR_READ_ONLY;
    char name[16];
    for (int32_t n = 0; n < 100; ++n) {
        char *o = fxh_put(name, stem);
        o = fxh_num(o, (uint32_t)n); o = fxh_put(o, ".DAT"); *o = 0;
        const int old = fxh_open(name, HOST_READ);
        if (old >= 0) { (void)fxh_close(old); continue; }
        *fd = fxh_open(name, HOST_WRITE);
        return *fd < 0 ? GR_OPEN : n;
    }
    return GR_FULL;
}
/* fxh_write completes the header before area() starts copying recorder chunks. */
_Static_assert(SG_READ_MAX <= GR_FRONT, "record chunk must fit");
static uint8_t record_buf[GR_FRONT];

static int32_t area(uint64_t service, uint32_t which, uint32_t bytes, int fd)      /* 0, or GR_... */
{
    for (uint32_t at = 0; at < bytes;) {
        const SgRead q = {.area = which, .offset = at, .bytes = bytes - at < SG_READ_MAX ? bytes - at : SG_READ_MAX};
        const FxServiceReply *r;
        if (fxh_call(service, SG_READ, &q, (uint32_t)sizeof q, &r) != FX_OK || r->bytes != q.bytes) return GR_READ;
        copy(record_buf, r->data, q.bytes);                       /* the next call reuses the reply */
        if (fxh_write(fd, record_buf, q.bytes) != (int)q.bytes) return GR_WRITE;
        at += q.bytes;
    }
    return 0;
}

int32_t record_parameters(uint64_t service, const SgStatus *s)
{
    int fd = -1;
    if (!s->parameter_bytes || s->parameter_bytes > 65536u) return GR_READ;
    const int32_t n = new_file("VRPAR", &fd);
    if (n < 0) return n;
    const int32_t e = area(service, SG_AREA_PARAMETERS, s->parameter_bytes, fd);
    return fxh_close(fd) ? GR_WRITE : e ? e : n;
}
int32_t record_save(uint64_t service, const SgStatus *s, const struct motion *m)
{
    int fd = -1;
    const int32_t n = new_file("GUIDE", &fd);
    if (n < 0) return n;
    record_front(record_buf, s, m);
    int32_t e = fxh_write(fd, record_buf, GR_FRONT) == (int)GR_FRONT ? 0 : GR_WRITE;
    if (!e && s->recorder_bytes && s->recorder_bytes <= 1048576u) e = area(service, SG_AREA_RECORDER, s->recorder_bytes, fd);
    return fxh_close(fd) ? GR_WRITE : e ? e : n;
}
