/* See table.h.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "table.h"

uint32_t table_used, table_samples, table_most;
static char *text;
static uint32_t room;

void table_begin(char *t, uint32_t bytes) { text = t; room = bytes; table_used = table_samples = table_most = 0; }
void put(const char *s) { while (*s && table_used < room) text[table_used++] = *s++; }
void num(int64_t v, const char *after)
{
    char t[24]; uint32_t n = sizeof t - 1u;
    uint64_t u = v < 0 ? 0u - (uint64_t)v : (uint64_t)v;
    t[n] = 0;
    do { t[--n] = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (v < 0) t[--n] = '-';
    put(t + n); put(after);
}
void hex(uint64_t v, uint32_t digits, const char *after)
{
    char t[17];
    if (digits > 16u) digits = 16u;
    t[digits] = 0;
    while (digits) { t[--digits] = "0123456789abcdef"[v & 15u]; v >>= 4; }
    put(t); put(after);
}

uint32_t table_sample(const SubjectsLook *l, const Subject *subjects, uint32_t ms)
{
    uint32_t faces = 0;
    put("S "); num(ms, " "); num(l->frame, " "); num(l->total, " ");
    num(l->af_request, " "); num(l->af_mode, " "); num(l->af_id, " ");
    num(l->af_ready, "\r\n");
    for (uint32_t i = 0; i < l->written; ++i) {
        const Subject *e = &subjects[i];
        put("T "); num(e->number, " "); num(e->id, " "); num(e->role, " "); num(e->kind, " "); num(e->blocked, "");
        for (uint32_t c = 0; c < SUBJECT_CLASSES; ++c) {
            if (!(e->parts >> c & 1u)) continue;
            const SubjectPart *p = &e->part[c];
            put(" "); num(c, ":"); num(p->x, ","); num(p->y, ","); num(p->w, ","); num(p->h, "/"); num(p->source, "");
            if (c == 0u || c == 2u) ++faces;
        }
        put("\r\n");
    }
    if (l->written > table_most) table_most = l->written;
    ++table_samples;
    return faces;
}
