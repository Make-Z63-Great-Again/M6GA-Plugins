/* Folder listing through "card.files" (implemented in the portable fxhost.c).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef FXDIR_H
#define FXDIR_H
#include <stdint.h>
#define FXD_NAME_MAX 64u
#define FXD_ALL 0u
#define FXD_FILES 1u
#define FXD_FOLDERS 2u
int fxd_supported(void);
/* Names (plain ASCII; others skipped) in `dir` ("A:\\FENESTRA\\SOUNDS"), at most `cap`; sizes may be 0.
   The count, or -1 when the card service cannot list folders. */
/* When set, only names it returns 1 for are listed and counted against `cap`. */
extern int (*fxd_keep)(const char *name);
int32_t fxd_list(const char *dir, uint32_t want, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap);
/* The same, leaving out the first `skip` names: a folder of any size is read `cap` names at a time
   (skip = 0, then += the count, until a count below `cap`). The folder must not change in between. */
int32_t fxd_list_from(const char *dir, uint32_t want, uint32_t skip, char (*names)[FXD_NAME_MAX], uint64_t *sizes,
                      uint32_t cap);
#endif
