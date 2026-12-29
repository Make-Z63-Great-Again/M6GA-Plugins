/* The wire form of "z63.menu" version 2 (rows a plugin declares by value), as the Z6III Port defines it. Kept here
 * so the plugin also builds with an SDK that has no Z6III header; other Ports answer the open with an error and
 * the host uses the standard page instead.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef FXH_MENU2_H
#define FXH_MENU2_H
#include <stdint.h>
#define MENU2_VERSION 2u
#define MENU2_OP(op) (MENU2_VERSION * 256u + (op))
#define MENU2_ID 32u
#define MENU2_TEXT 24u
#define MENU2_HELP 48u
#define MENU2_OPTION 16u
#define MENU2_TITLE_MAX 16u                  /* characters the Port accepts */
#define MENU2_OPTION_MAX 12u
enum { MENU2_REGISTER, MENU2_UPDATE, MENU2_UNREGISTER, MENU2_PLACES, MENU2_EVENT, MENU2_LIST_SET };
enum { MENU2_OWN_PAGE = 5u };
enum { MENU2_TOGGLE = 1u, MENU2_CHOICE, MENU2_ACTION, MENU2_STATUS, MENU2_SUBPAGE, MENU2_LIST = 7u };
typedef struct {
    uint32_t size, version;
    char id[MENU2_ID];
    uint32_t place, control;
    int32_t order;
    uint16_t title_zh[MENU2_TEXT], title_en[MENU2_TEXT], help_zh[MENU2_HELP], help_en[MENU2_HELP];
    uint16_t options[4][MENU2_OPTION];
    uint32_t option_count, value, visible, enabled, reserved;
} Menu2Row;
typedef struct {
    uint32_t handle, value, visible, enabled, reserved;
    uint16_t options[4][MENU2_OPTION];
} Menu2Update;
typedef struct {
    uint32_t handle, total, offset, count, selected, reserved;
    uint16_t labels[12][24];
} Menu2ListChunk;
_Static_assert(sizeof(Menu2ListChunk) == 600u, "z63.menu v2 list");
_Static_assert(sizeof(Menu2Row) == 488u, "z63.menu v2 row");
_Static_assert(sizeof(Menu2Update) == 148u, "z63.menu v2 update");
#endif
