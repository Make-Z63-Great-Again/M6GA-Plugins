/* Custom Shutter Sound (快门声) as a portable Fenestra module (shutter.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * WAV files (16 bit PCM, 8-48 kHz, mono or stereo, up to 1.5 s) go in A:\FENESTRA\SOUNDS\. This module lists them, reads the
 * chosen one and hands its samples to the Port, which plays them instead of the camera's sound
 * (include/port_wav_shutter.h). Rows:
 *   0  "声音: <file>"     OK picks the next file (or the camera's sound); applied once the presses stop
 *   1  "播放方式: ..."      OK picks the next way to play it
 *   2  "状态: ..."
 * The choice is saved in A:\FENESTRA\SHUTSND.CFG and loaded at every power-on. SHUTTER.LOG tells about the last load.
 */
#include "fxhost.h"
#include "fxdir.h"
#include "port_wav_shutter.h"
#include "wav.h"

#define FILES     16u
#define CAP_BYTES 288000u                 /* 1.5 s of 48 kHz 16 bit stereo */

static struct host host;
static char files[FILES][FXD_NAME_MAX];
static uint32_t nfiles;
static uint8_t pcm[CAP_BYTES] __attribute__((aligned(64)));
static uint64_t port;
static WavsStatus now;
static FxResult port_said;                /* to the last PUBLISH or CLEAR */

/* 0 = the camera's sound, 1..nfiles = files[pick - 1]; mode as the digit in SHUTSND.CFG */
static uint32_t pick;
static int mode = 4;                      /* 4 whole after the gap, 3 whole from the first moment, 1 stock length */

static int is_wav(const char *s)
{
    uint32_t n = 0; while (s[n]) ++n;
    return n > 4 && s[n - 4] == '.' && (s[n - 3] | 32) == 'w' && (s[n - 2] | 32) == 'a' && (s[n - 1] | 32) == 'v';
}
static int same(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) return 0;
        if (!x) return 1;
    }
}
/* the files on the card now; the chosen one stays chosen while it is there */
static void list_sounds(void)
{
    static char all[32][FXD_NAME_MAX], chosen[FXD_NAME_MAX];
    chosen[0] = 0;
    if (pick) for (uint32_t k = 0; k < FXD_NAME_MAX; ++k) chosen[k] = files[pick - 1u][k];
    const int32_t n = fxd_list("A:\\FENESTRA\\SOUNDS", FXD_FILES, all, 0, 32u);
    nfiles = pick = 0;
    for (int32_t i = 0; i < n && nfiles < FILES; ++i) {
        if (!is_wav(all[i])) continue;
        for (uint32_t k = 0; k < FXD_NAME_MAX; ++k) files[nfiles][k] = all[i][k];
        ++nfiles;
        if (chosen[0] && same(files[nfiles - 1u], chosen)) pick = nfiles;
    }
}

/* SHUTSND.CFG: the mode digit and a letter, on the second line the file's name */
static void load_choice(void)
{
    char b[96];
    const int n = fxh_load("SHUTSND.CFG", b, sizeof b - 1u);
    if (n < 1 || b[0] < '1' || b[0] > '4') return;
    b[n] = 0;
    int i = 1;
    while (i < n && b[i] != '\r' && b[i] != '\n') ++i;
    while (i < n && (b[i] == '\r' || b[i] == '\n')) ++i;
    char *name = b + i;
    while (i < n && b[i] != '\r' && b[i] != '\n') ++i;
    b[i] = 0;
    if (!*name) return;
    mode = b[0] == '3' || b[0] == '1' ? b[0] - '0' : 4;
    for (uint32_t k = 0; k < nfiles; ++k) if (same(files[k], name)) pick = k + 1u;
}
static int save_choice(void)
{
    char b[FXD_NAME_MAX + 8u], *o = b;
    *o++ = (char)('0' + (pick ? mode : 0));
    o = fxh_put(o, "s\r\n");
    if (pick) { o = fxh_put(o, files[pick - 1u]); o = fxh_put(o, "\r\n"); }
    return fxh_save("SHUTSND.CFG", b, (uint32_t)(o - b)) == 0;
}

static void query(void)
{
    const FxServiceReply *r;
    if (!port || fxh_call(port, FX_Z63_WAV_OP_QUERY, 0, 0u, &r) != FX_OK || r->bytes < sizeof now) return;
    for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
}

