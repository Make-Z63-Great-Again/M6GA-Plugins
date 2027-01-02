/* Drive one native selection or one debounced OK through the actual menu loop. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "module.c"

static uint32_t tick, native, clears, saves, previews, selected, scan_error;
static uint32_t seq, cancel_during_read, empty_dir, restore, fills, publishes;
static int both;
static int filter_regression;
enum { REOPEN = 1, STOCK_OFF, MISSING, REMOVED, INVALID, CUSTOM_OFF };
static int cycle;
static int64_t decoded;
static FxResult publish;
static char status[128];
int (*fxd_keep)(const char *);
int32_t fxd_list(const char *dir, uint32_t want, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap)
{
    (void)want; (void)sizes;
    assert(cap && (!strcmp(dir, "SHUTSND") || !strcmp(dir, "SHUTTER_SOUND")));
    if (filter_regression) {
        static const char *const short_names[] = {"._HAJIMI.WAV", ".hidden.wav", "CLICK.WAV", "bad.WAV.tmp"};
        static const char *const old_names[] = {"._OLD.WAV", "Legacy.wAv"};
        const char *const *list = !strcmp(dir, "SHUTSND") ? short_names : old_names;
        const uint32_t total = !strcmp(dir, "SHUTSND") ? 4u : 2u;
        uint32_t out = 0u;
        for (uint32_t i = 0u; i < total; ++i)
            if (!fxd_keep || fxd_keep(list[i])) strcpy(names[out++], list[i]);
        return (int32_t)out;
    }
    if (tick && scan_error) return -1;
    if (empty_dir) return 0;
    if (both) {
        assert(cap >= 2u);
        if (!strcmp(dir, "SHUTSND")) { strcpy(names[0], "CLICK.WAV"); return 1; }
        if (both == 2) return -1;
        strcpy(names[0], "click.wav");
        strcpy(names[1], "A.WAV");
        return 2;
    }
    if (!strcmp(dir, "SHUTSND") != (restore != 0u)) return 0;
    strcpy(names[0], "CLICK.WAV");
    return 1;
}
int64_t wav_load(const struct host *h, const char *path, uint8_t *out, uint32_t cap)
{
    assert(h->autorun && out == pcm && cap == 288000u);
    if (empty_dir) return -1;
    assert(!strcmp(path, restore || (both && pick == 2u) ? "SHUTSND/CLICK.WAV" :
                       both ? "SHUTTER_SOUND/A.WAV" : "SHUTTER_SOUND/CLICK.WAV"));
    if (cancel_during_read) { selected = 0u; ++seq; }
    return decoded;
}
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding)
{
    assert(!strcmp(name, FX_Z63_WAV_SHUTTER_BINDING) && version == WAVS_VERSION);
    *binding = 1u;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    static FxServiceReply r;
    assert(binding == 1u);
    r = (FxServiceReply){0};
    if (reply) *reply = &r;
    if (op == FX_Z63_WAV_OP_NATIVE_POLL) {
        WavsNativeEvent event = {seq, selected, 1u, 0u};
        memcpy(r.data, &event, sizeof event);
        r.bytes = sizeof event;
    } else if (op == FX_Z63_WAV_OP_NATIVE_SET_LIST) {
        assert(bytes == sizeof(WavsNativeList));
        selected = ((const WavsNativeList *)data)->selected;
        /* Select the first WAV as soon as the list appears, before the next poll. */
        if (native && !seq) { selected = 1u; ++seq; }
        r.value[0] = 1u;
    } else if (op == FX_Z63_WAV_OP_PREVIEW) ++previews;
    else if (op == FX_Z63_WAV_OP_CLEAR) ++clears;
    else if (op == FX_Z63_WAV_OP_PUBLISH) {
        const FxZ63WavPublish *p = data;
        assert(bytes == sizeof *p && p->module_address == (uintptr_t)pcm);
        assert(p->pcm_bytes == decoded && p->frame_count * 4u == p->pcm_bytes);
        if (restore) assert((!tick || (cycle && tick == 4u)) &&
                            p->duration_ms_floor == 1500u && p->reserved == WAVS_AT_ONCE);
        ++publishes;
        return publish;
    }
    else if (op == FX_Z63_WAV_OP_QUERY) r.bytes = sizeof(WavsStatus);
    else assert(0);
    return FX_OK;
}
int fxh_entry(const FxModuleServices *b, const FxhConfig *c) { (void)b; c->body(); return 0; }
void fxh_fill_host(struct host *h) { h->autorun = 1; ++fills; }
int fxh_wait_ui(uint32_t ms) { (void)ms; return 1; }
int fxh_stopping(void) { return tick >= 14u; }
void fxh_sleep(uint32_t ms)
{
    if (!ms) return;
    ++tick;
    if (tick == 3u && cycle == STOCK_OFF) { selected = 0u; ++seq; }
    if (tick == 4u && cycle) {
        assert(!selected && clears);
        if (cycle == MISSING) { empty_dir = 0u; both = 1; }
        if (cycle == REMOVED) empty_dir = 1u;
        if (cycle == INVALID) { both = 1; decoded = -3; }
    }
}
uint32_t fxh_ms(void) { return tick * 100u; }
uint32_t fxh_presses(uint32_t row) { return !restore && !native && !row && tick; }
int fxh_gate_enabled(void) { return !cycle || tick != 3u; }
int fxh_rows_show(void) { assert(fills == (restore && !empty_dir) && publishes == fills); return 1; }
void fxh_row(uint32_t row, const char *s) { if (row == 2u) strcpy(status, s); }
void fxh_rows2(uint32_t row, const char *a, const char *b) { (void)row; (void)a; (void)b; }
void fxh_log_clear(void) {}
void fxh_log(const char *s) { (void)s; }
void fxh_log_num(const char *s, uint64_t v) { (void)s; (void)v; }
void fxh_log_save(void) {}
char *fxh_put(char *o, const char *s) { return strcpy(o, s) + strlen(s); }
char *fxh_num(char *o, uint64_t v) { return o + sprintf(o, "%llu", (unsigned long long)v); }
int fxh_load(const char *path, void *buf, uint32_t cap)
{
    if (!restore) return -1;
    const char cfg[] = "3s\r\nCLICK.WAV\r\n";
    assert(!strcmp(path, "SHUTSND.CFG") && cap >= sizeof cfg - 1u);
    memcpy(buf, cfg, sizeof cfg - 1u);
    return sizeof cfg - 1u;
}
int fxh_save(const char *path, const void *buf, uint32_t len)
{
    assert(!strcmp(path, "SHUTSND.CFG"));
    if (pick) assert(len == 15u && !memcmp(buf, "4s\r\nCLICK.WAV\r\n", len));
    else assert(len == 4u && !memcmp(buf, "3s\r\n", len));
    ++saves;
    return 0;
}

