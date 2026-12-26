#include <assert.h>
#include <string.h>
#include "fxphoto.h"
#define fxh_stopping() 1
#define fxh_open_service(...) FX_CAPABILITY
#define fxh_sleep(...) ((void)0)
#define fxh_wait_ui(...) 0
#define fxh_load(...) 0
#define fxh_save(...) 0
#define fxh_row(...) ((void)0)
#define fxh_rows2(...) ((void)0)
#define fxh_rows_show() 0
#define fxh_presses(...) 0
#define fxh_log_clear() ((void)0)
#define fxh_log_save() ((void)0)
#define fxh_log(...) ((void)0)
#define fxh_num(o, ...) (o)
#define fxh_put(o, ...) (o)
#include "../src/common/fxphoto.c"

static unsigned reads, writes, fail, changed;
uint32_t fxh_ms(void) { return 1u; }
FxResult fxh_call(uint64_t id, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply) {
    (void)id; (void)bytes; (void)reply;
    const FxPhotoRows *r = data;
    if (op == FX_PHOTO_DONE) { changed = ((const FxPhotoDone *)data)->changed; return FX_OK; }
    if (op == FX_PHOTO_WRITE) return ++writes == fail ? FX_STALE : FX_OK;
    assert(op == FX_PHOTO_READ && r->every == 1u);
    ++reads;
    memset((void *)(uintptr_t)r->y, 80, r->rows * r->stride);
    memset((void *)(uintptr_t)r->c, 120, r->rows * r->stride);
    return FX_OK;
}
static uint32_t process(const FxPhotoPicture *p, uint32_t note[2]) {
    (void)p; (void)note;
    for (FxpBand b = {0}; fxp_next(&b);) {}
    return 1u;
}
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
    return 0;
}
