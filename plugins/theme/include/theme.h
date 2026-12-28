/* The theme loader's own parts: theme_file.c reads and checks a theme file (.Z6T, made by pc/z6theme.py),
 * theme_send.c hands its contents to the Port's "camera.ui.theme" service, zh_font_policy.c / zh_font_send.c
 * validate and publish FONTS/ZH_CN.HIF via "camera.assets.font", module.c holds menu and settings.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef THEME_H
#define THEME_H
#include <stdint.h>
#include "fxhost.h"
#include "port_ui_theme.h"
#include "theme_text.h"
#include "port_assets_font.h"
#include "zh_font_policy.h"

/* Results of reading and applying: 0 or one of these. The numbers up to -68 are those of the native version, so its
 * notes on THEME.LOG still hold. */
enum {
    TH_FIRMWARE = -1, TH_CODE = -2, TH_TABLES = -3, TH_OTHER = -4, TH_ROOM = -22,
    TH_OPEN = -30, TH_READ = -31, TH_NOT_THEME = -32, TH_OTHER_FIRMWARE = -33, TH_HEADER = -34,
    TH_DIR_READ = -35, TH_DATA_READ = -36, TH_DIR_CRC = -37, TH_DATA_CRC = -38, TH_SECTION = -39, TH_MEMORY = -40,
    TH_ICON_ENTRY = -50, TH_ICON_PNG = -51, TH_ICON_SIZE = -52, TH_ICON_TYPE = -53, TH_ICON_KIND = -54, TH_ICON_CRC = -55,
    TH_COLOUR_CRC = -56, TH_COLOUR = -57, TH_FONT_CRC = -58, TH_FONT = -59,
    TH_LAYOUT_DATA = -61, TH_LAYOUT = -62, TH_SCREEN = -63,
    TH_PICTURE_DATA = -65, TH_PICTURE = -66, TH_PICTURE_PNG = -67, TH_PICTURE_OLD = -68,
    TH_REFUSED = -80,                                     /* the service refused for a reason of its own (in the log) */
    TH_NO_SERVICE = -90, TH_STOPPED = -91
};

typedef struct {                                          /* the start of a theme file */
    uint32_t magic, version, bytes, count, table_crc, icons, data_off, data_bytes, data_crc, dir_crc, flags, bkgd_off;
    char name[40], author[24];
    uint32_t colr_off, font_off, layt_off, tail_crc;
} ThemeHeader;
_Static_assert(sizeof(ThemeHeader) == 128u, "theme file header");
typedef struct { uint32_t magic, count, crc, bytes; } ThemeSection;
typedef struct { uint16_t icon, mask; uint32_t off, bytes, crc; } ThemeIcon;
typedef struct { uint32_t slot, off, bytes, crc; } ThemeFont;
typedef struct { uint32_t off, bytes, crc; } ThemePart;   /* off: from the start of the file */

#define THEME_FONTS_MAX PORT_THEME_FONTS_MAX
#define THEME_ZH_FONT_SLOT PORT_FONT_SLOT_ZH_CN
#define THEME_SCREENS_MAX 64u                             /* limits of the file format */
#define THEME_PLACES_MAX 256u
#define THEME_FONT_BYTES_MAX (4u << 20)
#define THEME_ICON_BYTES 16u                              /* one entry of the icon directory */
#define THEME_SCREEN_BYTES 24u                            /* a screen of the layout section, before its places */
#define THEME_MOVE_BYTES 36u

typedef struct {                                          /* a file that theme_check() accepted */
    ThemeHeader h;
    ThemeSection colours, fonts, layout, picture;
    uint32_t text_count;
    ThemeText text[THEME_TEXT_MAX];
    PortThemeMotion motion;
    ThemeFont font[THEME_FONTS_MAX];
    ThemePart png, pixels;                                /* the menu picture; png.bytes 0: none */
    uint32_t tab_colour, icon_bytes;                      /* icon_bytes: all icons, each rounded up to 16 */
} ThemeFile;

/* A file read forwards through a buffer. need() gives the next n bytes in one piece (n <= cap), 0 when the file ends
 * or cannot be read; they stay until the next need() or seek. */
typedef struct { int fd; uint32_t pos, at, have, cap; uint8_t *buf; } Reader;
int reader_open(Reader *r, const char *path, uint8_t *buf, uint32_t cap);
void reader_close(Reader *r);
int reader_seek(Reader *r, uint32_t offset);
const uint8_t *reader_need(Reader *r, uint32_t n);
void reader_skip(Reader *r, uint32_t n);
/* `n` bytes into `to`, any size */
int reader_get(Reader *r, void *to, uint32_t n);

#define THEME_BUF 16384u
#define THEME_BUF2 2048u
extern uint8_t theme_buf[THEME_BUF], theme_buf2[THEME_BUF2];

uint32_t theme_get32(const uint8_t *p);
int theme_png(const uint8_t *p);                          /* the first 33 bytes of a PNG that is not interlaced: 0, else a reason */

/* camera: what QUERY said, 0 when there is no service (then only what the file itself shows is checked) */
int32_t theme_header(const char *path, ThemeHeader *h, const PortThemeInfo *camera);
uint32_t theme_id(const ThemeHeader *h);                  /* what THEME.CFG keeps; never 0 */
int32_t theme_check(ThemeFile *t, const char *path, const PortThemeInfo *camera);

/* the service; these ask for it again when it was not there */
int32_t theme_query(PortThemeInfo *info);
int32_t theme_send(const ThemeFile *t, const char *path, const char *name, const PortThemeInfo *camera, uint32_t *left);
int32_t theme_revert(void);
#define THEME_LEFT_ICONS 0x100u                           /* with the PORT_THEME_LEFT_... bits: the camera cannot change icons */
#endif
