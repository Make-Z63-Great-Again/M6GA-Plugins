/* Handing a checked theme to the Port ("camera.ui.theme", include/port_ui_theme.h): one transaction, the larger items
 * straight from the read buffer in pieces.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "theme.h"

static uint64_t service, transaction, answer0;
static uint32_t piece;

static int32_t reason(FxResult r, uint32_t why)
{
    switch (why) {
    case PORT_THEME_WHY_FIRMWARE: return TH_FIRMWARE;
    case PORT_THEME_WHY_CODE: return TH_CODE;
    case PORT_THEME_WHY_TABLES: return TH_TABLES;
    case PORT_THEME_WHY_OTHER: return TH_OTHER;
    case PORT_THEME_WHY_ROOM: return TH_ROOM;
    case PORT_THEME_WHY_MEMORY: return TH_MEMORY;
    case PORT_THEME_WHY_ICON: return TH_ICON_SIZE;
    case PORT_THEME_WHY_LAYOUT: return TH_LAYOUT;
    case PORT_THEME_WHY_SCREEN: return TH_SCREEN;
    case PORT_THEME_WHY_PICTURE: return TH_PICTURE_PNG;
    case PORT_THEME_WHY_CHECKSUM: return TH_ICON_CRC;
    default: break;
    }
    fxh_log_num("the service refused, result ", (uint32_t)r);
    return TH_REFUSED;
}

/* one request, sent again while the Port is busy (up to about 5 s) */
static FxResult ask(uint32_t operation, const void *data, uint32_t bytes, const FxServiceReply **a)
{
    if (!service && fxh_open_service(PORT_THEME_SERVICE, PORT_THEME_VERSION, &service) != FX_OK) { service = 0u; return FX_CAPABILITY; }
    for (uint32_t t = 0;; ++t) {
        const FxResult r = fxh_call(service, operation, data, bytes, a);
        if (r != FX_BUSY || t >= 100u || fxh_stopping()) return r;
        fxh_sleep(50u);
    }
}
/* a request of the transaction: 0 with answer0, or the reason. A refusal has ended the transaction. */
static int32_t tell(uint32_t operation, const void *data, uint32_t bytes)
{
    const FxServiceReply *a;
    const FxResult r = ask(operation, data, bytes, &a);
    if (!service) return TH_NO_SERVICE;
    if (r == FX_OK) { answer0 = a->value[0]; return 0; }
    if (r != FX_BUSY) transaction = 0u;
    return reason(r, (uint32_t)a->value[1]);
}

int32_t theme_query(PortThemeInfo *info)
{
    const FxServiceReply *a;
    *info = (PortThemeInfo){0};
    const FxResult r = ask(PORT_THEME_QUERY, 0, 0u, &a);
    if (!service) return TH_NO_SERVICE;
    if (r != FX_OK || a->bytes < sizeof *info) return TH_REFUSED;
    for (uint32_t i = 0; i < sizeof *info; ++i) ((uint8_t *)info)[i] = a->data[i];
    return info->abi == 1u && info->bytes >= sizeof *info && info->piece_max >= 4096u ? 0 : TH_REFUSED;
}
int32_t theme_revert(void)
{
    int32_t q = theme_text_apply(0, 0u);
    if (q) return q;
    const FxServiceReply *a;
    const FxResult r = ask(PORT_THEME_REVERT, 0, 0u, &a);
    if (r == FX_OK) return 0;
    q = !service ? TH_NO_SERVICE : reason(r, (uint32_t)a->value[1]);
    theme_text_rollback();
    return q;
}

/* The start every message with a first piece has. */
typedef struct { uint64_t transaction; PortThemePiece first; } Item;
_Static_assert(__builtin_offsetof(PortThemeIcon, first) == 8u && __builtin_offsetof(PortThemeLayout, first) == 8u &&
               __builtin_offsetof(PortThemeBackground, first) == 8u && __builtin_offsetof(PortThemeFont, first) == 8u, "items begin alike");

/* An item whose bytes stand at `off` in the file. pad: go on with zeros where the file ends too early (a font: the
 * Port then leaves it out for its checksum, as the native version did). */
