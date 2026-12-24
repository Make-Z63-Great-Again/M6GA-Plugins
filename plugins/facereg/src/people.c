/* See people.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "people.h"

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = ~0u;
    for (uint32_t i = 0; i < n; ++i) { c ^= p[i]; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1u))); }
    return ~c;
}
static uint32_t check(const People *p) { return crc32((const uint8_t *)p->person, (uint32_t)sizeof p->person); }
void people_seal(People *p)
{
    static const char magic[4] = {'F', 'X', 'F', 'P'};
    for (uint32_t i = 0; i < 4u; ++i) p->magic[i] = magic[i];
    p->version = 1u; p->model = FACE_MODEL; p->bytes = (uint32_t)sizeof *p; p->crc = check(p);
    p->reserved[0] = p->reserved[1] = p->reserved[2] = 0u;
}
int people_valid(const People *p, uint32_t bytes)
{
    if (bytes != sizeof *p || p->magic[0] != 'F' || p->magic[1] != 'X' || p->magic[2] != 'F' || p->magic[3] != 'P' || p->version != 1u ||
        p->model != FACE_MODEL || p->bytes != sizeof *p || p->crc != check(p)) return 0;
    for (uint32_t i = 0; i < PEOPLE_MAX; ++i) if (p->person[i].prints > PRINTS_MAX) return 0;
    return 1;
}
uint32_t people_count(const People *p)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < PEOPLE_MAX; ++i) n += p->person[i].prints != 0u;
    return n;
}
int32_t person_score(const Person *p, const FacePrint *f)
{
    int32_t best = -1000;
    for (uint32_t i = 0; i < p->prints; ++i) { const int32_t s = face_score(&p->print[i], f); if (s > best) best = s; }
    return best;
}
int person_add(Person *p, const FacePrint *f)
{
    if (p->prints >= PRINTS_MAX) return 0;
    if (p->prints) {
        const int32_t s = person_score(p, f);
        if (s < FACE_OTHER) return -1;
        if (s > 970) return 0;                             /* the same picture again */
    }
    p->print[p->prints++] = *f;
    return 1;
}

Track *track_find(Track *t, int32_t id, uint64_t birth)
{
    Track *free = 0;
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        if (t[i].birth == birth && t[i].id == id) return &t[i];
        if (!t[i].birth && !free) free = &t[i];
    }
    if (free) *free = (Track){.birth = birth, .id = id};
    return free;
}
void track_add(Track *t, const People *p, const FacePrint *f)
{
    for (uint32_t i = 0; i < PEOPLE_MAX; ++i) t->score[i][t->looks % LOOKS_KEPT] = (int16_t)person_score(&p->person[i], f);
    if (++t->looks >= 2u * LOOKS_KEPT) t->looks -= LOOKS_KEPT;                /* stays "full" and keeps its place */
}
int32_t track_mean(const Track *t, uint32_t person)
{
    const uint32_t n = t->looks < LOOKS_KEPT ? t->looks : LOOKS_KEPT;
    int32_t s = 0;
    for (uint32_t i = 0; i < n; ++i) s += t->score[person][i];
    return n ? s / (int32_t)n : -1000;
}
void tracks_judge(Track *t, const People *p)
{
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        if (!t[i].birth || t[i].looks < LOOKS_NEEDED) continue;
        uint32_t who = 0, best = 0;
        for (uint32_t k = 1; k < PEOPLE_MAX; ++k) if (track_mean(&t[i], k) > track_mean(&t[i], best)) best = k;
        const int32_t s = track_mean(&t[i], best);
        const int known = t[i].who == best + 1u;           /* somebody known may have a few bad looks */
        if (p->person[best].prints && s >= (known ? (FACE_SAME + FACE_OTHER) / 2 : FACE_SAME)) {
            const int32_t ahead = known ? 0 : FACE_AHEAD;
            who = best + 1u;
            for (uint32_t k = 0; k < PEOPLE_MAX; ++k) if (k != best && s - track_mean(&t[i], k) < ahead) who = 0u;
            for (uint32_t j = 0; j < TRACKS_MAX; ++j)
                if (j != i && t[j].birth && t[j].looks && (s - track_mean(&t[j], best) < ahead || (t[j].who == best + 1u && !known))) who = 0u;
        }
        t[i].who = who;
    }
}
uint32_t track_state(const Track *t, const People *p)
{
    if (t->who) return TRACK_KNOWN;
    if (t->looks < LOOKS_NEEDED) return TRACK_NEW;
    for (uint32_t k = 0; k < PEOPLE_MAX; ++k) if (p->person[k].prints && track_mean(t, k) >= FACE_OTHER) return TRACK_UNSURE;
    return TRACK_NOBODY;
}
