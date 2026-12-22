/* The camera's subject table as text lines (see module.c for their format).
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef TABLE_H
#define TABLE_H
#include "port_subjects.h"

extern uint32_t table_used, table_samples, table_most;   /* bytes of text; looks so far; most subjects in one */
void table_begin(char *text, uint32_t room);
/* one look; the number of faces and heads found */
uint32_t table_sample(const SubjectsLook *look, const Subject *subjects, uint32_t ms);

void put(const char *s);                 /* text past the room is dropped */
void num(int64_t v, const char *after);
void hex(uint64_t v, uint32_t digits, const char *after);
#endif
