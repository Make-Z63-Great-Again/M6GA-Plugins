/* Fn3 business module: FN3.CFG, stock preimage policy, install/restore state
 * machine and setting observation. Port keeps only fn3_report.S, its state
 * slot and the bounded privileged primitives behind camera.controls.fn3. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fn3_policy.h"

#define FN3_CHUNK 512u

enum {
    FN3_OFF = 0,
    FN3_ON = 1,
    FN3_ERR_PREIMAGE = -1,
    FN3_ERR_CAVE = -2,
    FN3_ERR_WRITE = -3,
    FN3_ERR_PAGE = -4,
};

struct fn3_native_blob { uint64_t address; const uint8_t *bytes; uint32_t size; };
struct fn3_native_page { uint64_t address, stock_rows, stock_events; uint32_t stock_count,
                                fn3_rows, fn3_events; uint32_t fn3_count; };
struct fn3_native_window { uint64_t address, descriptor; uint32_t identity; };
struct fn3_patch { uint64_t va; uint32_t stock, target; };
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#if __has_include("fn3_layout.h")
#define FN3_LAYOUT_PRESENT 1
#include "fn3_layout.h"
#define FN3_NATIVE_BLOB_COUNT COUNT(fn3_native_blobs)
#define FN3_NATIVE_PAGE_COUNT COUNT(fn3_native_pages)
#define FN3_NATIVE_WINDOW_COUNT COUNT(fn3_native_windows)
#define FN3_NATIVE_PATCH_COUNT_LOCAL COUNT(fn3_native_patches)
#define FN3_NATIVE_ENTRY_COUNT COUNT(fn3_native_entry)
/* This plugin targets the complete C2.01 tables. A truncated header must not
 * silently reduce the set of preimages checked by inspect_step(). */
_Static_assert(FN3_NATIVE_PATCH_COUNT_LOCAL == FN3_NATIVE_PATCH_COUNT &&
               FN3_NATIVE_PATCH_COUNT_LOCAL == 216u && FN3_NATIVE_ENTRY_COUNT == 2u &&
               FN3_NATIVE_PAGE_COUNT == 3u && FN3_NATIVE_WINDOW_COUNT == 6u &&
               FN3_NATIVE_BLOB_COUNT == 2u, "incomplete C2.01 Fn3 layout");
#else
#define FN3_LAYOUT_PRESENT 0
/* Fail-closed placeholder when the locally generated layout header is absent. */
#define FN3_REPORT_CAVE 0u
#define FN3_HOOK 0u
#define FN3_HOOK_PREV_WORD 0u
#define FN3_HOOK_STOCK 0u
static const struct fn3_native_blob fn3_native_blobs[1] = {{0u, 0, 0u}};
static const struct fn3_native_page fn3_native_pages[1] = {{0u, 0u, 0u, 0u, 0u, 0u, 0u}};
static const struct fn3_native_window fn3_native_windows[1] = {{0u, 0u, 0u}};
static const struct fn3_patch fn3_native_patches[1] = {{0u, 0u, 0u}};
static const struct fn3_patch fn3_native_entry[1] = {{0u, 0u, 0u}};
#define FN3_NATIVE_BLOB_COUNT 0u
#define FN3_NATIVE_PAGE_COUNT 0u
#define FN3_NATIVE_WINDOW_COUNT 0u
#define FN3_NATIVE_PATCH_COUNT_LOCAL 0u
#define FN3_NATIVE_ENTRY_COUNT 0u
#endif
#define FN3_CAVE FN3_REPORT_CAVE

static const uint32_t k_keys[3] = {
    UINT32_C(0x020015BF), UINT32_C(0x0200182D), UINT32_C(0x020015CA)
};

typedef struct {
    FxSdkClient client;
    FxServiceReply reply;
    uint32_t main_line, work_line, inspect_line, install_line, rollback_line;
    uint64_t callback_binding, fn3_binding;
    uint32_t fn3_opened, request_sequence, request_kind;
    uint32_t report_size;
    Fn3PolicyCfg cfg;
    Fn3PolicyCfg saved_cfg;
    uint32_t cfg_valid, cfg_enabled, cfg_ready, cfg_restoring;
    uint32_t saved_cfg_valid, saved_cfg_enabled, save_count, save_rc;
    int32_t state;
    int32_t saved_state;
    uint32_t applied, action_enabled;
    uint32_t saved_applied;
    uint32_t inspect_done, install_done, rollback_done;
    uint32_t inspect_state, hooks_live, tables_stock, table_stock_ok, pages_closed, cave_literal;
    uint32_t stock_ok, ours_ok, zero, same, i, j, k, count, chunk, result;
    int32_t first_error, install_error;
    uint32_t rollback_after_install;
    uint32_t last_settings[3], pending_settings[3], settings_seen, have_cfg;
    uint64_t next_settings_ms;
    FxZ63Fn3Patch patches[32];
    FxZ63Fn3Word words[32];
    FxZ63Fn3Status status;
} Fn3State;