static int32_t send(Reader *r, uint32_t operation, void *message, uint32_t message_bytes, uint32_t off, uint32_t bytes, int pad)
{
    Item *m = message;
    uint32_t left = bytes;
    int ended = !reader_seek(r, off);
    if (ended && !pad) return TH_READ;
    m->transaction = transaction;
    while (left) {
        const uint32_t n = left < piece ? left : piece;
        const uint8_t *p = ended ? 0 : reader_need(r, n);
        int32_t q;
        if (!p) {
            if (!pad || fxh_stopping()) return TH_READ;
            ended = 1;
            for (uint32_t i = 0; i < n; ++i) r->buf[i] = 0u;
            r->at = r->have = 0u;
            p = r->buf;
        }
        const PortThemePiece here = {(uintptr_t)p, n, 0u};
        if (operation == PORT_THEME_ICON && left == bytes && (q = theme_png(p)) != 0) return q;
        if (left == bytes) { m->first = here; q = tell(operation, message, message_bytes); }
        else { const PortThemeData d = {transaction, here}; q = tell(PORT_THEME_DATA, &d, (uint32_t)sizeof d); }
        if (q) return q;
        if (!ended) reader_skip(r, n);
        left -= n;
        if (!answer0) return 0;                                /* complete, or the Port needs no more of it */
        if (answer0 != left) { fxh_log("the service lost count of an item\r\n"); return TH_REFUSED; }
    }
    return 0;
}

static int32_t icons(const ThemeFile *t, const char *path, Reader *r)
{
    Reader d;                                                  /* the directory, read alongside the data */
    int32_t q = 0;
    if (!reader_open(&d, path, theme_buf2, THEME_BUF2)) return TH_OPEN;
    if (!reader_seek(&d, t->h.bytes)) q = TH_DIR_READ;
    for (uint32_t k = 0; !q && k < t->h.count; ++k) {
        ThemeIcon e = {0};
        if (!reader_get(&d, &e, (uint32_t)sizeof e)) q = TH_DIR_READ;
        else if (e.icon >= t->h.icons || e.bytes < 33u || e.off > t->h.data_bytes || e.bytes > t->h.data_bytes - e.off)
            q = TH_ICON_ENTRY;
        else if (e.mask > 1u) q = TH_ICON_KIND;
        else {
            PortThemeIcon m = {.icon = e.icon, .mask = e.mask, .bytes = e.bytes, .crc = e.crc};
            q = send(r, PORT_THEME_ICON, &m, (uint32_t)sizeof m, t->h.data_off + e.off, e.bytes, 0);
        }
        if (q) fxh_log_num("icon ", e.icon);
    }
    reader_close(&d);
    return q;
}

static int32_t colours(const ThemeFile *t, Reader *r)
{
    PortThemeColours m;
    if (!reader_seek(r, t->h.colr_off + 16u)) return TH_COLOUR_CRC;
    for (uint32_t done = 0; done < t->colours.count; done += m.count) {
        m.transaction = transaction; m.reserved = 0u;
        m.count = t->colours.count - done < PORT_THEME_COLOURS_MAX ? t->colours.count - done : PORT_THEME_COLOURS_MAX;
        for (uint32_t i = 0; i < m.count; ++i) {
            const uint8_t *p = reader_need(r, 8u);
            if (!p) return TH_COLOUR_CRC;
            const uint32_t w = theme_get32(p);
            m.colour[i] = (PortThemeColour){(w & 0xffffu ? PORT_THEME_GRADIENT : 0u) + (w >> 16), theme_get32(p + 4)};
            reader_skip(r, 8u);
        }
        const int32_t q = tell(PORT_THEME_COLOURS, &m, 16u + 8u * m.count);
        if (q) return q;
    }
    return 0;
}

