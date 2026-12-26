/* Custom Shutter Sound (快门声) as a portable Fenestra module (shutter.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * WAV files (16 bit PCM, 8-48 kHz, mono or stereo, up to 1.5 s) go in <boot>:\FENESTRA\SHUTTER_SOUND\.
 * On Ports supporting camera.photo.wav_shutter v2 native menu ops (0x2f1/0x2ef), discovered WAV files are
 * appended directly after stock Type A-E inside Nikon's native Shutter Sound Type menu with live preview.
 * Playback mode and status remain accessible under Fenestra > 拍摄辅助 > 快门声:
 *   0  "声音: <file>"     OK cycles stock / custom WAV files
 *   1  "播放方式: ..."    OK cycles playback mode (4=after gap, 3=at once, 1=stock length)
 *   2  "状态: ..."
 * Choice is persisted in <boot>:\FENESTRA\SHUTSND.CFG; SHUTTER.LOG records the last apply.
 */
#include "fxhost.h"
#include "fxdir.h"
#include "port_wav_shutter.h"
#include "wav.h"

#define FILES     WAVS_NATIVE_MAX         /* 5 stock + 13 custom = 18 native rows */
#define SOUND_DIR "SHUTTER_SOUND"
#define CAP_BYTES 288000u                 /* 1.5 s of 48 kHz 16 bit stereo */

static struct host host;
static char files[FILES][FXD_NAME_MAX];
static uint32_t nfiles;
static uint8_t pcm[CAP_BYTES] __attribute__((aligned(64)));
static uint64_t port;
static uint32_t pick;                     /* 0: stock camera sound, 1..nfiles: files[pick - 1] */
static int mode = 4;                      /* 4: after gap, 3: at once, 1: stock length */
static int native_ok = 1;                 /* 0 if running on older Port without native 0x2f1 ops */
static uint32_t last_native_seq;
static FxResult port_said;
static WavsStatus now;

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int same(const char *a, const char *b)
{
    while (*a && *b && lower(*a) == lower(*b)) { ++a; ++b; }
    return !*a && !*b;
}
static int cmp_ascii(const char *a, const char *b)
{
    while (*a && *b) {
        const int ca = lower(*a), cb = lower(*b);
        if (ca != cb) return ca - cb;
        ++a; ++b;
    }
    return lower(*a) - lower(*b);
}
static int is_wav(const char *name)
{
    uint32_t n = 0;
    while (name[n]) ++n;
    return n > 4u && same(name + n - 4u, ".wav");
}

static void list_sounds(void)
{
    fxd_keep = is_wav;
    const int32_t n = fxd_list(SOUND_DIR, FXD_FILES, files, 0, FILES);
    fxd_keep = 0;
    nfiles = n > 0 ? (uint32_t)n : 0u;
    /* Deterministic case-insensitive ASCII order across reboots. */
    for (uint32_t i = 1u; i < nfiles; ++i) {
        char tmp[FXD_NAME_MAX];
        for (uint32_t k = 0u; k < FXD_NAME_MAX; ++k) tmp[k] = files[i][k];
        uint32_t j = i;
        while (j > 0u && cmp_ascii(files[j - 1u], tmp) > 0) {
            for (uint32_t k = 0u; k < FXD_NAME_MAX; ++k) files[j][k] = files[j - 1u][k];
            --j;
        }
        for (uint32_t k = 0u; k < FXD_NAME_MAX; ++k) files[j][k] = tmp[k];
    }
}

/* SHUTSND.CFG: "<mode>s\r\n" or "<mode>s\r\n<file>\r\n" */
static void load_choice(void)
{
    char b[FXD_NAME_MAX + 16u], name[FXD_NAME_MAX];
    const int n = fxh_load("SHUTSND.CFG", b, (uint32_t)sizeof b - 1u);
    if (n <= 0) return;
    b[n] = 0;
    if (b[0] == '1' || b[0] == '3' || b[0] == '4') mode = b[0] - '0';
    int i = 0;
    while (i < n && b[i] != '\n') ++i;
    if (i >= n) return;
    uint32_t k = 0;
    while (++i < n && b[i] != '\r' && b[i] != '\n' && k + 1u < FXD_NAME_MAX) name[k++] = b[i];
    name[k] = 0;
    if (!k) return;
    for (uint32_t j = 0; j < nfiles; ++j) {
        if (same(files[j], name)) {
            pick = j + 1u;
            return;
        }
    }
}