int main(void)
{
    restore = 1u;
    decoded = 288000;
    publish = FX_OK;
    body();
    assert(selected == 1u && publishes == 1u && !clears && !saves && !previews);
    /* Mac resource forks and dotfiles are ignored, while mixed-case WAV files
       remain selectable and the restored basename uses the short directory. */
    filter_regression = 1;
    tick = fills = publishes = seq = selected = 0u;
    restore = 1u;
    body();
    assert(nfiles == 2u && !strcmp(files[0], "CLICK.WAV") &&
           !strcmp(files[1], "Legacy.wAv") && selected == 1u && publishes == 1u);
    filter_regression = 0;
    restore = 0u;
    mode = 4;
    for (native = 0u; native <= 1u; ++native) {
        for (int scenario = 0; scenario < 3; ++scenario) {
            fills = publishes = seq = 0u;
            tick = clears = saves = previews = pick = last_native_seq = 0u;
            decoded = scenario == 0 ? -3 : 1920;
            publish = scenario == 1 ? FX_BUDGET : FX_OK;
            body();
            if (scenario == 2) {
                assert(publishes == 1u && saves == 1u && previews == native && clears == 1u);
                assert(!strcmp(status, "状态: 已加载 1 KB"));
            } else {
                assert(!saves && !previews && !selected && clears == 2u);
                assert(!strcmp(status, scenario ? "状态: 音频内存不可用" : "状态: 需 16位 PCM WAV"));
            }
        }
    }
    /* A stock selection during WAV I/O cancels the outstanding custom choice. */
    native = cancel_during_read = 1u;
    tick = pick = saves = previews = seq = fills = publishes = 0u;
    mode = 3;
    body();
    assert(!publishes && !previews && saves == 1u && !pick && !selected);

    native = tick = pick = saves = clears = cancel_during_read = fills = publishes = 0u;
    scan_error = 1u;
    body();
    assert(!saves && clears == 1u && nfiles == 1u);
    assert(!strcmp(status, "状态: 目录读取失败"));
    tick = scan_error = publishes = 0u;
    empty_dir = 1u;
    body();
    assert(!nfiles && !saves && !publishes);
    assert(!strcmp(status, "状态: 未找到 WAV 文件"));
    mode = 3;
    assert(save_choice());
    empty_dir = 0u;
    both = 1;
    assert(list_sounds() && nfiles == 2u);
    pick = 1u;
    apply_choice(0, 0);
    both = 2;
    assert(!list_sounds() && nfiles == 2u);
    pick = 2u;
    apply_choice(0, 0);

    for (cycle = REOPEN; cycle <= CUSTOM_OFF; ++cycle) {
        tick = pick = seq = selected = saves = clears = previews = fills = publishes = 0u;
        both = 0;
        empty_dir = cycle == MISSING;
        native = cycle == CUSTOM_OFF;
        restore = !native;
        mode = 4;
        decoded = 288000;
        body();
        assert(previews == native);
        if (cycle == CUSTOM_OFF) assert(selected == 1u && publishes == 2u && saves == 1u);
        if (cycle == REOPEN) assert(selected == 1u && publishes == 2u && !saves);
        if (cycle == STOCK_OFF) assert(!selected && !pick && publishes == 1u && saves == 1u);
        if (cycle == MISSING) assert(selected == 2u && nfiles == 2u && publishes == 1u && !saves);
        if (cycle == REMOVED) assert(!selected && !pick && !nfiles && publishes == 1u && !saves);
        if (cycle == INVALID) assert(!selected && !pick && fills == 2u && publishes == 1u && !saves);
    }
    return 0;
}
