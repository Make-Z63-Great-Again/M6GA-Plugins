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

uint16_t facereg_cfg_crc16(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xffffu;
    for (uint32_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int k = 0; k < 8; ++k)
            crc = (crc & 0x8000u) ? (uint16_t)(((uint32_t)crc << 1) ^ 0x1021u) : (uint16_t)((uint32_t)crc << 1);
    }
    return crc;
}
static char hex_digit(uint32_t v) { v &= 0xfu; return (char)(v < 10u ? '0' + v : 'A' + (v - 10u)); }
static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
uint32_t facereg_cfg_encode(const FaceregConfig *cfg, char out[FACEREG_CFG_BYTES])
{
    if (!cfg || !out) return 0u;
    const uint32_t prio = cfg->priority ? 1u : 0u;
    const uint32_t who = cfg->who <= PEOPLE_MAX ? cfg->who : 0u;
    const uint32_t samples = cfg->samples <= 99u ? cfg->samples : 99u;
    const uint32_t dbg = cfg->debug_mode & 3u;
    out[0] = (char)('0' + prio);
    out[1] = (char)('0' + who);
    out[2] = (char)('0' + samples / 10u);
    out[3] = (char)('0' + samples % 10u);
    out[4] = (char)('0' + dbg);
    out[5] = 'C';
    const uint16_t crc = facereg_cfg_crc16((const uint8_t *)out, 6u);
    out[6] = hex_digit(crc >> 12);
    out[7] = hex_digit(crc >> 8);
    out[8] = hex_digit(crc >> 4);
    out[9] = hex_digit(crc);
    out[10] = '\r';
    out[11] = '\n';
    return FACEREG_CFG_BYTES;
}
int facereg_cfg_decode(const char *data, uint32_t len, uint32_t samples_max, FaceregConfig *out)
{
    if (!data || !out || len < FACEREG_CFG_LEGACY_MIN) return 0;
    if (data[0] != '0' && data[0] != '1') return 0;
    if (data[1] < '0' || data[1] > (char)('0' + PEOPLE_MAX)) return 0;
    if (data[2] < '0' || data[2] > '9' || data[3] < '0' || data[3] > '9') return 0;
    const uint32_t samples = (uint32_t)(data[2] - '0') * 10u + (uint32_t)(data[3] - '0');
    if (samples > samples_max) return 0;

    if (len >= 10u && data[5] == 'C') {
        if (len > FACEREG_CFG_BYTES) return 0;
        if (len == 11u && data[10] != '\n' && data[10] != '\r') return 0;
        if (len == 12u && !(data[10] == '\r' && data[11] == '\n')) return 0;
        if (data[4] < '0' || data[4] > '3') return 0;
        int d0 = hex_value(data[6]), d1 = hex_value(data[7]), d2 = hex_value(data[8]), d3 = hex_value(data[9]);
        if (d0 < 0 || d1 < 0 || d2 < 0 || d3 < 0) return 0;
        const uint16_t got = (uint16_t)((d0 << 12) | (d1 << 8) | (d2 << 4) | d3);
        const uint16_t want = facereg_cfg_crc16((const uint8_t *)data, 6u);
        if (got != want) return 0;
        out->priority = (uint32_t)(data[0] - '0');
        out->who = (uint32_t)(data[1] - '0');
        out->samples = samples;
        out->debug_mode = (uint32_t)(data[4] - '0');
        out->is_legacy = 0u;
        return 1;
    }

    /* Backward compatibility: legacy 4-byte ASCII record (optional \r, \n, or \r\n). */
    if (len == 4u ||
        (len == 5u && (data[4] == '\n' || data[4] == '\r')) ||
        (len == 6u && data[4] == '\r' && data[5] == '\n')) {
        out->priority = (uint32_t)(data[0] - '0');
        out->who = (uint32_t)(data[1] - '0');
        out->samples = samples;
        out->debug_mode = FACEREG_DBG_OFF;
        out->is_legacy = 1u;
        return 1;
    }
    return 0;
}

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
uint32_t track_clear_reused(Track *t, int32_t id, uint64_t birth)
{
    uint32_t cleared = 0u;
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        if (t[i].birth && t[i].id == id && t[i].birth != birth) {
            t[i] = (Track){0};
            ++cleared;
        }
    }
    return cleared;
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
    int any_seen = 0;
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) if (t[i].birth && t[i].seen) { any_seen = 1; break; }

    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        if (!t[i].birth || t[i].looks < LOOKS_NEEDED) continue;
        if (any_seen && !t[i].seen) continue;              /* keep occluded track verdict until it returns or expires */
        uint32_t who = 0, best = 0;
        for (uint32_t k = 1; k < PEOPLE_MAX; ++k) if (track_mean(&t[i], k) > track_mean(&t[i], best)) best = k;
        const int32_t s = track_mean(&t[i], best);
        const uint32_t prev = t[i].who;
        const int prev_valid = prev && prev <= PEOPLE_MAX && p->person[prev - 1u].prints != 0u;
        const int32_t prev_score = prev_valid ? track_mean(&t[i], prev - 1u) : -1000;
        const int same_as_prev = prev_valid && prev == best + 1u;

        /* Hysteresis: an already-known identity stays locked down to HOLD_SCORE_MIN; switching requires FACE_SAME + SWITCH_MARGIN. */
        if (same_as_prev && s >= HOLD_SCORE_MIN) {
            who = prev;
        } else if (p->person[best].prints && s >= FACE_SAME) {
            const int32_t ahead = prev_valid ? SWITCH_MARGIN : FACE_AHEAD;
            who = best + 1u;
            for (uint32_t k = 0; k < PEOPLE_MAX; ++k)
                if (k != best && s - track_mean(&t[i], k) < ahead) who = 0u;
            for (uint32_t j = 0; j < TRACKS_MAX; ++j) {
                if (j == i || !t[j].birth || !t[j].looks) continue;
                if (any_seen && !t[j].seen) continue;      /* occluded ghost must not block newly-seen reconnect */
                if (s - track_mean(&t[j], best) < (same_as_prev ? 0 : FACE_AHEAD) || (t[j].who == best + 1u && !same_as_prev))
                    who = 0u;
            }
            if (!who && prev_valid && prev_score >= HOLD_SCORE_MIN)
                who = prev;
        } else if (prev_valid && prev_score >= HOLD_SCORE_MIN) {
            who = prev;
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

void target_lock_reset(TargetLock *lock)
{
    if (lock) *lock = (TargetLock){0};
}

static void lock_set(TargetLock *lock, const Track *t, uint32_t now)
{
    lock->lock_birth = t->birth;
    lock->lock_id = t->id;
    lock->lock_who = t->who;
    lock->lock_seen_ms = now;
    lock->lock_score = t->who ? track_mean(t, t->who - 1u) : -1000;
    lock->lock_occluded = 0u;
    lock->id_reused = 0u;
    lock->cand_birth = 0u;
    lock->cand_id = -1;
    lock->cand_streak = 0u;
}

const Track *target_lock_update(TargetLock *lock, const Track *tracks, const People *p, uint32_t who_filter, uint32_t now)
{
    if (!lock || !tracks || !p) return 0;
    lock->id_reused = 0u;

    /* 1. Inspect current locked target if any. */
    const Track *cur = 0;
    if (lock->lock_birth) {
        if (who_filter && lock->lock_who != who_filter) {
            target_lock_reset(lock);
        } else {
            int reused = 0;
            for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
                const Track *t = &tracks[i];
                if (!t->birth) continue;
                if (t->birth == lock->lock_birth && t->id == lock->lock_id) cur = t;
                else if (t->seen && t->id == lock->lock_id && t->birth != lock->lock_birth) reused = 1;
            }
            if (cur && cur->seen) {
                const uint32_t p_idx = lock->lock_who ? lock->lock_who - 1u : 0u;
                if (cur->who && (!who_filter || cur->who == who_filter)) {
                    lock->lock_who = cur->who;
                    lock->lock_seen_ms = now;
                    lock->lock_score = track_mean(cur, cur->who - 1u);
                    lock->lock_occluded = 0u;
                } else if (lock->lock_who && cur->looks >= LOOKS_NEEDED &&
                           track_mean(cur, p_idx) >= HOLD_SCORE_MIN &&
                           (!who_filter || lock->lock_who == who_filter)) {
                    lock->lock_seen_ms = now;
                    lock->lock_score = track_mean(cur, p_idx);
                    lock->lock_occluded = 0u;
                } else if (cur->looks < LOOKS_NEEDED && now - lock->lock_seen_ms <= RECONNECT_MS) {
                    lock->lock_occluded = 1u;
                    cur = 0;
                } else {
                    target_lock_reset(lock);
                    cur = 0;
                }
            } else if (reused) {
                /* Same id reassigned to a different birth: definitely NOT brief occlusion. */
                target_lock_reset(lock);
                lock->id_reused = 1u;
                cur = 0;
            } else if (now - lock->lock_seen_ms <= RECONNECT_MS) {
                /* Temporarily lost / turned away: keep identity for fast birth reconnect. */
                lock->lock_occluded = 1u;
                cur = 0;
            } else {
                target_lock_reset(lock);
                cur = 0;
            }
        }
    }

    /* 2. Find best currently seen candidate matching filter. */
    const Track *best = 0;
    int32_t best_score = -1001;
    const Track *reconnect = 0;
    int32_t reconnect_score = -1001;
    for (uint32_t i = 0; i < TRACKS_MAX; ++i) {
        const Track *t = &tracks[i];
        if (!t->seen || !t->birth || !t->who || (who_filter && t->who != who_filter)) continue;
        const int32_t sc = track_mean(t, t->who - 1u);
        if (sc > best_score) { best_score = sc; best = t; }
        if (lock->lock_birth && lock->lock_occluded && t->who == lock->lock_who && sc > reconnect_score) {
            reconnect_score = sc;
            reconnect = t;
        }
    }

    /* 3. No active lock: acquire best seen immediately. */
    if (!lock->lock_birth) {
        if (best) lock_set(lock, best, now);
        return best;
    }

    /* 4. Occluded lock: fast birth reconnect if the same verified person reappears. */
    if (lock->lock_occluded) {
        if (reconnect) {
            lock_set(lock, reconnect, now);
            return reconnect;
        }
        /* Otherwise require a different person to win SWITCH_STREAK_NEEDED consecutive frames at FACE_SAME+. */
        if (best && best_score >= FACE_SAME) {
            if (lock->cand_birth == best->birth && lock->cand_id == best->id) ++lock->cand_streak;
            else { lock->cand_birth = best->birth; lock->cand_id = best->id; lock->cand_streak = 1u; }
            if (lock->cand_streak >= SWITCH_STREAK_NEEDED) {
                lock_set(lock, best, now);
                return best;
            }
        } else {
            lock->cand_birth = 0u; lock->cand_id = -1; lock->cand_streak = 0u;
        }
        return 0;
    }

    /* 5. Live lock: apply multi-frame confidence hysteresis before switching to another track. */
    if (cur && (!best || (best->birth == cur->birth && best->id == cur->id))) {
        lock->cand_birth = 0u; lock->cand_id = -1; lock->cand_streak = 0u;
        return cur;
    }
    if (cur && best && best_score >= FACE_SAME && best_score >= lock->lock_score + SWITCH_MARGIN) {
        if (lock->cand_birth == best->birth && lock->cand_id == best->id) ++lock->cand_streak;
        else { lock->cand_birth = best->birth; lock->cand_id = best->id; lock->cand_streak = 1u; }
        if (lock->cand_streak >= SWITCH_STREAK_NEEDED) {
            lock_set(lock, best, now);
            return best;
        }
        return cur;
    }
    lock->cand_birth = 0u; lock->cand_id = -1; lock->cand_streak = 0u;
    return cur;
}