/* gives the chosen file to the Port: its size in bytes, 0 for the camera's sound, or why not (wav.h) */
static int64_t apply(void)
{
    const FxServiceReply *r;
    int64_t n = 0;
    port_said = FX_OK;
    if (!port) return 0;
    if (pick) {
        static char path[8u + FXD_NAME_MAX];
        (void)fxh_put(fxh_put(path, "SOUNDS/"), files[pick - 1u]);
        n = wav_load(&host, path, pcm, CAP_BYTES);
    }
    if (n > 0) {
        const FxZ63WavPublish q = {
            .module_address = (uintptr_t)pcm, .preset = 1u, .sample_rate_hz = 48000u, .channels = 2u, .bytes_per_frame = 4u,
            .frame_count = (uint32_t)n / 4u, .duration_ms_floor = (uint32_t)n / 192u, .pcm_bytes = (uint32_t)n,
            .reserved = mode == 4 ? WAVS_AFTER_GAP : mode == 3 ? WAVS_AT_ONCE : WAVS_STOCK_LENGTH};
        port_said = fxh_call(port, FX_Z63_WAV_OP_PUBLISH, &q, (uint32_t)sizeof q, &r);
    } else port_said = fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, &r);
    query();
    fxh_log_clear();
    fxh_log("SHUTTER 0.2.0\r\nfile "); fxh_log(pick ? files[pick - 1u] : "-"); fxh_log("\r\n");
    fxh_log_num("mode ", (uint64_t)mode);
    if (n >= 0) fxh_log_num("bytes ", (uint64_t)n); else fxh_log_num("file error ", (uint64_t)-n);
    fxh_log_num("port ", (uint64_t)port_said);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("requests ", now.requests);
    fxh_log_num("replaced ", now.replaced);
    fxh_log_num("left ", now.left);
    fxh_log_save();
    return n;
}

static void show_choice(void)
{
    if (!pick) fxh_row(0, "声音: 关闭 (机身声音)");
    else fxh_rows2(0, "声音: ", files[pick - 1u]);
    fxh_row(1, mode == 4 ? "播放方式: 间隔后完整播放" : mode == 3 ? "播放方式: 立即完整播放" : "播放方式: 仅机身声音长度");
}
static void show_state(int64_t loaded)
{
    char line[64], *o = line;
    if (!port) fxh_row(2, "状态: 需要新版 Port");
    else if (port_said == FX_BUDGET) fxh_row(2, "状态: 音频内存不可用");
    else if (port_said != FX_OK && now.reason == WAVS_TAKEN) fxh_row(2, "状态: 已被占用, 未安装");
    else if (port_said != FX_OK) { o = fxh_put(o, "状态: 安装失败 "); (void)fxh_num(o, (uint64_t)port_said); fxh_row(2, line); }
    else if (!pick) fxh_row(2, "状态: 使用机身声音");
    else if (loaded > 0) { o = fxh_put(o, "状态: 已加载 "); o = fxh_num(o, (uint64_t)loaded / 1024u); (void)fxh_put(o, " KB"); fxh_row(2, line); }
    else if (loaded == -3) fxh_row(2, "状态: 需 16位 PCM WAV");
    else { o = fxh_put(o, "状态: 读取失败 "); (void)fxh_num(o, (uint64_t)-loaded); fxh_row(2, line); }
}

static void body(void)
{
    fxh_fill_host(&host);
    if (!fxh_wait_ui(180000u)) return;
    list_sounds();
    load_choice();
    (void)fxh_open_service(FX_Z63_WAV_SHUTTER_BINDING, WAVS_VERSION, &port);
    show_choice();
    show_state(apply());
    (void)fxh_rows_show();
    uint32_t seen[2] = {fxh_presses(0), fxh_presses(1)}, pressed_at = 0, pending = 0;
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        const uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
        if (p0 != seen[0] || p1 != seen[1]) {
            if (p0 != seen[0]) {
                if (!pending) list_sounds();                 /* files may have come or gone */
                pick = (pick + (p0 - seen[0])) % (nfiles + 1u);
            }
            for (uint32_t k = p1 - seen[1]; k; --k) mode = mode == 4 ? 3 : mode == 3 ? 1 : 4;
            seen[0] = p0; seen[1] = p1;
            pending = 1; pressed_at = fxh_ms();
            show_choice();
            if (port) fxh_row(2, "状态: 稍后自动应用");
            fxh_sleep(0u);
        } else if (pending && fxh_ms() - pressed_at >= 1200u) {
            pending = 0;
            const int saved = save_choice();
            const int64_t n = apply();
            if (saved || !port) show_state(n);
            else fxh_row(2, "状态: 设置未保存");
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "shutter", .body = body, .rows = 3u, .status_rows = 1u << 2, .place = FXH_PLACE_PHOTO,
                                .title = "快门声", .title_en = "Shutter sound"};
    return fxh_entry(base, &c);
}
