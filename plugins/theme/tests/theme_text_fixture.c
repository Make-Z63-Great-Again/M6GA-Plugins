/* Exercise the plugin against menu3_registry.c, injecting failures only at the SDK boundary. */
#include <assert.h>
#include <string.h>
#include "theme.h"
#include "theme_text.h"
#include "menu3_registry.h"

static const uint64_t ours = UINT64_C(0x1000000010001), other = UINT64_C(0x2000000010001);
static unsigned calls, opens, aborts, warnings;
static int unavailable, stopping, bad_handle, fail_commit, fail_abort, lost_commit;

int fxh_stopping(void) { return stopping; }
void fxh_sleep(uint32_t ms) { assert(ms); }
void fxh_log(const char *msg) { assert(*msg); ++warnings; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding)
{
    assert(!strcmp(name, "z63.menu") && version == 1u);
    ++opens;
    if (unavailable) return FX_CAPABILITY;
    *binding = ours;
    return FX_OK;
}

static FxResult dispatch(uint64_t token, uint32_t op, const void *data, uint32_t bytes, FxServiceReply *a)
{
    FxPlatformOwner owner = {.owner = (uint32_t)(token >> 48), .generation = 1u};
    FxServiceRequest q = {.bytes = bytes};
    assert(bytes <= sizeof q.data);
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_menu3_call(&owner, token, op, &q, a);
}

FxResult fxh_call(uint64_t token, uint32_t cmd, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    static FxServiceReply a;
    uint32_t op = cmd & 255u;
    assert(token == ours && cmd >> 8 == FX_Z63_MENU3_VERSION);
    ++calls;
    if (reply) *reply = &a;
    if (op == FX_Z63_MENU3_BATCH_ABORT) {
        ++aborts;
        if (fail_abort) return FX_IO;
    }
    if (op == FX_Z63_MENU3_BATCH_COMMIT && fail_commit) return FX_TIMEOUT;
    FxResult rc = dispatch(token, op, data, bytes, &a);
    if (op == FX_Z63_MENU3_OVERRIDE_TEXT && bad_handle) a.value[0] = 0u;
    if (op == FX_Z63_MENU3_BATCH_COMMIT && lost_commit && rc == FX_OK) return FX_TIMEOUT;
    return rc;
}

static void check(uint32_t row, uint32_t lang, uint16_t title, uint16_t help)
{
    const uint16_t *t, *h;
    int found = fx_z63_menu3_lookup_text_override(2u, 278u, row, lang, &t, &h);
    assert(found == !!title);
    if (found) assert(t[0] == title && h[0] == help);
}