static Fn3State g;

#if FN3_LAYOUT_PRESENT
static uint32_t reply_word(uint32_t offset)
{
    const uint8_t *p = g.reply.data + offset;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t branch_to(uint64_t from, uint64_t to)
{
    return 0x14000000u |
        ((uint32_t)(((int64_t)to - (int64_t)from) >> 2) & 0x03FFFFFFu);
}
#endif

static void schedule_publish(void)
{
    g.status.state = g.state;
    g.status.applied = g.applied;
    g.status.cfg_enabled = g.cfg_enabled;
    g.status.cfg_valid_mask = g.cfg_valid ? g.cfg.valid_mask : 0u;
    for (uint32_t i = 0u; i < 3u; ++i)
        g.status.cfg_values[i] = g.cfg_valid ? g.cfg.values[i] : 0u;
    g.status.cfg_save_rc = g.save_rc;
    g.status.cfg_save_count = g.save_count;
    g.status.cfg_ready = g.cfg_ready;
    g.status.cfg_restoring = g.cfg_restoring;
    g.status.diag_step = 0u;
    g.status.diag_rc = g.save_rc;
    g.status.diag_bytes = 0u;
    g.status.reserved = 0u;
}

#define CO_PRE(api) do { \
    if (g.client.pending) { \
        FxResult _taken = fx_sdk_take(&g.client, (api), &g.reply); \
        if (_taken == FX_BUSY) return 0; \
        if (_taken != FX_OK) return -(int)_taken; \
    } \
} while (0)
#define CO_START(line) switch (line) { case 0:
#define CO_CALL(line, expression) do { \
    (line) = __LINE__; \
    FxResult _submitted = (expression); \
    if (_submitted == FX_BUSY) return 0; \
    if (_submitted != FX_OK) { (line) = 0; return -(int)_submitted; } \
    return 0; \
    case __LINE__: ; \
} while (0)
#define CO_YIELD(line) do { (line) = __LINE__; return 0; case __LINE__: ; } while (0)
#define CO_END() }

static void clear_inspect(void)
{
    g.inspect_done = 0u;
    g.inspect_line = 0u;
    g.inspect_state = (uint32_t)-1;
    g.hooks_live = 0u;
    g.tables_stock = 1u;
    g.pages_closed = 1u;
    g.cave_literal = 0u;
}

