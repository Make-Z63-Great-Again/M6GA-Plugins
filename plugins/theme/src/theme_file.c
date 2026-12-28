/* Reading and checking a theme file (.Z6T). The whole file is checked before anything is sent to the Port. It is read
 * in pieces, so its size does not matter to the module's memory. What only the camera can tell (icon sizes, screens,
 * font format) is left to the Port.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * File: header; icon directory; icon data (PNG files); then the sections COLR, FONT, LAYT, BKGD, each with a header
 * {magic, count, CRC-32, bytes}. pc/z6theme.py describes and writes them. */
#include "theme.h"

#define FILE_MAGIC 0x3154365au           /* 'Z6T1' */
#define COLR_MAGIC 0x524c4f43u
#define FONT_MAGIC 0x544e4f46u
#define LAYT_MAGIC 0x5459414cu
#define BKGD_MAGIC 0x44474b42u
#define DATA_MAX (12u << 20)
#define LAYT_MAX (256u << 10)
#define BKGD_MAX (4u << 20)
#define BKGD_HEAD 48u                    /* {w, h, format, bytes per pixel, flags, tab colour}, {off, bytes, crc, 0} twice */
#define BKGD_FORMAT 2u
#define ELEMENTS_MAX 6000u

uint8_t theme_buf[THEME_BUF] __attribute__((aligned(16))), theme_buf2[THEME_BUF2] __attribute__((aligned(16)));

/* ---- reading ---- */
int reader_open(Reader *r, const char *path, uint8_t *buf, uint32_t cap)
{
    *r = (Reader){.fd = fxh_open(path, HOST_READ), .buf = buf, .cap = cap};
    return r->fd >= 0;
}
void reader_close(Reader *r) { if (r->fd >= 0) (void)fxh_close(r->fd); r->fd = -1; }

/* pos: the file offset of buf[at] */
int reader_seek(Reader *r, uint32_t offset)
{
    if (offset >= r->pos && offset - r->pos <= r->have - r->at) { reader_skip(r, offset - r->pos); return 1; }
    r->at = r->have = 0u; r->pos = offset;
    return fxh_seek(r->fd, offset) == (int64_t)offset;
}
const uint8_t *reader_need(Reader *r, uint32_t n)
{
    if (n > r->cap || fxh_stopping()) return 0;
    if (r->have - r->at < n) {
        const uint32_t left = r->have - r->at;
        for (uint32_t i = 0; i < left; ++i) r->buf[i] = r->buf[r->at + i];
        r->at = 0u; r->have = left;
        const int got = fxh_read(r->fd, r->buf + left, r->cap - left);
        if (got < 0) return 0;
        r->have += (uint32_t)got;
        if (r->have < n) return 0;
    }
    return r->buf + r->at;
}
void reader_skip(Reader *r, uint32_t n) { r->at += n; r->pos += n; }
int reader_get(Reader *r, void *to, uint32_t n)
{
    uint8_t *o = to;
    while (n) {
        const uint32_t k = n < r->cap ? n : r->cap;
        const uint8_t *p = reader_need(r, k);
        if (!p) return 0;
        for (uint32_t i = 0; i < k; ++i) o[i] = p[i];
        reader_skip(r, k); o += k; n -= k;
    }
    return 1;
}

