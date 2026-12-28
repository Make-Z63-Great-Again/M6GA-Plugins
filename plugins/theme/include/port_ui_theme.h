/* "camera.ui.theme" version 1: replacing parts of the camera's own user interface. A service a Port offers to
 * portable modules. QUERY reports the available parts.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The plugin decides what the interface shall look like and hands over finished replacements. The Port owns every
 * firmware table, variable, hook and code page, compares each replacement with the camera's original, and puts the
 * originals back. No address of the firmware crosses this interface: icons, colours and fonts have numbers, screens
 * and their places have names (32-bit numbers from the theme file) that only the Port can resolve.
 *
 * One change is one transaction:
 *     BEGIN, then any of COLOURS, FONTS, and for each larger item ICON / LAYOUT / BACKGROUND / FONT followed by its
 *     bytes with DATA, then COMMIT or ABORT.
 * A transaction describes the whole look: what it does not mention is the camera's own after COMMIT, whatever an
 * earlier theme had there. Until COMMIT the camera's interface stays as it is. If COMMIT fails it still is.
 *
 * Memory
 *   A larger item is sent in pieces from a buffer of the module (PortThemePiece: address, bytes). The address must lie
 *   in the module's own image; the Port checks that, copies the piece during the call and keeps no reference, so the
 *   module may reuse the buffer as soon as the reply is there. Pieces of an item come in order, without gaps, at most
 *   PortThemeInfo.piece_max bytes each, and the next item starts only when the last one is complete.
 *   Everything after that copy belongs to the Port, in memory of its own that does not count as module memory: it
 *   allocates at BEGIN (from PortThemeBegin.data_bytes) and at FONT and LAYOUT, and frees it after ABORT, after a
 *   refusal, or once a later look has replaced it and the camera no longer draws from it. Fonts and changed screens
 *   may have to stay until the camera is switched off; the Port reuses them when the same ones come again.
 *
 * Results
 *   FX_OK          done. In a reply to ICON, LAYOUT, BACKGROUND and FONT, value[0] is the number of bytes the Port
 *                  still wants for the item: the rest of it, or 0 when it needs none (it has them already, or the
 *                  item will be left out). Send DATA only while it is not 0. DATA answers in the same way.
 *   FX_BUSY        nothing was done; send the same request again a little later (the camera is drawing, or another
 *                  module has a transaction open). Never the answer to QUERY and ABORT.
 *   FX_ARGUMENT    a message with a wrong size, number, order, or a reserved field that is not 0.
 *   FX_BOUNDS      a piece outside the module's own memory.
 *   FX_STALE       this transaction does not exist (any more).
 *   FX_STATE       COMMIT while an item is not complete, or the camera's interface is not as expected: value[1].
 *   FX_BUDGET      not enough memory: value[1].
 *   FX_INTEGRITY   the replacement does not fit the camera's original, or its checksum is wrong: value[1].
 *   FX_CAPABILITY  not on this camera or firmware: value[1].
 *   With an error value[1] is one of PORT_THEME_WHY_... . Every error except FX_BUSY ends the transaction: the Port
 *   has dropped all of it and changed nothing.
 *
 * End of the module
 *   When the owner stops, faults or is unloaded, the Port drops an open transaction and does what REVERT does,
 *   without being asked. An open transaction without a request for 30 seconds may be dropped (then FX_STALE).
 */
#ifndef PORT_UI_THEME_H
#define PORT_UI_THEME_H
#include <stdint.h>

#define PORT_THEME_SERVICE "camera.ui.theme"
#define PORT_THEME_VERSION 1u