static int inspect_step(const FxServiceModule *api)
{
    if (g.inspect_done) return 1;
#if !FN3_LAYOUT_PRESENT
    (void)api;
    (void)fn3_native_blobs;
    (void)fn3_native_pages;
    (void)fn3_native_windows;
    (void)fn3_native_patches;
    (void)fn3_native_entry;
    g.inspect_state = (uint32_t)-1;
    g.inspect_done = 1u;
    g.inspect_line = 0u;
    return 1;
#else
    CO_PRE(api);
    CO_START(g.inspect_line)
    g.stock_ok = 1u;
    g.ours_ok = 1u;
    g.table_stock_ok = 1u;

    CO_CALL(g.inspect_line,
            fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding, FN3_HOOK - 4u, 1u));
    if (g.reply.result != FX_OK || g.reply.bytes != 4u || reply_word(0) != FN3_HOOK_PREV_WORD)
        goto bad;

    for (g.i = 0u; g.i < COUNT(fn3_native_patches); ++g.i) {
        CO_CALL(g.inspect_line,
                fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding,
                                    fn3_native_patches[g.i].va, 1u));
        if (g.reply.result != FX_OK || g.reply.bytes != 4u) goto bad;
        g.result = reply_word(0);
        if (g.result != fn3_native_patches[g.i].stock &&
            g.result != fn3_native_patches[g.i].target) goto bad;
        if (g.result != fn3_native_patches[g.i].stock) g.stock_ok = 0u;
        if (g.result != fn3_native_patches[g.i].stock) g.table_stock_ok = 0u;
        if (g.result != fn3_native_patches[g.i].target) g.ours_ok = 0u;
    }
    for (g.i = 0u; g.i < COUNT(fn3_native_entry); ++g.i) {
        CO_CALL(g.inspect_line,
                fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding,
                                    fn3_native_entry[g.i].va, 1u));
        if (g.reply.result != FX_OK || g.reply.bytes != 4u) goto bad;
        g.result = reply_word(0);
        if (g.result != fn3_native_entry[g.i].stock &&
            g.result != fn3_native_entry[g.i].target) goto bad;
        if (g.result != fn3_native_entry[g.i].stock) g.stock_ok = 0u;
        if (g.result != fn3_native_entry[g.i].target) g.ours_ok = 0u;
    }
    CO_CALL(g.inspect_line,
            fx_sdk_z63_fn3_code_writable(&g.client, api, g.fn3_binding, FN3_CAVE, 0x100u));
    if (g.reply.result != FX_OK || !g.reply.value[0]) goto bad;

    CO_CALL(g.inspect_line,
            fx_sdk_z63_fn3_report_state(&g.client, api, g.fn3_binding, FN3_CAVE));
    if (g.reply.result != FX_OK) goto bad;
    g.zero = (uint32_t)g.reply.value[0] & 1u;
    g.same = (uint32_t)g.reply.value[0] & 2u;
    g.cave_literal = (uint32_t)g.reply.value[0] & 4u;
    if (!g.zero && !g.same) goto bad;
    if (g.same) g.stock_ok = 0u; else g.ours_ok = 0u;

    for (g.i = 0u; g.i < COUNT(fn3_native_blobs); ++g.i) {
        g.zero = 1u;
        g.same = 1u;
        for (g.j = 0u; g.j < fn3_native_blobs[g.i].size; g.j += FN3_CHUNK) {
            g.chunk = fn3_native_blobs[g.i].size - g.j;
            if (g.chunk > FN3_CHUNK) g.chunk = FN3_CHUNK;
            CO_CALL(g.inspect_line,
                    fx_sdk_z63_fn3_block_state(&g.client, api, g.fn3_binding,
                        fn3_native_blobs[g.i].address, g.j,
                        fn3_native_blobs[g.i].bytes + g.j, g.chunk));
            if (g.reply.result != FX_OK) goto bad;
            if (!((uint32_t)g.reply.value[0] & 1u)) g.zero = 0u;
            if (!((uint32_t)g.reply.value[0] & 2u)) g.same = 0u;
            if (!g.zero && !g.same) goto bad;
        }
        if (g.same) g.stock_ok = 0u; else g.ours_ok = 0u;
    }

    for (g.i = 0u; g.i < COUNT(fn3_native_pages); ++g.i) {
        CO_CALL(g.inspect_line,
                fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding,
                                    fn3_native_pages[g.i].address, 5u));
        if (g.reply.result != FX_OK || g.reply.bytes != 20u) goto bad;
        const struct fn3_native_page *p = &fn3_native_pages[g.i];
        uint32_t stock[5] = {(uint32_t)p->stock_rows, (uint32_t)(p->stock_rows >> 32),
            (uint32_t)p->stock_events, (uint32_t)(p->stock_events >> 32), p->stock_count};
        uint32_t ours[5] = {p->fn3_rows, 0u, p->fn3_events, 0u, p->fn3_count};
        uint32_t any_stock = 1u, any_ours = 1u;
        for (g.j = 0u; g.j < 5u; ++g.j) {
            g.result = reply_word(g.j * 4u);
            if (g.result != stock[g.j]) any_stock = 0u;
            if (g.result != ours[g.j]) any_ours = 0u;
        }
        if (!any_stock && !any_ours) goto bad;
        if (!any_stock) g.stock_ok = 0u;
        if (!any_ours) g.ours_ok = 0u;
    }

    for (g.i = 0u; g.i < COUNT(fn3_native_windows); ++g.i) {
        CO_CALL(g.inspect_line,
                fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding,
                                    fn3_native_windows[g.i].address, 20u));
        if (g.reply.result != FX_OK || g.reply.bytes != 80u) goto bad;
        const struct fn3_native_window *w = &fn3_native_windows[g.i];
        uint64_t descriptor = (uint64_t)reply_word(0u) |
            ((uint64_t)reply_word(4u) << 32);
        if (descriptor != w->descriptor || reply_word(16u) != w->identity ||
            reply_word(64u) || reply_word(68u) ||
            reply_word(72u) || reply_word(76u))
            g.pages_closed = 0u;
    }

    CO_CALL(g.inspect_line,
            fx_sdk_z63_fn3_read(&g.client, api, g.fn3_binding, FN3_HOOK, 1u));
    if (g.reply.result != FX_OK || g.reply.bytes != 4u) goto bad;
    g.result = reply_word(0u);
    g.hooks_live = g.result == branch_to(FN3_HOOK, FN3_CAVE) ? 1u : 0u;
    if (!g.hooks_live && g.result != FN3_HOOK_STOCK) goto bad;
    if (g.hooks_live) g.stock_ok = 0u; else g.ours_ok = 0u;
    if (g.hooks_live && !g.cave_literal) goto bad;

    g.tables_stock = g.table_stock_ok;
    g.inspect_state = g.stock_ok ? 0u : (g.ours_ok ? 1u : 2u);
    g.inspect_done = 1u;
    g.inspect_line = 0u;
    return 1;