static int32_t layout(const ThemeFile *t, Reader *r)
{
    PortThemeMove *const out = (PortThemeMove *)(void *)theme_buf2;
    const uint32_t most = THEME_BUF2 / (uint32_t)sizeof *out;
    uint32_t at = t->h.layt_off + 16u;
    for (uint32_t k = 0; k < t->layout.count; ++k) {
        const uint8_t *p;
        if (!reader_seek(r, at) || !(p = reader_need(r, THEME_SCREEN_BYTES))) return TH_LAYOUT_DATA;
        const uint32_t w = theme_get32(p + 4);
        PortThemeLayout m = {.transaction = transaction, .screen = theme_get32(p), .elements = w & 0xffffu, .place_count = w >> 16,
                             .crc = theme_get32(p + 8), .moves = theme_get32(p + 12) & 0xffffu};
        /* This is a second open. Check the counts again before copying into m.place. */
        if (!m.place_count || m.place_count > PORT_THEME_PLACES_MAX || !m.moves || m.moves > m.elements) return TH_LAYOUT;
        const uint32_t bytes = THEME_SCREEN_BYTES + 4u * m.place_count + THEME_MOVE_BYTES * m.moves;
        if (bytes > t->h.layt_off + 16u + t->layout.bytes - at) return TH_LAYOUT_DATA;
        at += bytes;
        reader_skip(r, THEME_SCREEN_BYTES);
        if (!reader_get(r, m.place, 4u * m.place_count)) return TH_LAYOUT_DATA;
        for (uint32_t left = m.moves, first = 1u; left; first = 0u) {
            const uint32_t n = left < most ? left : most;
            for (uint32_t i = 0; i < n; ++i) {
                if (!(p = reader_need(r, THEME_MOVE_BYTES))) return TH_LAYOUT_DATA;
                out[i].element = (uint16_t)theme_get32(p); out[i].reserved = 0u;
                for (uint32_t c = 0; c < 4u; ++c) {
                    out[i].landscape[c] = (int16_t)((uint32_t)p[4u + 2u * c] | (uint32_t)p[5u + 2u * c] << 8);
                    out[i].portrait[c] = (int16_t)((uint32_t)p[12u + 2u * c] | (uint32_t)p[13u + 2u * c] << 8);
                }
                reader_skip(r, THEME_MOVE_BYTES);
            }
            const PortThemePiece here = {(uintptr_t)out, n * (uint32_t)sizeof *out, 0u};
            const PortThemeData d = {transaction, here};
            if (first) m.first = here;
            const int32_t q = first ? tell(PORT_THEME_LAYOUT, &m, (uint32_t)sizeof m) : tell(PORT_THEME_DATA, &d, (uint32_t)sizeof d);
            if (q) { fxh_log_hex("screen ", m.screen); return q; }
            left -= n;
            if (!answer0) break;
            if (answer0 != left * (uint32_t)sizeof *out) return TH_REFUSED;
        }
    }
    return 0;
}

static int32_t picture(const ThemeFile *t, Reader *r)
{
    const ThemePart *const part[2] = {&t->png, &t->pixels};
    for (uint32_t i = 0; i < 2u; ++i) {
        if (!part[i]->bytes) continue;
        PortThemeBackground m = {.part = i ? PORT_THEME_PICTURE_PIXELS : PORT_THEME_PICTURE_PNG, .bytes = part[i]->bytes,
                                 .crc = part[i]->crc, .tab_colour = t->tab_colour};
        const int32_t q = send(r, PORT_THEME_BACKGROUND, &m, (uint32_t)sizeof m, part[i]->off, part[i]->bytes, 0);
        if (q) return q == TH_ICON_CRC ? TH_PICTURE_DATA : q;
    }
    return 0;
}

static int32_t fonts(const ThemeFile *t, Reader *r)
{
    PortThemeFonts m = {.transaction = transaction, .count = t->fonts.count};
    for (uint32_t i = 0; i < m.count; ++i) {
        const ThemeFont *f = &t->font[i];
        m.font[i] = f->off & 0x80000000u ? (PortThemeFontUse){f->slot, PORT_THEME_FONT_CAMERA + (f->off & 0xffu), 0u, 0u}
                                         : (PortThemeFontUse){f->slot, 0u, f->bytes, f->crc};
    }
    int32_t q = tell(PORT_THEME_FONTS, &m, 16u + 16u * m.count);
    const uint64_t wanted = answer0;
    for (uint32_t i = 0; !q && i < m.count; ++i) {
        if (!(wanted >> i & 1u)) continue;
        PortThemeFont f = {.entry = i};
        q = send(r, PORT_THEME_FONT, &f, (uint32_t)sizeof f, t->h.font_off + t->font[i].off, t->font[i].bytes, 1);
    }
    return q;
}

