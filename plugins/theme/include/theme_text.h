/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef THEME_TEXT_H
#define THEME_TEXT_H
#include <stdint.h>

#define THEME_TEXT_MAX 8u
typedef struct {
    uint32_t group, page, row;
    uint16_t zh[24], en[24], help_zh[32], help_en[32];
} ThemeText;
_Static_assert(sizeof(ThemeText) == 236u, "theme text record");

/* Validate while reading. After sending all parts, apply even an empty list before
 * camera.ui.theme COMMIT. Abort the theme if apply fails. Only roll back a successful
 * apply if COMMIT fails or is cancelled. Reset on disable/STOP. */
int32_t theme_text_validate(const ThemeText *rows, uint32_t count);
int32_t theme_text_apply(const ThemeText *rows, uint32_t count);
void theme_text_rollback(void);
void theme_text_reset(void);
#endif