bad:
    g.inspect_state = (uint32_t)-1;
    g.inspect_done = 1u;
    g.inspect_line = 0u;
    return 1;
    CO_END()
    return 1;
#endif
}

static void set_state(int32_t state)
{
    g.state = state;
    g.applied = state == FN3_ON ? 1u : 0u;
}

static void clear_install(void)
{
    g.install_done = 0u;
    g.install_line = 0u;
    g.first_error = 0;
    g.rollback_after_install = 0u;
}

static void clear_rollback(void)
{
    g.rollback_done = 0u;
    g.rollback_line = 0u;
    g.first_error = 0;
}

#define WORK_WAIT(line, function, api) do { \
    (line) = __LINE__; \
    if (!(function)(api)) return 0; \
    case __LINE__: \
    if (!(function)(api)) return 0; \
} while (0)

static int install_step(const FxServiceModule *api)
{
    if (g.install_done) return 1;
#if !FN3_LAYOUT_PRESENT
    (void)api;
    g.first_error = FN3_ERR_PREIMAGE;
    g.install_done = 1u;
    g.install_line = 0u;
    return 1;
#else
    CO_PRE(api);
    CO_START(g.install_line)
    if (g.hooks_live || !g.tables_stock || !g.pages_closed) {
        g.first_error = FN3_ERR_PAGE;
        goto done;
    }
    CO_CALL(g.install_line,
            fx_sdk_z63_fn3_install_report(&g.client, api, g.fn3_binding, FN3_CAVE));
    if (g.reply.result != FX_OK || g.reply.value[0] != g.report_size) {
        g.first_error = FN3_ERR_CAVE;
        goto done;
    }

    for (g.i = 0u; g.i < COUNT(fn3_native_blobs); ++g.i) {
        for (g.j = 0u; g.j < fn3_native_blobs[g.i].size; g.j += FN3_CHUNK) {
            g.chunk = fn3_native_blobs[g.i].size - g.j;
            if (g.chunk > FN3_CHUNK) g.chunk = FN3_CHUNK;
            CO_CALL(g.install_line,
                    fx_sdk_z63_fn3_code_write(&g.client, api, g.fn3_binding,
                        fn3_native_blobs[g.i].address + g.j,
                        fn3_native_blobs[g.i].bytes + g.j, g.chunk));
            if (g.reply.result != FX_OK) {
                for (g.k = 0u; g.k < g.chunk; g.k += 4u) {
                    CO_CALL(g.install_line,
                            fx_sdk_z63_fn3_code_write(&g.client, api, g.fn3_binding,
                                fn3_native_blobs[g.i].address + g.j + g.k,
                                fn3_native_blobs[g.i].bytes + g.j + g.k, 4u));
                    if (g.reply.result != FX_OK) {
                        g.first_error = FN3_ERR_CAVE;
                        goto done;
                    }
                }
            }
            CO_CALL(g.install_line,
                    fx_sdk_z63_fn3_block_state(&g.client, api, g.fn3_binding,
                        fn3_native_blobs[g.i].address, g.j,
                        fn3_native_blobs[g.i].bytes + g.j, g.chunk));
            if (g.reply.result != FX_OK || !((uint32_t)g.reply.value[0] & 2u)) {
                g.first_error = FN3_ERR_CAVE;
                goto done;
            }
        }
    }

    for (g.i = 0u; g.i < COUNT(fn3_native_patches); g.i += 32u) {
        g.count = COUNT(fn3_native_patches) - g.i;
        if (g.count > 32u) g.count = 32u;
        for (g.k = 0u; g.k < g.count; ++g.k) {
            g.patches[g.k].va = fn3_native_patches[g.i + g.k].va;
            g.patches[g.k].expected = fn3_native_patches[g.i + g.k].stock;
            g.patches[g.k].target = fn3_native_patches[g.i + g.k].target;
        }
        CO_CALL(g.install_line,
                fx_sdk_z63_fn3_patch_many(&g.client, api, g.fn3_binding,
                                          g.patches, g.count));
        if (g.reply.result != FX_OK) {
            g.rollback_after_install = 1u;
            g.first_error = FN3_ERR_WRITE;
            goto done;
        }
    }

    CO_CALL(g.install_line,
            fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding,
                                      g.action_enabled, 0u));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }
    for (g.k = 0u; g.k < COUNT(fn3_native_entry); ++g.k) {
        g.patches[g.k].va = fn3_native_entry[g.k].va;
        g.patches[g.k].expected = fn3_native_entry[g.k].stock;
        g.patches[g.k].target = fn3_native_entry[g.k].target;
    }
    CO_CALL(g.install_line,
            fx_sdk_z63_fn3_patch_many(&g.client, api, g.fn3_binding,
                                      g.patches, COUNT(fn3_native_entry)));
    if (g.reply.result != FX_OK) {
        g.rollback_after_install = 1u;
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }

    for (g.i = 0u; g.i < COUNT(fn3_native_pages); ++g.i) {
        const struct fn3_native_page *p = &fn3_native_pages[g.i];
        g.words[g.i * 5u + 0u].va = p->address;
        g.words[g.i * 5u + 0u].value = (uint32_t)p->fn3_rows;
        g.words[g.i * 5u + 1u].va = p->address + 4u;
        g.words[g.i * 5u + 1u].value = 0u;
        g.words[g.i * 5u + 2u].va = p->address + 8u;
        g.words[g.i * 5u + 2u].value = (uint32_t)p->fn3_events;
        g.words[g.i * 5u + 3u].va = p->address + 12u;
        g.words[g.i * 5u + 3u].value = 0u;
        g.words[g.i * 5u + 4u].va = p->address + 16u;
        g.words[g.i * 5u + 4u].value = p->fn3_count;
    }
    CO_CALL(g.install_line,
            fx_sdk_z63_fn3_store_words(&g.client, api, g.fn3_binding,
                                       g.words, COUNT(fn3_native_pages) * 5u));
    if (g.reply.result != FX_OK) {
        g.rollback_after_install = 1u;
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }
    set_state(g.action_enabled ? FN3_ON : FN3_OFF);