enum {
    PORT_THEME_QUERY = 1u,      /* no data            -> PortThemeInfo in the reply's data */
    PORT_THEME_BEGIN,           /* PortThemeBegin     -> value[0]: the transaction. An older one of this owner is dropped */
    PORT_THEME_COLOURS,         /* PortThemeColours   may be sent several times; the last value of a number counts */
    PORT_THEME_FONTS,           /* PortThemeFonts     once at most: which fonts the look uses */
    PORT_THEME_ICON,            /* PortThemeIcon      one icon; the last one sent for a number counts */
    PORT_THEME_LAYOUT,          /* PortThemeLayout    one screen; its data is an array of PortThemeMove */
    PORT_THEME_BACKGROUND,      /* PortThemeBackground  one part of the picture behind the menus */
    PORT_THEME_FONT,            /* PortThemeFont      the data of one entry of PORT_THEME_FONTS */
    PORT_THEME_DATA,            /* PortThemeData      the next bytes of the item begun last */
    PORT_THEME_COMMIT,          /* PortThemeEnd       -> value[0]: PORT_THEME_LEFT_... bits, value[1]: a reason */
    PORT_THEME_ABORT,           /* PortThemeEnd       forget the transaction; FX_STALE when it is gone already */
    PORT_THEME_REVERT           /* no data            the camera's own look; an open transaction of this owner is dropped */
};

/* value[1] of an error */
enum {
    PORT_THEME_WHY_NONE,
    PORT_THEME_WHY_FIRMWARE,    /* not the firmware this Port knows */
    PORT_THEME_WHY_CODE,        /* another tool changed the drawing code */
    PORT_THEME_WHY_TABLES,      /* the camera's own icon, colour or font tables are not the expected ones */
    PORT_THEME_WHY_OTHER,       /* the camera's interface tables were replaced by another tool, or are not set up yet */
    PORT_THEME_WHY_ROOM,        /* the place for the Port's handlers is in use */
    PORT_THEME_WHY_MEMORY,
    PORT_THEME_WHY_ICON,        /* an icon of another size or kind than the camera's */
    PORT_THEME_WHY_LAYOUT,      /* no such place of this screen, or no such element */
    PORT_THEME_WHY_SCREEN,      /* no such screen, or it is not the one the change was made for */
    PORT_THEME_WHY_PICTURE,     /* a menu picture of another size or kind */
    PORT_THEME_WHY_CHECKSUM     /* the bytes that arrived are not the ones announced */
};

/* value[0] of COMMIT: parts that were left out while the rest was applied */
enum {
    PORT_THEME_LEFT_FONTS_FULL = 1u,        /* the camera cannot take more fonts before it is switched off */
    PORT_THEME_LEFT_COLOURS = 2u,           /* another tool changed the palette */
    PORT_THEME_LEFT_FONT_BAD = 4u,          /* a font could not be used */
    PORT_THEME_LEFT_LAYOUT_OTHER = 8u,      /* another tool changed a screen */
    PORT_THEME_LEFT_LAYOUT_FULL = 16u,      /* no more changed screens before the camera is switched off */
    PORT_THEME_LEFT_BACKGROUND = 32u        /* the menu picture's handlers could not be used; value[1] says why */
};

enum { PORT_THEME_LOOK_STOCK, PORT_THEME_LOOK_THEME, PORT_THEME_LOOK_OTHER };
enum {                                       /* PortThemeInfo.parts */
    PORT_THEME_PART_ICONS = 1u, PORT_THEME_PART_COLOURS = 2u, PORT_THEME_PART_FONTS = 4u,
    PORT_THEME_PART_LAYOUT = 8u, PORT_THEME_PART_BACKGROUND = 16u
};

