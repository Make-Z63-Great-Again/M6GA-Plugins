/* Native menu text overrides for a single theme loader coroutine.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "theme_text.h"
#include "theme.h"

/* z63.menu binding v1, command set v3. Unconditional FxZ63Menu3TextOverride. */
enum { OVERRIDE_TEXT = 6u, BATCH_BEGIN = 12u, BATCH_COMMIT, BATCH_ABORT, UNREGISTER };
typedef struct {
    uint32_t size, version, group, page, row, flags, reserved[2];
    uint16_t zh[24], en[24], help_zh[32], help_en[32];
    uint32_t cond[4][3];
} TextOverride;
_Static_assert(sizeof(TextOverride) == 304u, "z63.menu v3 text override");

typedef struct {
    ThemeText rows[THEME_TEXT_MAX];
    uint32_t count, handles[THEME_TEXT_MAX];
} TextSet;
static TextSet sets[2];
static uint32_t active;
static int can_undo, abort_pending;
static uint64_t menu;

static int valid_string(const uint16_t *s, uint32_t max)
{
    for (uint32_t i = 0; i <= max; ++i) {
        uint16_t c = s[i];
        if (!c) return 1;
        if (c < 0x20u || (c >= 0x7fu && c <= 0x9fu)) return 0;
        if (c >= 0xd800u && c <= 0xdfffu) {
            if (c >= 0xdc00u || i == max || s[i + 1u] < 0xdc00u || s[i + 1u] > 0xdfffu) return 0;
            ++i;
        }
    }
    return 0;
}

static int contains(const ThemeText *rows, uint32_t count, const ThemeText *r)
{
    for (uint32_t i = 0; i < count; ++i)
        if (rows[i].group == r->group && rows[i].page == r->page && rows[i].row == r->row) return 1;
    return 0;
}

int32_t theme_text_validate(const ThemeText *rows, uint32_t count)
{
    if (count > THEME_TEXT_MAX || (count && !rows)) return TH_SECTION;
    for (uint32_t i = 0; i < count; ++i) {
        const ThemeText *r = &rows[i];
        /* The projector skips synthetic rows starting at Z63_ROW_M2_BASE. */
        if (!r->group || r->group > 15u || !r->page || r->page > 0xffffu || !r->row || r->row >= 0x7e40u ||
            (r->group == 2u && r->page >= 0x7000u && r->page < 0x7080u) || contains(rows, i, r) ||
            (!r->zh[0] && !r->en[0]) || !valid_string(r->zh, 23u) || !valid_string(r->en, 23u) ||
            !valid_string(r->help_zh, 30u) || !valid_string(r->help_en, 30u)) return TH_SECTION;
    }
    return 0;
}

static int uncertain(FxResult rc) { return rc == FX_IO || rc == FX_TIMEOUT || rc == FX_INTERRUPTED; }

static FxResult batch(uint32_t op)
{
    int lost_commit = 0;
    for (uint32_t i = 0;; ++i) {
        FxResult rc = fxh_call(menu, 3u * 256u + op, 0, 0u, 0);
        /* Only COMMIT can have closed this live token's batch before we send ABORT. */
        if (lost_commit && rc == FX_STATE) return FX_OK;
        if (i == 5u || fxh_stopping()) return rc;
        if (op == BATCH_COMMIT && uncertain(rc)) lost_commit = 1;
        else if (rc != FX_BUSY && !(op == BATCH_ABORT && uncertain(rc))) return rc;
        fxh_sleep(10u);
    }
}

static void abort_batch(void)
{
    FxResult rc = batch(BATCH_ABORT);
    abort_pending = rc != FX_OK && rc != FX_STATE;
    if (abort_pending) fxh_log("menu text abort pending\r\n");
}

static void copy_field(uint16_t *out, const uint16_t *s, const uint16_t *fallback)
{
    if (!s[0]) s = fallback;
    while (*s) *out++ = *s++;
}

static FxResult override_row(const ThemeText *r, uint32_t *handle)
{
    TextOverride q = {.size = sizeof q, .version = 3u, .group = r->group, .page = r->page, .row = r->row};
    /* The projector checks Chinese help to decide whether to replace either language. */
    copy_field(q.zh, r->zh, r->en);
    copy_field(q.en, r->en, r->zh);
    copy_field(q.help_zh, r->help_zh, r->help_en);
    copy_field(q.help_en, r->help_en, r->help_zh);
    const FxServiceReply *a;
    FxResult rc = fxh_call(menu, 3u * 256u + OVERRIDE_TEXT, &q, sizeof q, &a);
    if (rc != FX_OK) return rc;
    if (!a || !a->value[0] || a->value[0] > UINT32_MAX) return FX_STATE;
    *handle = (uint32_t)a->value[0];
    return FX_OK;
}

static int32_t replace(int cleanup)
{
    const TextSet *old = &sets[active];
    TextSet *next = &sets[active ^ 1u];
    if (abort_pending) abort_batch();
    if (abort_pending) return TH_REFUSED;
    if (!old->count && !next->count) return 0;
    if (!menu && fxh_open_service("z63.menu", 1u, &menu) != FX_OK) return TH_NO_SERVICE;
    FxResult rc = batch(BATCH_BEGIN);
    if (rc != FX_OK) {
        if (uncertain(rc)) abort_batch();
        return rc == FX_CAPABILITY || rc == FX_ARGUMENT ? TH_NO_SERVICE : TH_REFUSED;
    }
    /* Free only retired keys. Same-token overrides update their existing slots. */
    for (uint32_t i = 0; rc == FX_OK && i < old->count; ++i) {
        if (!contains(next->rows, next->count, &old->rows[i]))
            rc = fxh_call(menu, 3u * 256u + UNREGISTER, &old->handles[i], sizeof(uint32_t), 0);
    }
    for (uint32_t i = 0; rc == FX_OK && i < next->count; ++i)
        rc = override_row(&next->rows[i], &next->handles[i]);
    if (!cleanup && fxh_stopping()) { abort_batch(); return TH_STOPPED; }
    if (rc == FX_OK) rc = batch(BATCH_COMMIT);
    if (rc != FX_OK) { abort_batch(); return TH_REFUSED; }
    active ^= 1u;
    return 0;
}

int32_t theme_text_apply(const ThemeText *rows, uint32_t count)
{
    can_undo = 0;
    int32_t rc = theme_text_validate(rows, count);
    if (rc) return rc;
    if (count && fxh_stopping()) return TH_STOPPED;
    TextSet *next = &sets[active ^ 1u];
    next->count = count;
    for (uint32_t i = 0; i < count; ++i) next->rows[i] = rows[i];
    rc = replace(!count);
    can_undo = !rc;
    return rc;
}

void theme_text_rollback(void)
{
    if (!can_undo) return;
    if (replace(1)) fxh_log("menu text rollback failed\r\n");
    else can_undo = 0;
}

void theme_text_reset(void)
{
    if (theme_text_apply(0, 0u)) fxh_log("menu text reset failed\r\n");
    can_undo = 0;
}