done:
    g.install_done = 1u;
    g.install_line = 0u;
    return 1;
    CO_END()
    return 1;
#endif
}

static int rollback_step(const FxServiceModule *api)
{
    if (g.rollback_done) return 1;
#if !FN3_LAYOUT_PRESENT
    (void)api;
    g.first_error = FN3_ERR_PREIMAGE;
    g.rollback_done = 1u;
    g.rollback_line = 0u;
    return 1;
#else
    CO_PRE(api);
    CO_START(g.rollback_line)
    if (g.inspect_state == (uint32_t)-1) {
        g.first_error = FN3_ERR_PREIMAGE;
        goto done;
    }
    CO_CALL(g.rollback_line,
            fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }
    if (g.inspect_state == 0u && !g.hooks_live) {
        set_state(FN3_OFF);
        goto done;
    }
    if (g.hooks_live) {
        g.patches[0].va = FN3_HOOK;
        g.patches[0].expected = branch_to(FN3_HOOK, FN3_CAVE);
        g.patches[0].target = FN3_HOOK_STOCK;
        CO_CALL(g.rollback_line,
                fx_sdk_z63_fn3_patch_many(&g.client, api, g.fn3_binding,
                                          g.patches, 1u));
        if (g.reply.result != FX_OK) {
            g.first_error = FN3_ERR_WRITE;
            goto done;
        }
    }
    for (g.k = 0u; g.k < COUNT(fn3_native_entry); ++g.k) {
        g.patches[g.k].va = fn3_native_entry[g.k].va;
        g.patches[g.k].expected = fn3_native_entry[g.k].target;
        g.patches[g.k].target = fn3_native_entry[g.k].stock;
    }
    CO_CALL(g.rollback_line,
            fx_sdk_z63_fn3_patch_many(&g.client, api, g.fn3_binding,
                                      g.patches, COUNT(fn3_native_entry)));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }
    for (g.i = 0u; g.i < COUNT(fn3_native_patches); g.i += 32u) {
        g.count = COUNT(fn3_native_patches) - g.i;
        if (g.count > 32u) g.count = 32u;
        for (g.k = 0u; g.k < g.count; ++g.k) {
            g.patches[g.k].va = fn3_native_patches[g.i + g.k].va;
            g.patches[g.k].expected = fn3_native_patches[g.i + g.k].target;
            g.patches[g.k].target = fn3_native_patches[g.i + g.k].stock;
        }
        CO_CALL(g.rollback_line,
                fx_sdk_z63_fn3_patch_many(&g.client, api, g.fn3_binding,
                                          g.patches, g.count));
        if (g.reply.result != FX_OK) {
            g.first_error = FN3_ERR_WRITE;
            goto done;
        }
    }
    for (g.i = 0u; g.i < COUNT(fn3_native_pages); ++g.i) {
        const struct fn3_native_page *p = &fn3_native_pages[g.i];
        g.words[g.i * 5u + 0u].va = p->address;
        g.words[g.i * 5u + 0u].value = (uint32_t)p->stock_rows;
        g.words[g.i * 5u + 1u].va = p->address + 4u;
        g.words[g.i * 5u + 1u].value = (uint32_t)(p->stock_rows >> 32);
        g.words[g.i * 5u + 2u].va = p->address + 8u;
        g.words[g.i * 5u + 2u].value = (uint32_t)p->stock_events;
        g.words[g.i * 5u + 3u].va = p->address + 12u;
        g.words[g.i * 5u + 3u].value = (uint32_t)(p->stock_events >> 32);
        g.words[g.i * 5u + 4u].va = p->address + 16u;
        g.words[g.i * 5u + 4u].value = p->stock_count;
    }
    CO_CALL(g.rollback_line,
            fx_sdk_z63_fn3_store_words(&g.client, api, g.fn3_binding,
                                       g.words, COUNT(fn3_native_pages) * 5u));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto done;
    }
    set_state(FN3_OFF);
