/* Custom Shutter Sound (快门声) as a portable Fenestra module (shutter.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * WAV files (16 bit PCM, 8-48 kHz, mono or stereo, up to 1.5 s) go in <boot>:\FENESTRA\SHUTSND\.
 * On Ports supporting camera.photo.wav_shutter v2 native menu ops (0x2f1/0x2ef), discovered WAV files are
 * appended directly after stock Type A-E inside Nikon's native Shutter Sound Type menu with live preview.
 * Playback mode and status are under 相机声音 > 快门声:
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
#define SOUND_DIR "SHUTSND"
#define OLD_DIR   "SHUTTER_SOUND"
#define CAP_BYTES 288000u                 /* 1.5 s of 48 kHz 16 bit stereo */

static char files[FILES][FXD_NAME_MAX];
static uint8_t legacy[FILES];
static uint32_t nfiles;
static uint8_t pcm[CAP_BYTES] __attribute__((aligned(64)));
static uint64_t port;
static uint32_t pick;                     /* 0: stock camera sound, 1..nfiles: files[pick - 1] */
static char chosen[FXD_NAME_MAX];          /* A rescan may reorder the rows or lose the file. */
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
    if (!name || name[0] == '.') return 0;
    uint32_t n = 0;
    while (name[n]) ++n;
    return n > 4u && same(name + n - 4u, ".wav");
}

static int list_sounds(void)
{
    char names[2u * FILES][FXD_NAME_MAX];
    fxd_keep = is_wav;
    const int32_t n = fxd_list(SOUND_DIR, FXD_FILES, names, 0, FILES);
    const int32_t old = n >= 0 && n < (int32_t)FILES ? fxd_list(OLD_DIR, FXD_FILES, names + n, 0, FILES) : 0;
    fxd_keep = 0;
    if (n < 0 || old < 0) return 0;  /* a partial scan must not replace the live list */
    /* The saved choice is a basename. Prefer the short directory for duplicate names. */
    nfiles = 0u;
    for (int32_t i = 0; i < n + old && nfiles < FILES; ++i) {
        uint32_t pos = 0u;
        while (pos < nfiles && cmp_ascii(files[pos], names[i]) < 0) ++pos;
        if (pos < nfiles && same(files[pos], names[i])) continue;
        for (uint32_t j = nfiles; j > pos; --j) {
            (void)fxh_put(files[j], files[j - 1u]);
            legacy[j] = legacy[j - 1u];
        }
        (void)fxh_put(files[pos], names[i]);
        legacy[pos] = i >= n;
        ++nfiles;
    }
    return 1;
}

/* SHUTSND.CFG: "<mode>s\r\n" or "<mode>s\r\n<file>\r\n" */
static void load_choice(void)
{
    chosen[0] = 0;
    char b[FXD_NAME_MAX + 16u];
    const int n = fxh_load("SHUTSND.CFG", b, (uint32_t)sizeof b - 1u);
    if (n <= 0) return;
    b[n] = 0;
    if (b[0] == '1' || b[0] == '3' || b[0] == '4') mode = b[0] - '0';
    int i = 0;
    while (i < n && b[i] != '\n') ++i;
    if (i >= n) return;
    uint32_t k = 0;
    while (++i < n && b[i] != '\r' && b[i] != '\n' && k + 1u < FXD_NAME_MAX) chosen[k++] = b[i];
    chosen[k] = 0;
}

static uint32_t chosen_row(void)
{
    for (uint32_t j = 0; j < nfiles; ++j)
        if (same(files[j], chosen)) return j + 1u;
    return 0u;
}

static int save_choice(void)
{
    (void)fxh_put(chosen, pick ? files[pick - 1u] : "");
    char b[FXD_NAME_MAX + 8u], *o = b;
    *o++ = (char)('0' + mode);  /* the absent filename selects stock */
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

static void sync_native_list(uint32_t selected)
{
    if (!port || !native_ok) return;
    WavsNativeList nl;
    for (uint32_t i = 0u; i < (uint32_t)sizeof nl; ++i) ((uint8_t *)&nl)[i] = 0u;
    nl.count = nfiles <= WAVS_NATIVE_MAX ? nfiles : WAVS_NATIVE_MAX;
    nl.selected = selected <= nl.count ? selected : 0u;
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

/* Positive PCM size publishes a clip. Stock or a failed decode clears it. */
static void apply(int64_t n)
{
    const FxServiceReply *r;
    port_said = FX_OK;
    if (!port) return;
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
        /* PUBLISH may refuse before replacing the previous clip. */
        if (port_said != FX_OK) (void)fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, 0);
    } else {
        port_said = fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, &r);
    }
    query();
    fxh_log_clear();
    fxh_log("SHUTTER 0.3.3\r\nfile "); fxh_log(pick ? files[pick - 1u] : "-"); fxh_log("\r\n");
    fxh_log_num("files ", nfiles);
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
    else if (!loaded) fxh_row(2, nfiles ? "状态: 使用机身声音" : "状态: 未找到 WAV 文件");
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

