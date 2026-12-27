/* Drive one native selection or one debounced OK through the actual menu loop. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "module.c"

static uint32_t tick, native, clears, saves, previews, selected, scan_error;
static uint32_t seq, cancel_during_read, publishes, empty_dir;
static int64_t decoded;
static FxResult publish;
static char status[128];
int (*fxd_keep)(const char *);
int32_t fxd_list(const char *dir, uint32_t want, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap)
{
    (void)dir; (void)want; (void)sizes; (void)cap;
    if (tick && scan_error) return -1;
    if (empty_dir) return 0;
    strcpy(names[0], "CLICK.WAV");
    return 1;
}
int64_t wav_load(const struct host *h, const char *path, uint8_t *out, uint32_t cap)
{
    (void)h; (void)out; (void)cap;
    assert(!strcmp(path, "SHUTTER_SOUND/CLICK.WAV"));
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
    else if (op == FX_Z63_WAV_OP_PUBLISH) { ++publishes; return publish; }
    else if (op == FX_Z63_WAV_OP_QUERY) r.bytes = sizeof(WavsStatus);
    else assert(0);
    return FX_OK;
}
int fxh_entry(const FxModuleServices *b, const FxhConfig *c) { (void)b; c->body(); return 0; }
void fxh_fill_host(struct host *h) { (void)h; }
int fxh_wait_ui(uint32_t ms) { (void)ms; return 1; }
int fxh_stopping(void) { return tick >= 14u; }
void fxh_sleep(uint32_t ms) { if (ms) ++tick; }
uint32_t fxh_ms(void) { return tick * 100u; }
uint32_t fxh_presses(uint32_t row) { return !native && !row && tick; }
int fxh_gate_enabled(void) { return 1; }
int fxh_rows_show(void) { return 1; }
void fxh_row(uint32_t row, const char *s) { if (row == 2u) strcpy(status, s); }
void fxh_rows2(uint32_t row, const char *a, const char *b) { (void)row; (void)a; (void)b; }
void fxh_log_clear(void) {}
void fxh_log(const char *s) { (void)s; }
void fxh_log_num(const char *s, uint64_t v) { (void)s; (void)v; }
void fxh_log_save(void) {}
char *fxh_put(char *o, const char *s) { return strcpy(o, s) + strlen(s); }
char *fxh_num(char *o, uint64_t v) { return o + sprintf(o, "%llu", (unsigned long long)v); }
int fxh_load(const char *path, void *buf, uint32_t cap) { (void)path; (void)buf; (void)cap; return -1; }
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
    for (native = 0u; native <= 1u; ++native) {
        for (int scenario = 0; scenario < 3; ++scenario) {
            tick = clears = saves = previews = pick = last_native_seq = seq = publishes = 0u;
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
    tick = pick = saves = previews = seq = publishes = 0u;
    mode = 3;
    body();
    assert(!publishes && !previews && saves == 1u && !pick && !selected);

    native = tick = pick = saves = clears = cancel_during_read = 0u;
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
    return 0;
}