static int save_choice(void)
{
    char b[FXD_NAME_MAX + 8u], *o = b;
    *o++ = (char)('0' + (pick ? mode : 0));
    o = fxh_put(o, "s\r\n");
    if (pick) {
        o = fxh_put(o, files[pick - 1u]);
        o = fxh_put(o, "\r\n");
    }
    return fxh_save("SHUTSND.CFG", b, (uint32_t)(o - b)) == 0;
}

static void query(void)
{
    const FxServiceReply *r;
    if (!port || fxh_call(port, FX_Z63_WAV_OP_QUERY, 0, 0u, &r) != FX_OK || r->bytes < sizeof now) return;
    for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
}

static void sync_native_list(void)
{
    if (!port || !native_ok) return;
    WavsNativeList nl;
    for (uint32_t i = 0u; i < (uint32_t)sizeof nl; ++i) ((uint8_t *)&nl)[i] = 0u;
    nl.count = nfiles <= WAVS_NATIVE_MAX ? nfiles : WAVS_NATIVE_MAX;
    nl.selected = pick <= nl.count ? pick : 0u;
    for (uint32_t i = 0u; i < nl.count; ++i) {
        uint32_t k = 0u;
        while (k + 1u < WAVS_NAME_MAX && files[i][k]) {
            nl.names[i][k] = files[i][k];
            ++k;
        }
        nl.names[i][k] = 0;
    }
    const FxServiceReply *r = 0;
    const FxResult res = fxh_call(port, FX_Z63_WAV_OP_NATIVE_SET_LIST, &nl, (uint32_t)sizeof nl, &r);
    if (res == FX_ARGUMENT) native_ok = 0;
}

static int poll_native(WavsNativeEvent *ev)
{
    const FxServiceReply *r = 0;
    if (!port || !native_ok) return 0;
    const FxResult res = fxh_call(port, FX_Z63_WAV_OP_NATIVE_POLL, 0, 0u, &r);
    if (res == FX_ARGUMENT) {
        native_ok = 0;
        return 0;
    }
    if (res != FX_OK || !r || r->bytes < sizeof(*ev)) return 0;
    for (uint32_t i = 0u; i < sizeof(*ev); ++i) ((uint8_t *)ev)[i] = r->data[i];
    return 1;
}

/* Gives the chosen file to the Port: bytes on success, 0 for stock sound, or negative error (wav.h). */
static int64_t apply(void)
{
    const FxServiceReply *r;
    int64_t n = 0;
    port_said = FX_OK;
    if (!port) return 0;
    if (pick) {
        static char path[sizeof(SOUND_DIR) + 2u + FXD_NAME_MAX];
        (void)fxh_put(fxh_put(path, SOUND_DIR "/"), files[pick - 1u]);
        n = wav_load(&host, path, pcm, CAP_BYTES);
    }
    if (n > 0) {
        const FxZ63WavPublish q = {
            .module_address = (uintptr_t)pcm,
            .preset = 1u,
            .sample_rate_hz = 48000u,
            .channels = 2u,
            .bytes_per_frame = 4u,
            .frame_count = (uint32_t)n / 4u,
            .duration_ms_floor = (uint32_t)n / 192u,
            .pcm_bytes = (uint32_t)n,
            .reserved = mode == 4 ? WAVS_AFTER_GAP : mode == 3 ? WAVS_AT_ONCE : WAVS_STOCK_LENGTH
        };
        port_said = fxh_call(port, FX_Z63_WAV_OP_PUBLISH, &q, (uint32_t)sizeof q, &r);
    } else {
        port_said = fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, &r);
    }
    query();
    fxh_log_clear();
    fxh_log("SHUTTER 0.3.0\r\nfile "); fxh_log(pick ? files[pick - 1u] : "-"); fxh_log("\r\n");
    fxh_log_num("mode ", (uint64_t)mode);
    if (n >= 0) fxh_log_num("bytes ", (uint64_t)n);
    else fxh_log_num("file error ", (uint64_t)-n);
    fxh_log_num("port ", (uint64_t)port_said);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("requests ", now.requests);
    fxh_log_num("replaced ", now.replaced);
    fxh_log_num("left ", now.left);
    fxh_log_num("native_ok ", (uint64_t)native_ok);
    fxh_log_save();
    return n;
}