done:
    g.rollback_done = 1u;
    g.rollback_line = 0u;
    return 1;
    CO_END()
    return 1;
#endif
}

static FxResult read_config(const FxServiceReply *reply)
{
    g.cfg_valid = g.cfg_enabled = g.action_enabled = g.cfg_ready = g.settings_seen = 0u;
    if (reply->result == FX_EMPTY) return FX_OK;
    if (reply->result != FX_OK) return reply->result;
    if (reply->bytes == 1u && reply->data[0] == '0') return FX_OK;
    if (!fn3_cfg_parse(&g.cfg, reply->data, reply->bytes)) return FX_INTEGRITY;
    g.cfg_valid = 1u;
    g.cfg_enabled = g.action_enabled = g.cfg.enabled;
    return FX_OK;
}

static int work_step(const FxServiceModule *api)
{
    CO_PRE(api);
    CO_START(g.work_line)
    if (g.request_kind < FX_Z63_CB_FN3_BOOT || g.request_kind > FX_Z63_CB_FN3_RESET) {
        g.result = FX_ARGUMENT;
        goto finish_without_publish;
    }
    if (!FN3_LAYOUT_PRESENT) {
        g.result = (uint32_t)FX_CAPABILITY;
        goto finish_without_publish;
    }
    if (!g.fn3_opened) {
        CO_CALL(g.work_line,
                fx_sdk_open(&g.client, api, FX_Z63_FN3_BINDING, FX_Z63_FN3_VERSION));
        if (g.reply.result != FX_OK || !g.reply.value[0]) {
            g.result = (uint32_t)FX_CAPABILITY;
            goto finish_without_publish;
        }
        g.fn3_binding = g.reply.value[0];
        CO_CALL(g.work_line,
                fx_sdk_z63_fn3_report_size(&g.client, api, g.fn3_binding));
        if (g.reply.result != FX_OK || g.reply.value[0] < 16u || g.reply.value[0] > 256u) {
            g.result = (uint32_t)FX_CAPABILITY;
            goto finish_without_publish;
        }
        g.report_size = (uint32_t)g.reply.value[0];
        g.fn3_opened = 1u;
    }
    g.first_error = 0;
    g.result = 0u;
    if (g.request_kind == FX_Z63_CB_FN3_BOOT ||
        g.request_kind == FX_Z63_CB_FN3_ARM) {
        CO_CALL(g.work_line,
                fx_sdk_z63_fn3_cfg_load(&g.client, api, g.fn3_binding));
        g.first_error = (int32_t)read_config(&g.reply);
        if (!g.cfg_enabled) {
            /* Never start an installation on a missing, invalid or disabled record. */
            CO_CALL(g.work_line,
                    fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
            if (g.reply.result != FX_OK) g.first_error = FN3_ERR_WRITE;
            set_state(g.reply.result == FX_OK ? FN3_OFF : FN3_ERR_WRITE);
            goto finish_with_publish;
        }
        clear_inspect();
        WORK_WAIT(g.work_line, inspect_step, api);
        if (g.inspect_state == (uint32_t)-1) {
            set_state(FN3_ERR_PREIMAGE);
            g.first_error = FN3_ERR_PREIMAGE;
        } else if (g.inspect_state == 1u) {
            set_state(g.cfg_enabled ? FN3_ON : FN3_OFF);
            CO_CALL(g.work_line,
                    fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding,
                                              g.action_enabled, 0u));
            if (g.reply.result != FX_OK) {
                set_state(FN3_ERR_WRITE);
                g.first_error = FN3_ERR_WRITE;
            }
        } else {
            clear_install();
            WORK_WAIT(g.work_line, install_step, api);
            if (g.first_error) {
                g.install_error = g.first_error;
                set_state(g.install_error);
                if (g.rollback_after_install) {
                    clear_inspect();
                    WORK_WAIT(g.work_line, inspect_step, api);
                    clear_rollback();
                    WORK_WAIT(g.work_line, rollback_step, api);
                    g.first_error = g.install_error;
                    set_state(g.install_error);
                }
            }
        }
        if (!g.first_error && g.state >= 0 && g.action_enabled &&
            g.cfg_valid && g.cfg.valid_mask) {
            g.cfg_restoring = 1u;
            CO_CALL(g.work_line,
                    fx_sdk_z63_fn3_settings_set(&g.client, api, g.fn3_binding,
                                                k_keys, g.cfg.values));
            g.cfg_restoring = 0u;
            if (g.reply.result == FX_OK) {
                set_state(FN3_ON);
                CO_CALL(g.work_line,
                        fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding,
                                                  1u, 0u));
                if (g.reply.result != FX_OK) {
                    set_state(FN3_ERR_WRITE);
                    g.first_error = FN3_ERR_WRITE;
                }
            } else {
                g.save_rc = ~UINT32_C(0);
                set_state(FN3_OFF);
                CO_CALL(g.work_line,
                        fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding,
                                                  0u, 0u));
            }
        } else if (!g.first_error && g.state >= 0 && g.cfg_enabled) {
            set_state(FN3_ON);
        }
        g.cfg_ready = g.state >= 0 ? 1u : 0u;
        g.settings_seen = 0u;
        goto finish_with_publish;
    }
    if (g.request_kind == FX_Z63_CB_FN3_RESTORE ||
        g.request_kind == FX_Z63_CB_FN3_ROLLBACK ||
        g.request_kind == FX_Z63_CB_FN3_RESET) {
        g.cfg_ready = 0u;
        g.settings_seen = 0u;
        clear_inspect();
        WORK_WAIT(g.work_line, inspect_step, api);
        if (g.inspect_state == (uint32_t)-1) {
            g.first_error = FN3_ERR_PREIMAGE;
            set_state(FN3_ERR_PREIMAGE);
        } else {
            clear_rollback();
            WORK_WAIT(g.work_line, rollback_step, api);
            if (g.first_error) set_state(g.first_error);
            else set_state(FN3_OFF);
        }
        if (g.request_kind == FX_Z63_CB_FN3_RESET) {
            g.cfg_valid = 0u;
            g.cfg_enabled = 0u;
            g.action_enabled = 0u;
        }
        goto finish_with_publish;
    }
    goto finish_with_publish;

