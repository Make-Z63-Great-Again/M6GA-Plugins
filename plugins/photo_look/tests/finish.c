#include <assert.h>
#include <string.h>
#include "fxphoto.h"
static unsigned stopping, stop_on_take, stop_on_read, stop_before_write, stop_after_write, applies, unregisters;
#define fxh_stopping() stopping
#define fxh_gate_enabled() 1
#define fxh_open_service(...) FX_CAPABILITY
#define fxh_sleep(...) ((void)0)
#define fxh_wait_ui(...) 1
#define fxh_load(...) 0
#define fxh_save(...) 0
#define fxh_row(...) ((void)0)
#define fxh_rows2(...) ((void)0)
#define fxh_rows_show() 0
#define fxh_presses(...) stopping
#define fxh_log_clear() ((void)0)
#define fxh_log_save() ((void)0)
#define fxh_log(...) ((void)0)
#define fxh_num(o, ...) (o)
#define fxh_put(o, ...) (o)
#include "../src/common/fxphoto.c"

static unsigned reads, writes, fail, changed, offers, completions, busy;
static FxPhotoPicture offered;
uint32_t fxh_ms(void) { return 1u; }
FxResult fxh_call(uint64_t id, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply) {
    (void)id; (void)bytes;
    const FxPhotoRows *r = data;
    if (op == FX_PHOTO_TAKE) {
        static FxServiceReply a;
        if (!offers) return FX_BUSY;
        --offers;
        memcpy(a.data, &offered, sizeof offered);
        a.bytes = sizeof offered;
        *reply = &a;
        if (stop_on_take) stopping = 1u;
        return FX_OK;
    }
    if (op == FX_PHOTO_DONE) {
        const FxPhotoDone *d = data;
        assert(d->lease == now.lease);
        changed = d->changed;
        ++completions;
        if (busy) { --busy; return FX_BUSY; }
        return FX_OK;
    }
    if (op == FX_PHOTO_UNREGISTER) {
        assert(stopping && !last_cut);
        assert(changed ? wrote == now.height : wrote == 0u);
        ++unregisters;
        return FX_OK;
    }
    if (op == FX_PHOTO_WRITE) {
        if (++writes == stop_after_write) stopping = 1u;
        return writes == fail ? FX_STALE : FX_OK;
    }
    assert(op == FX_PHOTO_READ && r->every == 1u);
    ++reads;
    if (stop_on_read) stopping = 1u;
    memset((void *)(uintptr_t)r->y, 80, r->rows * r->stride);
    memset((void *)(uintptr_t)r->c, 120, r->rows * r->stride);
    return FX_OK;
}
static uint32_t process(const FxPhotoPicture *p, uint32_t note[2]) {
    (void)p; (void)note;
    for (FxpBand b = {0}; fxp_next(&b);) {
        assert(!stop_on_read);
        if (stop_before_write) stopping = 1u;
    }
    return 1u;
}
static int apply(void) { ++applies; return 1; }
static int on(void) { return 1; }
static uint32_t choices(uint32_t row) { (void)row; return 2u; }
int main(void) {
    uint8_t window[2 * 32 * 16];
    FxpModule mod = {.window=window, .window_bytes=sizeof window, .work=process};
    m = &mod;
    now = (FxPhotoPicture){.width=16u, .height=65u, .lease=1u};
    on_picture();
    assert(reads == 3u && writes == 3u && done == 1u && changed && samples == 2u);
    assert(shots[0].luma == 800u && shots[0].cb == 1200u && shots[0].cr == 1200u);
    fail = 5u;
    on_picture();
    assert(writes == 5u && last_cut == 2u && done == 1u && !shots[1].changed && changed);
    fail = 6u;
    on_picture();
    assert(last_cut == 1u && done == 1u && !changed);

    /* An unacknowledged DONE leaves the same lease available to TAKE. */
    registered = FX_OK;
    offered = (FxPhotoPicture){.width=16u, .height=65u, .lease=2u, .sequence=7u};
    completions = 0u;
    busy = 1u;
    offers = 2u;
    pictures();
    assert(completions == 2u && changed && writes == 9u && seen == 4u);
    ++offered.lease;
    offers = 1u;
    pictures();
    assert(completions == 3u && changed && writes == 12u && seen == 5u);

    /* No row made it through: another TAKE must still be allowed to process the picture. */
    ++offered.sequence;
    fail = writes + 1u;
    busy = 1u;
    offers = 2u;
    pictures();
    assert(completions == 5u && changed && writes == 16u && wrote == offered.height);

    /* A partial write cannot be applied twice either, even across polls. */
    ++offered.lease;
    fail = writes + 2u;
    busy = 2u;
    offers = 3u;
    pictures();
    pictures();
    assert(completions == 8u && changed && writes == 18u && wrote == 32u && last_cut == 2u);
    ++offered.lease;
    offered.width = 17u;
    offers = 1u;
    pictures();
    assert(completions == 9u && !changed && writes == 18u);
    offered.lease = 0u;
    offered.refused = FX_PHOTO_FORMAT;
    offers = 1u;
    pictures();
    assert(completions == 9u && refused == FX_PHOTO_FORMAT && writes == 18u);

    /* STOP and a pending menu press during the first WRITE: finish the frame, then leave. */
    mod.on = on; mod.apply = apply; mod.count = choices; mod.rows = 1u;
    finish_service = 1u;
    offered = (FxPhotoPicture){.width=16u, .height=65u, .lease=9u, .sequence=10u};
    offers = 2u;
    stop_after_write = writes + 1u;
    fxp_main(&mod);
    assert(stopping && offers == 1u && completions == 10u && writes == 21u && !last_cut);
    assert(changed && wrote == offered.height);
    assert(applies == 1u && registered == FX_CAPABILITY && unregisters == 1u);

    /* A bounded STOP before the first WRITE must return an untouched lease. */
    const unsigned prior_reads = reads, prior_done = done;
    stopping = 0u;
    stop_on_take = 1u;
    registered = FX_OK;
    ++offered.lease;
    offers = 2u;
    fxp_main(&mod);
    assert(stopping && offers == 1u && completions == 11u && reads == prior_reads && writes == 21u);
    assert(!changed && !last_cut && done == prior_done);
    assert(applies == 2u && registered == FX_CAPABILITY && unregisters == 2u);
    stop_on_take = 0u;
    for (unsigned i = 0u; i < 2u; ++i) {
        stopping = 0u;
        stop_on_read = !i;
        stop_before_write = i;
        registered = FX_OK;
        ++offered.lease;
        offers = 2u;
        fxp_main(&mod);
        assert(stopping && offers == 1u && completions == 12u + i && reads == prior_reads + 1u + i);
        assert(writes == 21u && !changed && !last_cut && done == prior_done);
        assert(applies == 3u + i && registered == FX_CAPABILITY && unregisters == 3u + i);
    }
    return 0;
}