int main(void)
{
    ThemeText a = {.group = 2, .page = 278, .row = 12729, .zh = {0x4e2d}, .en = {'A'}, .help_en = {'?'}};
    ThemeText b[2] = {a, a};
    fx_z63_menu3_reset();
    assert(!theme_text_validate(0, 0) && !theme_text_apply(0, 0));
    assert(theme_text_validate(0, 1) < 0 && theme_text_validate(&a, 9) < 0);
    assert(theme_text_apply(b, 2) < 0);
    b[0].page = 0x707f;
    assert(theme_text_validate(b, 1) < 0);
    b[0] = a; b[0].row = 0x7e40;
    assert(theme_text_validate(b, 1) < 0);
    b[0] = a; b[0].group = 16;
    assert(theme_text_validate(b, 1) < 0);
    b[0] = a; b[0].zh[0] = b[0].en[0] = 0;
    assert(theme_text_validate(b, 1) < 0);
    b[0].zh[0] = 0xd800;
    assert(theme_text_validate(b, 1) < 0);
    b[0].zh[1] = 0xdc00;
    assert(!theme_text_validate(b, 1));
    for (int i = 0; i < 24; ++i) b[0].en[i] = 'E';
    assert(theme_text_validate(b, 1) < 0);
    b[0].en[23] = 0;
    for (int i = 0; i < 31; ++i) b[0].help_zh[i] = 'H';
    assert(theme_text_validate(b, 1) < 0);
    b[0].help_zh[30] = 0;
    assert(!theme_text_validate(b, 1) && !opens && !calls);

    unavailable = 1;
    assert(theme_text_apply(&a, 1) == TH_NO_SERVICE);
    unavailable = 0;
    assert(!theme_text_apply(&a, 1));
    check(a.row, 0, 0x4e2d, '?'); check(a.row, 1, 'A', '?');
    b[0] = a; b[0].en[0] = 'B'; b[1].row++;
    assert(!theme_text_apply(b, 2));
    check(a.row, 1, 'B', '?');
    a.en[0] = 'X';
    theme_text_rollback(); theme_text_rollback();
    check(a.row, 1, 'A', '?'); check(b[1].row, 0, 0, 0);

    FxServiceReply reply = {0};
    assert(dispatch(other, FX_Z63_MENU3_BATCH_BEGIN, 0, 0, &reply) == FX_OK);
    assert(theme_text_apply(b, 2) < 0 && !aborts);
    assert(dispatch(other, FX_Z63_MENU3_BATCH_COMMIT, 0, 0, &reply) == FX_OK);
    FxZ63Menu3TextOverride foreign = {.size = sizeof foreign, .version = 3, .group = 2,
        .page_id = a.page, .stock_row_id = b[1].row, .title_zh = {'F'}};
    assert(dispatch(other, FX_Z63_MENU3_OVERRIDE_TEXT, &foreign, sizeof foreign, &reply) == FX_OK);
    assert(theme_text_apply(b, 2) < 0 && aborts == 1);
    check(a.row, 1, 'A', '?'); check(b[1].row, 0, 'F', 0);
    assert(!theme_text_apply(0, 0));
    check(a.row, 0, 0, 0); check(b[1].row, 0, 'F', 0);
    assert(dispatch(other, FX_Z63_MENU3_BATCH_BEGIN, 0, 0, &reply) == FX_OK);
    theme_text_rollback();
    check(a.row, 1, 0, 0);
    assert(warnings == 1);
    assert(dispatch(other, FX_Z63_MENU3_BATCH_ABORT, 0, 0, &reply) == FX_OK);
    theme_text_rollback();
    check(a.row, 1, 'A', '?');
    fx_z63_menu3_detach_token(other);

    bad_handle = 1;
    assert(theme_text_apply(&b[1], 1) < 0);
    check(a.row, 1, 'A', '?'); check(b[1].row, 0, 0, 0);
    bad_handle = 0; fail_commit = 1;
    assert(theme_text_apply(b, 2) < 0);
    check(a.row, 1, 'A', '?');
    fail_abort = 1;
    assert(theme_text_apply(b, 2) < 0 && warnings == 2);
    fail_commit = fail_abort = 0; lost_commit = 1;
    assert(!theme_text_apply(b, 2));
    lost_commit = 0;
    theme_text_rollback();
    check(a.row, 1, 'A', '?'); check(b[1].row, 0, 0, 0);

    ThemeText full[8];
    for (unsigned i = 0; i < 8; ++i) { full[i] = a; full[i].row = i + 1; }
    assert(!theme_text_apply(full, 8));
    for (unsigned i = 0; i < 8; ++i) full[i].row += 8;
    assert(!theme_text_apply(full, 8));
    theme_text_rollback();
    for (unsigned i = 1; i <= 8; ++i) { check(i, 1, 'X', '?'); check(i + 8, 1, 0, 0); }
    assert(dispatch(other, FX_Z63_MENU3_BATCH_BEGIN, 0, 0, &reply) == FX_OK);
    theme_text_reset();
    check(1, 1, 'X', '?');
    assert(warnings == 3);
    assert(dispatch(other, FX_Z63_MENU3_BATCH_COMMIT, 0, 0, &reply) == FX_OK);
    stopping = 1;
    assert(theme_text_apply(&a, 1) == TH_STOPPED);
    theme_text_reset(); theme_text_rollback();
    for (unsigned i = 1; i <= 8; ++i) check(i, 1, 0, 0);
    assert(opens == 2);
    return 0;
}