static uint32_t add_clamped_rect(FaceregRect *out, uint32_t count, int32_t x, int32_t y, int32_t w, int32_t h,
                                 int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y)
{
    if (count >= FACEREG_CORNER_RECTS) return count;
    int32_t x0 = x < min_x ? min_x : x;
    int32_t y0 = y < min_y ? min_y : y;
    int32_t x1 = x + w > max_x ? max_x : x + w;
    int32_t y1 = y + h > max_y ? max_y : y + h;
    if (x1 <= x0 || y1 <= y0) return count;
    out[count].x = (uint16_t)x0;
    out[count].y = (uint16_t)y0;
    out[count].w = (uint16_t)(x1 - x0);
    out[count].h = (uint16_t)(y1 - y0);
    return count + 1u;
}

uint32_t facereg_corner_brackets(int32_t cx, int32_t cy, int32_t bw, int32_t bh,
                                 int32_t img_w, int32_t img_h,
                                 uint16_t view_x, uint16_t view_y, uint16_t view_w, uint16_t view_h,
                                 FaceregRect out[FACEREG_CORNER_RECTS])
{
    if (!out || bw <= 0 || bh <= 0 || img_w <= 0 || img_h <= 0 || view_w < 8u || view_h < 8u) return 0u;
    int32_t tx0 = cx - bw / 2, ty0 = cy - bh / 2;
    int32_t tx1 = tx0 + bw, ty1 = ty0 + bh;
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 > img_w) tx1 = img_w;
    if (ty1 > img_h) ty1 = img_h;
    if (tx1 <= tx0 || ty1 <= ty0) return 0u;

    const int32_t vx = view_x, vy = view_y, vw = view_w, vh = view_h;
    const int32_t x0 = vx + (int32_t)((int64_t)tx0 * vw / img_w);
    const int32_t y0 = vy + (int32_t)((int64_t)ty0 * vh / img_h);
    const int32_t x1 = vx + (int32_t)((int64_t)tx1 * vw / img_w);
    const int32_t y1 = vy + (int32_t)((int64_t)ty1 * vh / img_h);
    const int32_t ow = x1 - x0, oh = y1 - y0;
    if (ow < 6 || oh < 6) return 0u;

    int32_t t = 2;
    if (ow < 12 || oh < 12) t = 1;
    int32_t ax = ow / 4;
    int32_t ay = oh / 4;
    if (ax < 6) ax = 6;
    if (ay < 6) ay = 6;
    if (ax > 18) ax = 18;
    if (ay > 18) ay = 18;
    if (ax * 2 > ow) ax = ow / 2;
    if (ay * 2 > oh) ay = oh / 2;
    if (ax <= t || ay <= t) return 0u;

    const int32_t max_x = vx + vw, max_y = vy + vh;
    uint32_t n = 0u;
    /* Top-left */
    n = add_clamped_rect(out, n, x0, y0, ax, t, vx, vy, max_x, max_y);
    n = add_clamped_rect(out, n, x0, y0 + t, t, ay - t, vx, vy, max_x, max_y);
    /* Top-right */
    n = add_clamped_rect(out, n, x1 - ax, y0, ax, t, vx, vy, max_x, max_y);
    n = add_clamped_rect(out, n, x1 - t, y0 + t, t, ay - t, vx, vy, max_x, max_y);
    /* Bottom-left */
    n = add_clamped_rect(out, n, x0, y1 - t, ax, t, vx, vy, max_x, max_y);
    n = add_clamped_rect(out, n, x0, y1 - ay, t, ay - t, vx, vy, max_x, max_y);
    /* Bottom-right */
    n = add_clamped_rect(out, n, x1 - ax, y1 - t, ax, t, vx, vy, max_x, max_y);
    n = add_clamped_rect(out, n, x1 - t, y1 - ay, t, ay - t, vx, vy, max_x, max_y);
    return n;
}