uint32_t theme_get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ---- CRC-32 (zlib's) ---- */
static uint32_t table[256];
static void crc_add(uint32_t *crc, const uint8_t *p, uint32_t n)
{
    if (!table[1])
        for (uint32_t i = 0; i < 256u; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    uint32_t c = ~*crc;
    while (n--) c = table[(c ^ *p++) & 0xffu] ^ (c >> 8);
    *crc = ~c;
}
/* the CRC of n bytes at `off`; on the way also that of two parts inside them (`part` may be 0) */
static int crc_range(Reader *r, uint32_t off, uint32_t n, uint32_t *crc, ThemePart *const part[2])
{
    *crc = 0u;
    if (!reader_seek(r, off)) return 0;
    while (n) {
        const uint32_t k = n < r->cap ? n : r->cap, from = r->pos;
        const uint8_t *p = reader_need(r, k);
        if (!p) return 0;
        crc_add(crc, p, k);
        for (uint32_t i = 0; part && i < 2u; ++i) {
            const uint32_t end = part[i]->off + part[i]->bytes, a = part[i]->off > from ? part[i]->off : from;
            const uint32_t b = end < from + k ? end : from + k;
            if (a < b) crc_add(&part[i]->crc, p + (a - from), b - a);
        }
        reader_skip(r, k); n -= k;
    }
    return 1;
}

/* ---- the header ---- */
uint32_t theme_id(const ThemeHeader *h)
{
    return (h->dir_crc ^ h->colr_off ^ (h->font_off << 1) ^ (h->layt_off << 2) ^ h->tail_crc) | 1u;
}
static int32_t header_ok(ThemeHeader *h, const PortThemeInfo *camera)
{
    if (h->magic != FILE_MAGIC || h->version < 1u || h->version > 5u || h->bytes != sizeof *h) return TH_NOT_THEME;
    if (!h->icons || h->icons > 65536u || (camera && (h->icons != camera->icons || h->table_crc != camera->icon_table_crc)))
        return TH_OTHER_FIRMWARE;
    if (h->version < 2u) h->colr_off = h->font_off = h->tail_crc = 0u;
    if (h->version < 3u) h->layt_off = 0u;
    if (h->version < 4u) h->bkgd_off = 0u;
    if (h->version < 5u && !h->count && !h->colr_off && !h->font_off && !h->layt_off && !h->bkgd_off) return TH_HEADER;
    if (h->count > h->icons || h->data_bytes > DATA_MAX || h->data_off < h->bytes + h->count * THEME_ICON_BYTES) return TH_HEADER;
    if (h->data_bytes > UINT32_MAX - h->data_off) return TH_HEADER;
    const uint32_t end = h->data_off + h->data_bytes, s[4] = {h->colr_off, h->font_off, h->layt_off, h->bkgd_off};
    for (uint32_t i = 0; i < 4u; ++i) if (s[i] && s[i] < end) return TH_HEADER;
    return 0;
}
int32_t theme_header(const char *path, ThemeHeader *h, const PortThemeInfo *camera)
{
    const int fd = fxh_open(path, HOST_READ);
    if (fd < 0) return TH_OPEN;
    const int n = fxh_read(fd, h, (uint32_t)sizeof *h);
    (void)fxh_close(fd);
    return n == (int)sizeof *h ? header_ok(h, camera) : TH_READ;
}

/* ---- the parts ---- */
static int section(Reader *r, uint32_t off, uint32_t magic, ThemeSection *s)
{
    return off < 0x7fffffffu && reader_seek(r, off) && reader_get(r, s, (uint32_t)sizeof *s) && s->magic == magic && s->count;
}

static int32_t icons_ok(ThemeFile *t, Reader *r)
{
    const ThemeHeader *h = &t->h;
    uint32_t crc;
    if (!h->count) return 0;
    if (!crc_range(r, h->bytes, h->count * THEME_ICON_BYTES, &crc, 0)) return TH_DIR_READ;
    if (crc != h->dir_crc) return TH_DIR_CRC;
    if (!reader_seek(r, h->bytes)) return TH_DIR_READ;
    int32_t bad = 0;
    for (uint32_t k = 0; k < h->count; ++k) {
        ThemeIcon e;
        if (!reader_get(r, &e, (uint32_t)sizeof e)) return TH_DIR_READ;
        if (e.icon >= h->icons || e.off > h->data_bytes || e.bytes > h->data_bytes - e.off || e.bytes < 33u) { bad = TH_ICON_ENTRY; break; }
        t->icon_bytes += (e.bytes + 15u) & ~15u;
        if (t->icon_bytes > 2u * DATA_MAX) { bad = TH_ICON_ENTRY; break; }       /* icons sharing their data without end */
    }
    if (!crc_range(r, h->data_off, h->data_bytes, &crc, 0)) return TH_DATA_READ;
    return crc != h->data_crc ? TH_DATA_CRC : bad;
}

static int32_t colours_ok(const ThemeFile *t, Reader *r, const PortThemeInfo *camera)
{
    uint32_t crc, found = 0u;
    if (!crc_range(r, t->h.colr_off + 16u, t->colours.bytes, &crc, 0) || crc != t->colours.crc) return TH_COLOUR_CRC;
    if (!reader_seek(r, t->h.colr_off + 16u)) return TH_COLOUR_CRC;
    for (uint32_t k = 0; k < t->colours.count; ++k) {
        const uint8_t *p = reader_need(r, 8u);
        if (!p) return TH_COLOUR_CRC;
        const uint32_t w = theme_get32(p), kind = w & 0xffffu, n = w >> 16;
        if (kind > 1u || n >= (kind ? camera->gradient_colours : camera->colours)) return TH_COLOUR;
        if (!kind) for (uint32_t j = 0; j < t->motion.count; ++j)
            if (t->motion.item[j].slot == n) found |= 1u << j;
        reader_skip(r, 8u);
    }
    return found == (1u << t->motion.count) - 1u ? 0 : TH_COLOUR;
}

static int32_t fonts_ok(ThemeFile *t, Reader *r, const PortThemeInfo *camera)
{
    uint32_t crc;
    if (!crc_range(r, t->h.font_off + 16u, t->fonts.bytes, &crc, 0) || crc != t->fonts.crc) return TH_FONT_CRC;
    if (!reader_seek(r, t->h.font_off + 16u) || !reader_get(r, t->font, t->fonts.bytes)) return TH_FONT_CRC;
    for (uint32_t k = 0; k < t->fonts.count; ++k) {
        const ThemeFont *f = &t->font[k];
        if (f->slot >= camera->fonts) return TH_FONT;
        if (f->off & 0x80000000u) { if ((f->off & 0xffu) >= camera->fonts) return TH_FONT; }
        else if (f->bytes < 64u || f->bytes > THEME_FONT_BYTES_MAX || f->off < 16u + t->fonts.bytes) return TH_FONT;
        for (uint32_t j = 0; j < k; ++j) if (t->font[j].slot == f->slot) return TH_FONT;
    }
    return 0;
}

/* per screen {screen, u16 elements, u16 places, crc, u16 moves, 10 bytes 0}, its places, its moves {u16 element, 0,
 * landscape, portrait, 4 colours}. The colours are the camera's own and are not used. */
static int32_t layout_ok(const ThemeFile *t, Reader *r)
{
    static uint32_t screens[THEME_SCREENS_MAX], places[THEME_PLACES_MAX];
    const uint32_t base = t->h.layt_off + 16u, all = t->layout.bytes;
    uint32_t crc, o = 0, np = 0;
    if (!crc_range(r, base, all, &crc, 0) || crc != t->layout.crc || !reader_seek(r, base)) return TH_LAYOUT_DATA;
    for (uint32_t k = 0; k < t->layout.count; ++k) {
        const uint8_t *p = o + THEME_SCREEN_BYTES <= all ? reader_need(r, THEME_SCREEN_BYTES) : 0;
        if (!p) return TH_LAYOUT_DATA;
        const uint32_t w = theme_get32(p + 4), elements = w & 0xffffu, ns = w >> 16, moves = theme_get32(p + 12) & 0xffffu;
        screens[k] = theme_get32(p);
        if (!elements || elements > ELEMENTS_MAX || !ns || ns > PORT_THEME_PLACES_MAX || !moves || moves > elements) return TH_LAYOUT;
        o += THEME_SCREEN_BYTES + 4u * ns + THEME_MOVE_BYTES * moves;
        if (o > all) return TH_LAYOUT_DATA;
        if (np + ns > THEME_PLACES_MAX) return TH_LAYOUT_DATA;
        for (uint32_t j = 0; j < k; ++j) if (screens[j] == screens[k]) return TH_LAYOUT;
        reader_skip(r, THEME_SCREEN_BYTES);
        for (uint32_t j = 0; j < ns; ++j, ++np) {
            if (!(p = reader_need(r, 4u))) return TH_LAYOUT_DATA;
            places[np] = theme_get32(p);
            for (uint32_t i = 0; i < np; ++i) if (places[i] == places[np]) return TH_LAYOUT;
            reader_skip(r, 4u);
        }
        for (uint32_t j = 0; j < moves; ++j) {
            if (!(p = reader_need(r, THEME_MOVE_BYTES))) return TH_LAYOUT_DATA;
            if ((theme_get32(p) & 0xffffu) >= elements) return TH_LAYOUT;
            for (uint32_t c = 0; c < 8u; ++c) {
                const int32_t v = (int16_t)((uint32_t)p[4u + 2u * c] | (uint32_t)p[5u + 2u * c] << 8);
                if (v < -1024 || v > 2047) return TH_LAYOUT;
            }
            reader_skip(r, THEME_MOVE_BYTES);
        }
    }
    return o == all ? 0 : TH_LAYOUT_DATA;
}

int theme_png(const uint8_t *p)
{
    if (theme_get32(p) != 0x474e5089u || theme_get32(p + 4) != 0x0a1a0a0du || be32(p + 8) != 13u || theme_get32(p + 12) != 0x52444849u)
        return TH_ICON_PNG;
    return p[28] ? TH_ICON_TYPE : 0;
}

static int32_t picture_ok(ThemeFile *t, Reader *r, const PortThemeInfo *camera)
{
    const uint32_t base = t->h.bkgd_off + 16u, all = t->picture.bytes;
    uint8_t b[BKGD_HEAD];
    uint32_t crc;
    if (!reader_seek(r, base) || !reader_get(r, b, BKGD_HEAD)) return TH_PICTURE_DATA;
    const uint32_t size = theme_get32(b), form = theme_get32(b + 4), flags = theme_get32(b + 8);
    const uint32_t png = theme_get32(b + 16), png_bytes = theme_get32(b + 20), rgb = theme_get32(b + 32), rgb_bytes = theme_get32(b + 36);
    int32_t bad = 0;
    t->tab_colour = theme_get32(b + 12);
    if ((size & 0xffffu) != camera->picture_width || size >> 16 != camera->picture_height) bad = TH_PICTURE;
    else if (form != (BKGD_FORMAT | 3u << 16)) bad = TH_PICTURE_OLD;
    else if ((flags & ~1u) || t->tab_colour >= camera->colours) bad = TH_PICTURE;
    else if (rgb < BKGD_HEAD || rgb > all || rgb_bytes != 3u * camera->picture_width * camera->picture_height || rgb_bytes > all - rgb) bad = TH_PICTURE;
    else {
        t->pixels = (ThemePart){base + rgb, rgb_bytes, 0u};
        if (flags) {
            if (png < BKGD_HEAD || png > all || png_bytes > all - png || (png & 3u)) bad = TH_PICTURE;
            else t->png = (ThemePart){base + png, png_bytes, 0u};
        }
    }
    ThemePart *const parts[2] = {&t->pixels, &t->png};
    if (!crc_range(r, base, all, &crc, parts) || crc != t->picture.crc) return TH_PICTURE_DATA;
    if (bad || !t->png.bytes) return bad ? bad : flags ? TH_PICTURE_PNG : 0;
    const uint8_t *p = png_bytes >= 57u && reader_seek(r, t->png.off) ? reader_need(r, 33u) : 0;
    if (!p || theme_png(p) || be32(p + 16) != camera->picture_width || be32(p + 20) != camera->picture_height || p[24] != 8u ||
        p[25] != 6u || p[26] || p[27]) return TH_PICTURE_PNG;
    return t->png.crc == theme_get32(b + 24) ? 0 : TH_PICTURE;
}

/* V5 puts UXT1 between the icon directory and image data. Keep the checked
 * records in the module so a second open cannot substitute menu bindings. */
static int32_t extensions(ThemeFile *t, Reader *r, const PortThemeInfo *camera)
{
    const uint32_t at = t->h.bytes + t->h.count * THEME_ICON_BYTES;
    uint32_t x[4], crc = 0;
    if (!reader_seek(r, at) || !reader_get(r, x, sizeof x) || x[0] != 0x31545855u ||
        (!x[1] && !x[2]) || x[1] > THEME_TEXT_MAX || x[2] > PORT_THEME_MOTION_MAX) return TH_SECTION;
    const uint32_t texts = x[1] * sizeof(ThemeText), motions = x[2] * sizeof(PortThemeMotionItem);
    if (at + sizeof x + texts + motions != t->h.data_off || !reader_get(r, t->text, texts) ||
        !reader_get(r, t->motion.item, motions)) return TH_SECTION;
    crc_add(&crc, (const uint8_t *)t->text, texts);
    crc_add(&crc, (const uint8_t *)t->motion.item, motions);
    if (crc != x[3] || theme_text_validate(t->text, x[1])) return TH_SECTION;
    if (x[2] && !t->h.colr_off) return TH_COLOUR;
    if (x[2] && (!(camera->parts & PORT_THEME_PART_MOTION) || !(camera->parts & PORT_THEME_PART_COLOURS))) return TH_NO_SERVICE;
    for (uint32_t i = 0; i < x[2]; ++i) {
        const PortThemeMotionItem *a = &t->motion.item[i];
        if (a->slot >= camera->colours || a->duration < 16u || a->duration > 3000u || (a->flags & ~3u)) return TH_SECTION;
        for (uint32_t j = 0; j < i; ++j) if (t->motion.item[j].slot == a->slot) return TH_SECTION;
    }
    t->text_count = x[1];
    t->motion.count = x[2];
    return 0;
}

static int32_t check(ThemeFile *t, Reader *r, const PortThemeInfo *camera)
{
    ThemeHeader *h = &t->h;
    if (!reader_get(r, h, (uint32_t)sizeof *h)) return TH_READ;
    int32_t q = header_ok(h, camera);
    if (q) return q;
    if (h->version == 5u && (q = extensions(t, r, camera)) != 0) return q;
    if (h->colr_off && (!section(r, h->colr_off, COLR_MAGIC, &t->colours) || t->colours.count > camera->colours + camera->gradient_colours ||
                        t->colours.bytes != 8u * t->colours.count)) return TH_SECTION;
    if (h->font_off && (!section(r, h->font_off, FONT_MAGIC, &t->fonts) || t->fonts.count > THEME_FONTS_MAX ||
                        t->fonts.bytes != 16u * t->fonts.count)) return TH_SECTION;
    if (h->layt_off && (!section(r, h->layt_off, LAYT_MAGIC, &t->layout) || t->layout.count > THEME_SCREENS_MAX ||
                        t->layout.bytes < 24u || t->layout.bytes > LAYT_MAX || (t->layout.bytes & 3u))) return TH_LAYOUT_DATA;
    if (h->bkgd_off && (!section(r, h->bkgd_off, BKGD_MAGIC, &t->picture) || t->picture.bytes < BKGD_HEAD ||
                        t->picture.bytes > BKGD_MAX || (t->picture.bytes & 3u))) return TH_PICTURE_DATA;
    if ((q = icons_ok(t, r)) != 0) return q;
    if (t->colours.count && (q = colours_ok(t, r, camera)) != 0) return q;
    if (t->fonts.count && (q = fonts_ok(t, r, camera)) != 0) return q;
    if (t->layout.count && (q = layout_ok(t, r)) != 0) return q;
    if (t->picture.count && (q = picture_ok(t, r, camera)) != 0) return q;
    return 0;
}
int32_t theme_check(ThemeFile *t, const char *path, const PortThemeInfo *camera)
{
    Reader r;
    *t = (ThemeFile){0};
    if (!reader_open(&r, path, theme_buf, THEME_BUF)) return TH_OPEN;
    const int32_t q = check(t, &r, camera);
    reader_close(&r);
    return fxh_stopping() ? TH_STOPPED : q;
}