static void show_choice(void)
{
    if (!pick) fxh_row(0, "声音: 关闭 (机身声音)");
    else fxh_rows2(0, "声音: ", files[pick - 1u]);
    fxh_row(1, mode == 4 ? "播放方式: 间隔后完整播放"
             : mode == 3 ? "播放方式: 立即完整播放"
                         : "播放方式: 仅机身声音长度");
}

static void show_state(int64_t loaded)
{
    char line[64], *o = line;
    if (!port) fxh_row(2, "状态: 需要新版 Port");
    else if (port_said == FX_BUDGET) fxh_row(2, "状态: 音频内存不可用");
    else if (port_said != FX_OK && now.reason == WAVS_TAKEN) fxh_row(2, "状态: 已被占用, 未安装");
    else if (port_said != FX_OK) {
        o = fxh_put(o, "状态: 安装失败 ");
        (void)fxh_num(o, (uint64_t)port_said);
        fxh_row(2, line);
    }
    else if (!pick) fxh_row(2, "状态: 使用机身声音");
    else if (loaded > 0) {
        o = fxh_put(o, "状态: 已加载 ");
        o = fxh_num(o, (uint64_t)loaded / 1024u);
        (void)fxh_put(o, " KB");
        fxh_row(2, line);
    }
    else if (loaded == -3) fxh_row(2, "状态: 需 16位 PCM WAV");
    else {
        o = fxh_put(o, "状态: 读取失败 ");
        (void)fxh_num(o, (uint64_t)-loaded);
        fxh_row(2, line);
    }
}

static void body(void)
{
    fxh_fill_host(&host);
    if (!fxh_wait_ui(180000u)) return;
    list_sounds();
    load_choice();
    (void)fxh_open_service(FX_Z63_WAV_SHUTTER_BINDING, WAVS_VERSION, &port);
    int64_t init_n = apply();
    if (pick && (init_n <= 0 || port_said != FX_OK)) {
        pick = 0u;
    }
    sync_native_list();
    WavsNativeEvent ev;
    if (poll_native(&ev)) last_native_seq = ev.seq;
    show_choice();
    show_state(init_n);
    (void)fxh_rows_show();

    uint32_t seen[2] = {fxh_presses(0), fxh_presses(1)}, pressed_at = 0, pending = 0;
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        if (port && native_ok && poll_native(&ev) && ev.seq != last_native_seq) {
            last_native_seq = ev.seq;
            pending = 0u;
            pick = ev.selected <= nfiles ? ev.selected : 0u;
            const int64_t n = apply();
            const FxServiceReply *r = 0;
            if (pick && n > 0 && port_said == FX_OK) {
                (void)fxh_call(port, FX_Z63_WAV_OP_PREVIEW, 0, 0u, &r);
            } else if (pick && (n <= 0 || port_said != FX_OK)) {
                pick = 0u;
                (void)fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, &r);
                sync_native_list();
            }
            const int saved = save_choice();
            show_choice();
            if (saved) show_state(n);
            else fxh_row(2, "状态: 设置未保存");
        }
        const uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
        if (p0 != seen[0] || p1 != seen[1]) {
            if (p0 != seen[0]) {
                if (!pending) list_sounds();
                pick = (pick + (p0 - seen[0])) % (nfiles + 1u);
            }
            for (uint32_t k = p1 - seen[1]; k; --k) mode = mode == 4 ? 3 : mode == 3 ? 1 : 4;
            seen[0] = p0; seen[1] = p1;
            pending = 1u; pressed_at = fxh_ms();
            show_choice();
            if (port) fxh_row(2, "状态: 稍后自动应用");
            fxh_sleep(0u);
        } else if (pending && fxh_ms() - pressed_at >= 1200u) {
            pending = 0u;
            const int saved = save_choice();
            const int64_t n = apply();
            sync_native_list();
            if (saved || !port) show_state(n);
            else fxh_row(2, "状态: 设置未保存");
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {
        .id = "shutter",
        .body = body,
        .rows = 3u,
        .status_rows = 1u << 2,
        .place = FXH_PLACE_ASSIST,
        .title = "快门声",
        .title_en = "Shutter sound"
    };
    return fxh_entry(base, &c);
}