finish_with_publish:
    g.result = (uint32_t)g.first_error;
    schedule_publish();
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_publish_status(&g.client, api, g.fn3_binding, &g.status));
    if (!g.result) g.result = g.reply.result;
finish_without_publish:
    CO_CALL(g.work_line,
            fx_sdk_z63_callback_ack(&g.client, api, g.callback_binding,
                                    FX_Z63_CB_FN3, g.request_sequence,
                                    (int32_t)g.result));
    g.request_sequence = 0u;
    g.work_line = 0u;
    return 0;
    CO_END()
    return 0;
}

static int main_step(const FxServiceModule *api)
{
    CO_PRE(api);
    CO_START(g.main_line)
    CO_CALL(g.main_line,
            fx_sdk_open(&g.client, api, FX_Z63_CALLBACK_BINDING,
                        FX_Z63_CALLBACK_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 1;
    g.callback_binding = g.reply.value[0];
    CO_CALL(g.main_line,
            fx_sdk_z63_callback_attach(&g.client, api, g.callback_binding,
                                       FX_Z63_CB_FN3));
    if (g.reply.result != FX_OK) return 2;

    for (;;) {
        CO_CALL(g.main_line,
                fx_sdk_z63_callback_poll(&g.client, api, g.callback_binding,
                                         FX_Z63_CB_FN3));
        if (g.reply.result != FX_OK && g.reply.result != FX_EMPTY) return 3;
        if (g.reply.result == FX_OK && g.reply.value[0]) {
            g.request_sequence = (uint32_t)g.reply.value[0];
            g.request_kind = (uint32_t)g.reply.value[1];
            g.work_line = 0u;
            CO_YIELD(g.main_line);
            continue;
        }
        if (g.fn3_opened && g.cfg_ready &&
            api->time_ms >= g.next_settings_ms) {
            g.next_settings_ms = api->time_ms + 250u;
            CO_CALL(g.main_line,
                    fx_sdk_z63_fn3_settings_get(&g.client, api, g.fn3_binding, k_keys));
            if (g.reply.result == FX_OK) {
                uint32_t changed = 0u;
                if (!g.settings_seen) {
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        g.last_settings[g.i] = (uint32_t)g.reply.value[g.i];
                    g.settings_seen = 1u;
                } else {
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        if (g.last_settings[g.i] != (uint32_t)g.reply.value[g.i])
                            changed |= UINT32_C(1) << g.i;
                }
                if (changed) {
                    g.saved_cfg = g.cfg;
                    g.saved_cfg_valid = g.cfg_valid;
                    g.saved_cfg_enabled = g.cfg_enabled;
                    g.saved_state = g.state;
                    g.saved_applied = g.applied;
                    uint32_t values[3];
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        values[g.i] = (changed & (UINT32_C(1) << g.i))
                            ? (uint32_t)g.reply.value[g.i]
                            : (g.cfg_valid ? g.cfg.values[g.i] : 0u);
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        g.pending_settings[g.i] = (uint32_t)g.reply.value[g.i];
                    uint32_t mask = g.cfg_valid ? g.cfg.valid_mask : 0u;
                    mask |= changed;
                    fn3_cfg_build(&g.cfg, 1u, mask, values);
                    g.cfg_valid = 1u;
                    g.cfg_enabled = 1u;
                    CO_CALL(g.main_line,
                            fx_sdk_z63_fn3_cfg_store(&g.client, api, g.fn3_binding,
                                                     &g.cfg, sizeof(g.cfg)));
                    if (g.reply.result == FX_OK) {
                        ++g.save_count;
                        g.save_rc = 0u;
                        g.action_enabled = 1u;
                        set_state(FN3_ON);
                        CO_CALL(g.main_line,
                                fx_sdk_z63_fn3_set_report(&g.client, api,
                                                          g.fn3_binding, 1u, 0u));
                    } else {
                        g.cfg = g.saved_cfg;
                        g.cfg_valid = g.saved_cfg_valid;
                        g.cfg_enabled = g.saved_cfg_enabled;
                        g.state = g.saved_state;
                        g.applied = g.saved_applied;
                        g.save_rc = 1u;
                    }
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        g.last_settings[g.i] = g.pending_settings[g.i];
                    schedule_publish();
                    CO_CALL(g.main_line,
                            fx_sdk_z63_fn3_publish_status(&g.client, api,
                                                          g.fn3_binding, &g.status));
                }
            }
        }
        CO_YIELD(g.main_line);
    }
    CO_END()
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule))
        return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if ((api->capabilities & FX_SDK_BINDING) != FX_SDK_BINDING)
        return 3;
    if (g.request_sequence) return work_step(api);
    return main_step(api);
}