/* What this camera has, and what is shown now. Works at any time, also when nothing can be changed. */
typedef struct {
    uint32_t abi, bytes;                    /* 1, sizeof(PortThemeInfo) */
    uint32_t look;                          /* PORT_THEME_LOOK_... */
    uint32_t key;                           /* PortThemeBegin.key of the look shown; 0: the camera's own */
    uint32_t why;                           /* PORT_THEME_WHY_... when a BEGIN would be refused now, else 0 */
    uint32_t parts;                         /* what can be replaced; a request for another part is FX_CAPABILITY */
    uint32_t icons, icon_table_crc;         /* number of icons; CRC-32 of the camera's own icon table: a theme file
                                               names the one it was made for */
    uint32_t colours, gradient_colours, fonts;
    uint32_t screens_max, places_max;       /* per transaction */
    uint32_t picture_width, picture_height; /* the menu picture */
    uint32_t piece_max;                     /* most bytes of one piece, at least 4096 */
    uint32_t reserved[4];
    char name[40];                          /* PortThemeBegin.name of the look shown */
} PortThemeInfo;

typedef struct {
    uint32_t key;                           /* identifies the look for QUERY, not 0 */
    uint32_t icons;                         /* icons that will follow, for the Port's own planning */
    uint32_t data_bytes;                    /* upper limit for all icon and background bytes, each item rounded up to 16 */
    uint32_t reserved;
    char name[40];                          /* for QUERY: ASCII, 0-terminated, the rest 0 */
} PortThemeBegin;

#define PORT_THEME_GRADIENT 0x10000u
#define PORT_THEME_COLOURS_MAX 94u
typedef struct { uint32_t number, rgba; } PortThemeColour;  /* palette number, or PORT_THEME_GRADIENT + 4 * gradient +
                                                               0..3; 0xRRGGBBAA */
typedef struct {                            /* send 16 + 8 * count bytes */
    uint64_t transaction;
    uint32_t count, reserved;
    PortThemeColour colour[PORT_THEME_COLOURS_MAX];
} PortThemeColours;

typedef struct {                            /* bytes of an item in the module's memory; bytes 0: none yet */
    uint64_t address;
    uint32_t bytes, reserved;
} PortThemePiece;

/* An icon is a complete PNG file of `bytes` bytes. The first piece must hold at least its first 33 bytes: the Port
 * compares width, height, bit depth and colour type with the camera's icon, `mask` with the way the camera draws it
 * (1: a grey shape that gets its colour when drawn), and refuses interlaced files. The firmware decodes the PNG. */
typedef struct {
    uint64_t transaction;
    PortThemePiece first;
    uint32_t icon, mask, bytes, crc;        /* CRC-32 (zlib's) of the whole PNG */
} PortThemeIcon;

/* The fonts are announced together, because the firmware can only open a limited number before the camera is switched
 * off and either all of them fit or all are left out. value[0] of the reply: bit n is set when the Port wants the data
 * of entry n (PORT_THEME_FONT); it does not for a font of the camera, one it still has, or when they are left out.
 * Entries with the same bytes and crc are one font. When its data has arrived for one of them, the Port answers
 * PORT_THEME_FONT for the next with 0 bytes wanted. */
#define PORT_THEME_FONTS_MAX 24u
#define PORT_THEME_FONT_CAMERA 0x80000000u
typedef struct {
    uint32_t slot;                          /* the font to replace, each at most once */
    uint32_t source;                        /* PORT_THEME_FONT_CAMERA + n: the camera's own font n; 0: a font file */
    uint32_t bytes, crc;                    /* of the font file, else 0 */
} PortThemeFontUse;
typedef struct {                            /* send 16 + 16 * count bytes */
    uint64_t transaction;
    uint32_t count, reserved;
    PortThemeFontUse font[PORT_THEME_FONTS_MAX];
} PortThemeFonts;
/* A font file in the camera's own format. One that is not, or whose checksum is wrong, is left out
 * (PORT_THEME_LEFT_FONT_BAD); the transaction goes on. */
typedef struct {
    uint64_t transaction;
    PortThemePiece first;
    uint32_t entry, reserved;               /* index in PortThemeFonts.font */
} PortThemeFont;

/* A screen is built from a list of elements, reached from one or more places in the firmware. The Port accepts only
 * screens and places it knows, with this number of elements and this checksum of the camera's own list. It changes
 * the two rectangles of the elements named and nothing else. The change shows when the screen is built next. */