/* Asks for the change itself. An answer that got lost is looked up: the look shown carries the theme's key. */
static int32_t commit(uint32_t key, uint32_t *left)
{
    const PortThemeEnd e = {transaction};
    const FxServiceReply *a;
    const FxResult r = ask(PORT_THEME_COMMIT, &e, (uint32_t)sizeof e, &a);
    if (r == FX_OK) {
        *left |= (uint32_t)a->value[0];
        if (a->value[1]) fxh_log_num("left out, reason ", a->value[1]);
    } else if (r == FX_IO || r == FX_TIMEOUT || r == FX_INTERRUPTED) {
        PortThemeInfo now;
        transaction = 0u;
        if (theme_query(&now) || now.look != PORT_THEME_LOOK_THEME || now.key != key) return reason(r, 0u);
    } else {
        const int32_t q = reason(r, (uint32_t)a->value[1]);
        if (r != FX_BUSY) transaction = 0u;
        return q;
    }
    transaction = 0u;
    return 0;
}

/* Fonts go last: the Port may have to keep them until the camera is switched off, so nothing that can still be refused
 * comes after them. */
static int32_t parts(const ThemeFile *t, const char *path, Reader *r, uint32_t can, uint32_t *left)
{
    int32_t q = 0;
    if (t->h.count) { if (can & PORT_THEME_PART_ICONS) q = icons(t, path, r); else *left |= THEME_LEFT_ICONS; }
    if (!q && t->colours.count) { if (can & PORT_THEME_PART_COLOURS) q = colours(t, r); else *left |= PORT_THEME_LEFT_COLOURS; }
    if (!q && t->motion.count) {
        PortThemeMotion motion = t->motion;
        motion.transaction = transaction;
        q = tell(PORT_THEME_MOTION, &motion, sizeof motion);
    }
    if (!q && t->layout.count) { if (can & PORT_THEME_PART_LAYOUT) q = layout(t, r); else *left |= PORT_THEME_LEFT_LAYOUT_OTHER; }
    if (!q && t->picture.count) { if (can & PORT_THEME_PART_BACKGROUND) q = picture(t, r); else *left |= PORT_THEME_LEFT_BACKGROUND; }
    if (!q && t->fonts.count) { if (can & PORT_THEME_PART_FONTS) q = fonts(t, r); else *left |= PORT_THEME_LEFT_FONT_BAD; }
    return q;
}

int32_t theme_send(const ThemeFile *t, const char *path, const char *name, const PortThemeInfo *camera, uint32_t *left)
{
    Reader r;
    *left = 0u;
    transaction = 0u;
    piece = camera->piece_max < THEME_BUF ? camera->piece_max : THEME_BUF;
    PortThemeBegin b = {.key = theme_id(&t->h), .icons = t->h.count,
                        .data_bytes = t->icon_bytes + ((t->png.bytes + 15u) & ~15u) + ((t->pixels.bytes + 15u) & ~15u)};
    for (uint32_t i = 0; name[i] && i + 1u < sizeof b.name; ++i) b.name[i] = name[i];
    if (!reader_open(&r, path, theme_buf, THEME_BUF)) return TH_OPEN;
    int32_t q = tell(PORT_THEME_BEGIN, &b, (uint32_t)sizeof b);
    if (!q) {
        transaction = answer0;
        q = parts(t, path, &r, camera->parts, left);
        if (fxh_stopping()) q = TH_STOPPED;
        if (!q) q = theme_text_apply(t->text, t->text_count);
        if (!q) {
            q = fxh_stopping() ? TH_STOPPED : commit(b.key, left);
            if (q) theme_text_rollback();
        }
        if (transaction) {                                     /* our own reason to give up: nothing has changed yet */
            const PortThemeEnd e = {transaction};
            (void)ask(PORT_THEME_ABORT, &e, (uint32_t)sizeof e, 0);
            transaction = 0u;
        }
    }
    reader_close(&r);
    return q;
}
