/* The camera's subject table as text lines (see module.c for their format).
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef TABLE_H
#define TABLE_H
#include <stdint.h>
#define SUBJECTS    26u
#define CLASSES     14u
#define PARTS_MAX   26u                  /* 0x4ac0 / 0x2e0 */
#define SUBJECT(i)  (0x50u * (i))
#define COUNT_AT    0x840u
#define PART(c, i)  (0x848u + 0x4ac8u * (c) + 0x2e0u * (i))
#define TABLE_BYTES PART(CLASSES, 0)
#define ENTRY       0x1a0u               /* one frame in the image ring */

extern uint32_t table_used, table_samples, table_most;   /* bytes of text; looks so far; most subjects in one */
void table_begin(char *text, uint32_t room);
/* one look; the number of faces and heads found */
uint32_t table_sample(uint64_t table, uint64_t ring, uint64_t af_request, uint64_t af_ready, uint32_t ms);

void put(const char *s);                 /* text past the room is dropped */
void num(int64_t v, const char *after);
void hex(uint64_t v, uint32_t digits, const char *after);
static inline uint32_t r32(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
static inline uint64_t r64(uint64_t a) { return *(volatile const uint64_t *)(uintptr_t)a; }
static inline uint32_t r8(uint64_t a) { return *(volatile const uint8_t *)(uintptr_t)a; }
static inline int32_t rs16(uint64_t a) { return *(volatile const int16_t *)(uintptr_t)a; }
#endif