#define PORT_THEME_PLACES_MAX 32u
typedef struct {
    uint64_t transaction;
    PortThemePiece first;                   /* `moves` times PortThemeMove */
    uint32_t screen, elements, crc, moves;  /* each screen at most once in a transaction; 1 <= moves <= elements */
    uint32_t place_count, reserved;
    uint32_t place[PORT_THEME_PLACES_MAX];  /* unused ones 0 */
} PortThemeLayout;
typedef struct {
    uint16_t element, reserved;
    int16_t landscape[4], portrait[4];      /* left, top, right, bottom; -1024..2047 */
} PortThemeMove;

/* The picture behind the menus, as big as PortThemeInfo says. The pixels are needed, the PNG may be left out (the Port
 * then draws the whole picture from the pixels too). Both must show the same picture. */
enum { PORT_THEME_PICTURE_PIXELS = 1u,      /* rows top-down, 3 bytes red, green, blue a pixel, no padding */
       PORT_THEME_PICTURE_PNG };            /* the whole picture, 8-bit RGBA, not interlaced; first piece >= 33 bytes */
typedef struct {
    uint64_t transaction;
    PortThemePiece first;
    uint32_t part, bytes, crc;
    uint32_t tab_colour;                    /* palette number for the background of the menu's tab tiles, 0: unchanged;
                                               the same in both parts */
} PortThemeBackground;

typedef struct {
    uint64_t transaction;
    PortThemePiece piece;                   /* bytes not 0, and not more than the Port still wants */
} PortThemeData;

typedef struct { uint64_t transaction; } PortThemeEnd;

_Static_assert(sizeof(PortThemeInfo) == 120u, "camera.ui.theme info");
_Static_assert(sizeof(PortThemeBegin) == 56u, "camera.ui.theme begin");
_Static_assert(sizeof(PortThemeColours) == 768u, "camera.ui.theme colours");
_Static_assert(sizeof(PortThemePiece) == 16u, "camera.ui.theme piece");
_Static_assert(sizeof(PortThemeIcon) == 40u, "camera.ui.theme icon");
_Static_assert(sizeof(PortThemeFonts) == 400u, "camera.ui.theme fonts");
_Static_assert(sizeof(PortThemeFont) == 32u, "camera.ui.theme font");
_Static_assert(sizeof(PortThemeLayout) == 176u, "camera.ui.theme layout");
_Static_assert(sizeof(PortThemeMove) == 20u, "camera.ui.theme move");
_Static_assert(sizeof(PortThemeBackground) == 40u, "camera.ui.theme background");
_Static_assert(sizeof(PortThemeData) == 24u, "camera.ui.theme data");
_Static_assert(sizeof(PortThemeEnd) == 8u, "camera.ui.theme end");

/* Optional v1 extension. Send once after COLOURS, always 144 bytes. Each of 1..8 distinct
 * ordinary slots must already be set in this transaction. COMMIT starts at from (0xRRGGBBAA)
 * and reaches the final COLOURS value in duration ms (16..3000). Pulse reverses each leg.
 * Flags 0 means linear, once. All other bits and reserved must be zero. */
enum { PORT_THEME_MOTION = 13u, PORT_THEME_PART_MOTION = 32u };
enum { PORT_THEME_MOTION_SMOOTH = 1u, PORT_THEME_MOTION_PULSE = 2u };
#define PORT_THEME_MOTION_MAX 8u
typedef struct { uint32_t slot, from, duration, flags; } PortThemeMotionItem;
typedef struct {
    uint64_t transaction;
    uint32_t count, reserved;
    PortThemeMotionItem item[PORT_THEME_MOTION_MAX];
} PortThemeMotion;
_Static_assert(sizeof(PortThemeMotionItem) == 16u, "camera.ui.theme motion item");
_Static_assert(sizeof(PortThemeMotion) == 144u, "camera.ui.theme motion");
#endif