/* Only a successfully applied choice replaces the last saved setting. */
static void apply_choice(int save, int native)
{
    /* Snapshot old events before SET_LIST makes new selections possible. */
    WavsNativeEvent ev;
    if (!save && poll_native(&ev)) last_native_seq = ev.seq;
    int64_t n = 0;
    if (port && pick) {
        struct host host;
        char path[sizeof(OLD_DIR) + FXD_NAME_MAX];
        fxh_fill_host(&host);
        (void)fxh_put(fxh_put(path, legacy[pick - 1u] ? OLD_DIR "/" : SOUND_DIR "/"), files[pick - 1u]);
        n = wav_load(&host, path, pcm, CAP_BYTES);
        /* Card reads yield to the UI. Leave a newer choice for the main loop. */
        if (save && poll_native(&ev) && ev.seq != last_native_seq) return;
    }
    apply(n);
    if (save && poll_native(&ev) && ev.seq != last_native_seq) return;
    const int ok = port && port_said == FX_OK && (pick ? n > 0 : n == 0);
    if (ok && native && pick) (void)fxh_call(port, FX_Z63_WAV_OP_PREVIEW, 0, 0u, 0);
    /* Keep the sound page cursor so the next press can skip a bad file. */
    if (!ok && (!save || native)) pick = 0u;
    if (!native || !ok) sync_native_list(ok ? pick : 0u);
    show_choice();
    if (ok && save && !save_choice()) fxh_row(2, "状态: 设置未保存");
    else show_state(n);
}

static void clear_off(void)
{
    if (!port) return;
    (void)fxh_call(port, FX_Z63_WAV_OP_CLEAR, 0, 0u, 0);
    if (native_ok) {
        WavsNativeList empty;
        for (uint32_t i = 0u; i < (uint32_t)sizeof empty; ++i) ((uint8_t *)&empty)[i] = 0u;
        const FxResult res = fxh_call(port, FX_Z63_WAV_OP_NATIVE_SET_LIST,
                                      &empty, (uint32_t)sizeof empty, 0);
        if (res == FX_ARGUMENT) native_ok = 0;
    }
    query();
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    const int listed = list_sounds();
    load_choice();
    pick = chosen_row();
    (void)fxh_open_service(FX_Z63_WAV_SHUTTER_BINDING, WAVS_VERSION, &port);
    int was_on = fxh_gate_enabled();
    if (was_on) apply_choice(0, 0);
    else { clear_off(); show_choice(); fxh_row(2, "状态: 已关闭"); }
    if (port && !listed) fxh_row(2, "状态: 目录读取失败");
    WavsNativeEvent ev;
    (void)fxh_rows_show();

    uint32_t seen[2] = {fxh_presses(0), fxh_presses(1)}, pressed_at = 0, pending = 0;
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        if (fxh_stopping()) break;
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            pending = 0u;
            if (!now_on) {
                clear_off();
                /* Unhook preserves the last event. Stock already took effect in the UI. */
                int saved = 1;
                if (poll_native(&ev) && ev.seq != last_native_seq && !ev.selected) {
                    last_native_seq = ev.seq;
                    pick = 0u;
                    saved = save_choice();
                }
                show_choice();
                fxh_row(2, saved ? "状态: 已关闭" : "状态: 设置未保存");
            } else {
                const int rescanned = list_sounds();
                if (!rescanned) nfiles = 0u;
                pick = chosen_row();
                apply_choice(0, 0);
                if (!rescanned && port) fxh_row(2, "状态: 目录读取失败");
            }
        }
        if (was_on && port && native_ok && poll_native(&ev) && ev.seq != last_native_seq) {
            last_native_seq = ev.seq;
            if (ev.selected > nfiles) continue;
            pending = 0u;
            pick = ev.selected;
            apply_choice(1, 1);
        }
        const uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
        if (p0 != seen[0] || p1 != seen[1]) {
            if (p0 != seen[0]) {
                if (!pending && !list_sounds()) {
                    seen[0] = p0;
                    if (port) fxh_row(2, "状态: 目录读取失败");
                    continue;
                }
                /* An empty scan is not an explicit choice of stock sound. */
                if (!nfiles) {
                    seen[0] = p0;
                    pick = 0u;
                    if (was_on) apply_choice(0, 0);
                    else show_choice();
                    continue;
                }
                pick = (pick + (p0 - seen[0])) % (nfiles + 1u);
            }
            for (uint32_t k = p1 - seen[1]; k; --k) mode = mode == 4 ? 3 : mode == 3 ? 1 : 4;
            seen[0] = p0; seen[1] = p1;
            pending = was_on ? 1u : 0u;
            pressed_at = fxh_ms();
            show_choice();
            if (!was_on) {
                (void)save_choice();
                fxh_row(2, "状态: 已关闭");
            } else if (port) {
                fxh_row(2, "状态: 稍后自动应用");
            }
            fxh_sleep(0u);
        } else if (was_on && pending && fxh_ms() - pressed_at >= 1200u) {
            pending = 0u;
            apply_choice(1, 0);
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "选择机身原厂或卡内快门声 WAV。",
        "选择快门声在连拍时的播放方式。",
        "显示快门声当前应用与文件状态。"
    };
    static const char *const k_help_en[] = {
        "Pick stock or card WAV sound.",
        "Choose sound playback mode.",
        "Shutter sound status."
    };
    static const FxhConfig c = {
        .id = "shutter",
        .body = body,
        .rows = 3u,
        .status_rows = 1u << 2,
        .place = FXH_PLACE_NATIVE_SOUND_ROW,
        .title = "快门声",
        .title_en = "Shutter sound",
        .help_zh = "更换自定义快门声与播放方式。", .help_en = "Custom shutter sound & mode.",
        .gate_place = FXH_PLACE_ASSIST,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
    };
    return fxh_entry(base, &c);
}
