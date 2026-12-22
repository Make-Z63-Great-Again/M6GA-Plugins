/* Shared Fenestra native-module host for the Z6III C2.01 plugins.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission
 * (EXCEPTIONS.md). Built on the Fenestra SDK and Z6III Port interfaces; see NOTICE.
 * See fxhost.h. */
#include "fxhost.h"
#include <stdatomic.h>

typedef struct {
    uint32_t attributes, reserved;
    uintptr_t context, entry;
    uint32_t priority, reserved2;
    uint64_t stack_bytes;
    uintptr_t stack;
    uint32_t processor, affinity;
} Task;                                    /* the C2.01 task record (Port FxZ63NativeTask) */
_Static_assert(sizeof(Task) == 56u, "task record");

static struct {
    void *(*alloc)(uint32_t, uint32_t);
    int32_t (*task_create)(const Task *);
    int32_t (*task_resume)(int32_t);
    int32_t (*delay)(uint32_t);
    int32_t (*open)(const char *, uint32_t, uint32_t);
    uint32_t (*read)(int32_t, void *, uint32_t, uint32_t *);
    uint32_t (*write)(int32_t, const void *, uint32_t, uint32_t *, void *);
    uint32_t (*close)(int32_t);
    uint32_t (*seek)(int32_t, int64_t, uint32_t, uint64_t *);
    uint32_t (*remove)(const char *);
    uint32_t (*rename)(const char *, const char *);
    int64_t (*patch)(uint64_t, uint64_t, const uint32_t *, uint64_t, const uint32_t *, uint64_t);
    int64_t (*release)(uint64_t);
    int64_t (*rows)(uint64_t, FxZ63ModuleRows *);
    uint64_t (*ui_ready)(void);
} fw;
static uint32_t owner;
static _Atomic uint32_t stopping;
static _Atomic uint32_t running;          /* the task exists and has not returned */
static void (*body)(void);
static const char *module_id;
static uint32_t rows_wanted;
static const char *title;
static FxZ63ModuleRows rows __attribute__((aligned(8)));

#define CAVE_FIRST 0x416f6000u
#define CAVE_END   0x41800000u

/* ---- text ---- */
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
char *fxh_num(char *o, uint64_t v)
{
    char t[24]; int k = 0;
    do { t[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (k) *o++ = t[--k];
    *o = 0;
    return o;
}
char *fxh_hex(char *o, uint64_t v, uint32_t digits)
{
    for (int s = (int)digits * 4 - 4; s >= 0; s -= 4) *o++ = "0123456789abcdef"[(v >> s) & 15u];
    *o = 0;
    return o;
}
int fxh_words_equal(uint64_t address, const uint32_t *words, uint32_t count)
{
    const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t i = 0; i < count; ++i) if (p[i] != words[i]) return 0;
    return 1;
}

/* ---- tasks and time ---- */
uint32_t fxh_owner(void) { return owner; }
int fxh_stopping(void) { return atomic_load_explicit(&stopping, memory_order_acquire) != 0u; }
void fxh_sleep(uint32_t ms) { (void)fw.delay(ms); }
int fxh_wait_ui(uint32_t max_ms)
{
    for (uint32_t t = 0; t < max_ms; t += 100u) {
        if (fxh_stopping()) return 0;
        if (fw.ui_ready()) return 1;
        (void)fw.delay(100u);
    }
    return fw.ui_ready() != 0u;
}
void *fxh_alloc(uint32_t bytes)
{
    if (bytes > 0xfffffff0u) return 0;
    uint8_t *p = fw.alloc(bytes + 15u, 0u);
    return p ? (void *)(((uintptr_t)p + 15u) & ~(uintptr_t)15u) : 0;
}

/* ---- files ---- */
static int full_path(char *out, uint32_t cap, const char *path)
{
    uint32_t n = 0;
    int absolute = (path[0] == 'A' || path[0] == 'B') && path[1] == ':' && (path[2] == '\\' || path[2] == '/');
    if (!absolute) {
        static const char root[] = "A:\\FENESTRA\\";
        for (; root[n]; ++n) out[n] = root[n];
    }
    for (uint32_t i = 0; path[i]; ++i) {
        if (n + 2 > cap) return 0;
        out[n++] = path[i] == '/' ? '\\' : path[i];
    }
    out[n] = 0;
    return 1;
}
int fxh_open(const char *path, int mode)
{
    char full[160];
    if (!path || !full_path(full, sizeof full, path)) return -1;
    int32_t fd = fw.open(full, mode == HOST_WRITE ? 0x301u : 0u, 0u);
    return fd < 0 ? -1 : fd;
}
int fxh_read(int fd, void *buf, uint32_t len)
{
    uint32_t done = 0;
    if (fw.read(fd, buf, len, &done) || done > len) return -1;
    return (int)done;
}
int fxh_write(int fd, const void *buf, uint32_t len)
{
    uint32_t done = 0;
    if (fw.write(fd, buf, len, &done, 0) || done > len) return -1;
    return (int)done;
}
int64_t fxh_seek(int fd, int64_t offset)
{
    uint64_t at = 0;
    if (!fw.seek(fd, offset, 0u, &at) || at > INT64_MAX) return -1;   /* BOOL, not a status */
    return (int64_t)at;
}
int64_t fxh_size(int fd)
{
    uint64_t at = 0, end = 0;
    if (!fw.seek(fd, 0, 1u, &at) || !fw.seek(fd, 0, 2u, &end) || end > INT64_MAX) return -1;   /* 1: current, 2: end */
    (void)fw.seek(fd, (int64_t)at, 0u, &at);
    return (int64_t)end;
}
int fxh_close(int fd) { return fw.close(fd) ? -1 : 0; }
int fxh_remove(const char *path)
{
    char full[160];
    if (!path || !full_path(full, sizeof full, path)) return -1;
    uint32_t r = fw.remove(full);
    return r == UINT32_MAX ? -1 : (int)r;
}
int fxh_rename(const char *from, const char *to)
{
    char a[160], b[160];
    if (!from || !to || !full_path(a, sizeof a, from) || !full_path(b, sizeof b, to)) return -1;
    uint32_t r = fw.rename(a, b);
    return r == UINT32_MAX ? -1 : (int)r;
}
int fxh_load(const char *path, void *buf, uint32_t cap)
{
    int fd = fxh_open(path, HOST_READ);
    if (fd < 0) return -1;
    uint32_t got = 0;
    while (got < cap) {
        uint32_t want = cap - got > 4096u ? 4096u : cap - got;
        int n = fxh_read(fd, (uint8_t *)buf + got, want);
        if (n < 0) { (void)fxh_close(fd); return -1; }
        if (!n) break;
        got += (uint32_t)n;
    }
    (void)fxh_close(fd);
    return (int)got;
}
int fxh_save(const char *path, const void *buf, uint32_t len)
{
    int fd = fxh_open(path, HOST_WRITE);
    if (fd < 0) return -1;
    uint32_t done = 0;
    while (done < len) {
        int n = fxh_write(fd, (const uint8_t *)buf + done, len - done);
        if (n <= 0) break;
        done += (uint32_t)n;
    }
    return fxh_close(fd) == 0 && done == len ? 0 : -1;
}

/* ---- code ---- */
int64_t fxh_patch(uint64_t address, const uint32_t *words, uint32_t count, const uint32_t *expected)
{
    uint64_t keep = address >= CAVE_FIRST && address < CAVE_END ? FX_Z63_PATCH_KEEP : 0u;
    return fw.patch(owner, address, words, count, expected, keep);
}
int64_t fxh_patch_release(void) { return fw.release(owner); }

/* ---- menu rows ---- */
static uint16_t *put_utf8(uint16_t *o, uint16_t *end, const char *s)
{
    const uint8_t *p = (const uint8_t *)s;
    while (*p && o < end) {
        uint32_t c = *p++;
        if (c >= 0xe0u && p[0] && p[1]) { c = (c & 15u) << 12 | (uint32_t)(p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
        else if (c >= 0xc0u && p[0]) { c = (c & 31u) << 6 | (p[0] & 63u); p += 1; }
        else if (c >= 0x80u) c = '?';
        *o++ = (uint16_t)c;
    }
    return o;
}
void fxh_rows2(uint32_t row, const char *a, const char *b)
{
    if (row >= FX_Z63_MODULE_ROWS_MAX) return;
    atomic_fetch_add_explicit(&rows.seq, 1u, memory_order_acq_rel);              /* odd: rewriting */
    uint16_t *o = rows.text[row], *end = rows.text[row] + FX_Z63_MODULE_ROW_CHARS - 1;
    if (a) o = put_utf8(o, end, a);
    if (b) o = put_utf8(o, end, b);
    *o = 0;
    atomic_fetch_add_explicit(&rows.seq, 1u, memory_order_acq_rel);              /* even: stable */
}
void fxh_row(uint32_t row, const char *utf8) { fxh_rows2(row, utf8, 0); }
uint32_t fxh_presses(uint32_t row)
{
    return row < FX_Z63_MODULE_ROWS_MAX ? atomic_load_explicit(&rows.presses[row], memory_order_acquire) : 0u;
}

/* ---- log ---- */
static char log_buf[8192];
static uint32_t log_len;
void fxh_log_clear(void) { log_len = 0; }
void fxh_log(const char *text)
{
    while (*text && log_len < sizeof log_buf - 1u) log_buf[log_len++] = *text++;
}
void fxh_log_num(const char *text, uint64_t value)
{
    char t[32];
    fxh_log(text); fxh_num(t, value); fxh_log(t); fxh_log("\r\n");
}
void fxh_log_hex(const char *text, uint64_t value)
{
    char t[32];
    fxh_log(text); fxh_log("0x"); fxh_hex(t, value, value >> 32 ? 16u : 8u); fxh_log(t); fxh_log("\r\n");
}
void fxh_log_save(void)
{
    char name[24], *o = name;
    for (const char *s = module_id; *s && o < name + 12; ++s) *o++ = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
    o = fxh_put(o, ".LOG");
    (void)fxh_save(name, log_buf, log_len);
}

/* ---- struct host ---- */
static int h_open(const char *path, int mode) { return fxh_open(path, mode); }
static int h_read(int fd, void *buf, uint32_t len) { return fxh_read(fd, buf, len); }
static int h_write(int fd, const void *buf, uint32_t len) { return fxh_write(fd, buf, len); }
static int h_seek(int fd, int64_t offset) { int64_t r = fxh_seek(fd, offset); return r < 0 || r > 0x7fffffff ? -1 : (int)r; }
static int h_close(int fd) { return fxh_close(fd); }
static int32_t h_menu(const char *t, const char *const *r, uint32_t n, uint32_t s) { (void)t; (void)r; (void)n; (void)s; return HOST_BACK; }
static void h_sleep(uint32_t ms) { fxh_sleep(ms); }
static int h_patch(void *address, const void *bytes, uint32_t len)
{
    uint32_t words[FX_Z63_PATCH_MAX_WORDS];
    if (!len || (len & 3u) || len > sizeof words) return -1;
    const uint8_t *b = bytes;
    for (uint32_t i = 0; i < len / 4u; ++i)
        words[i] = (uint32_t)b[4 * i] | (uint32_t)b[4 * i + 1] << 8 | (uint32_t)b[4 * i + 2] << 16 | (uint32_t)b[4 * i + 3] << 24;
    return fxh_patch((uint64_t)(uintptr_t)address, words, len / 4u, 0) ? -1 : 0;
}
void fxh_fill_host(struct host *h)
{
    h->open = h_open; h->read = h_read; h->write = h_write; h->seek = h_seek; h->close = h_close;
    h->dir_names = 0; h->menu = h_menu; h->sleep_ms = h_sleep; h->patch_code = h_patch;
    h->autorun_listed = 1; h->autorun = 1;
    h->card_root[0] = 'A'; h->card_root[1] = ':'; h->card_root[2] = '\\'; h->card_root[3] = 0;
    h->folder = "FENESTRA";
}

/* ---- start and stop ---- */
static void worker(void *context)
{
    (void)context;
    if (rows_wanted) {
        rows.abi = FX_Z63_MODULE_ROWS_ABI;
        rows.count = rows_wanted;
        uint16_t *o = rows.title;
        if (title) o = put_utf8(o, rows.title + FX_Z63_MODULE_TITLE_CHARS - 1, title);
        *o = 0;
    }
    body();
    atomic_store_explicit(&running, 0u, memory_order_release);
}

/* Show the rows (call from the body once their text is set). */
int fxh_rows_show(void) { return rows_wanted && fw.rows(owner, &rows) == FX_OK; }

/* Stop: ask the body to finish and report BUSY until it has returned, so the
 * Port writes the code words back only once nothing of ours is under way. */
static FxResult notify(void *context, uint32_t event)
{
    (void)context; (void)event;
    atomic_store_explicit(&stopping, 1u, memory_order_release);
    return atomic_load_explicit(&running, memory_order_acquire) ? FX_BUSY : FX_OK;
}

static uintptr_t function(const FxNativeBootstrap *api, const char *name)
{
    FxBindingInfo b;
    if (api->resolve(api->context, name, 1u, &b) != FX_OK || b.kind != FX_BIND_FUNCTION || b.abi != FX_CALL_U64_8)
        return 0;
    return (uintptr_t)b.address;
}

int fxh_start(const FxNativeBootstrap *api, FxNativeExports *exports, const FxhConfig *config)
{
    exports->purpose = FX_MODULE_EXTENSION;
    exports->notify = notify;
    if (!api || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) || !config || !config->body) return 0;
    owner = api->owner;
    const char *names[15] = {
        "rtos.memory.allocate", "rtos.task.create", "rtos.task.resume", "rtos.task.delay",
        "camera.card.open", "camera.card.read", "camera.card.write", "camera.card.close",
        "camera.card.seek64", "camera.card.remove", "camera.card.rename", "z63.code.patch",
        "z63.code.release", "z63.module.rows", "z63.ui.ready",
    };
    uintptr_t f[15];
    for (uint32_t i = 0; i < 15u; ++i) if (!(f[i] = function(api, names[i]))) return 0;
    for (uint32_t i = 0; i < FXH_EXTRA_MAX && config->extra_names[i]; ++i) {
        const char *name = config->extra_names[i];
        int optional = name[0] == '?';                       /* "?name": 0 on a Port that does not have it */
        uintptr_t a = function(api, name + optional);
        if (!a && !optional) return 0;
        if (config->extra_out[i]) *config->extra_out[i] = a;
    }
    fw.alloc = (void *(*)(uint32_t, uint32_t))f[0];
    fw.task_create = (int32_t (*)(const Task *))f[1];
    fw.task_resume = (int32_t (*)(int32_t))f[2];
    fw.delay = (int32_t (*)(uint32_t))f[3];
    fw.open = (int32_t (*)(const char *, uint32_t, uint32_t))f[4];
    fw.read = (uint32_t (*)(int32_t, void *, uint32_t, uint32_t *))f[5];
    fw.write = (uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))f[6];
    fw.close = (uint32_t (*)(int32_t))f[7];
    fw.seek = (uint32_t (*)(int32_t, int64_t, uint32_t, uint64_t *))f[8];
    fw.remove = (uint32_t (*)(const char *))f[9];
    fw.rename = (uint32_t (*)(const char *, const char *))f[10];
    fw.patch = (int64_t (*)(uint64_t, uint64_t, const uint32_t *, uint64_t, const uint32_t *, uint64_t))f[11];
    fw.release = (int64_t (*)(uint64_t))f[12];
    fw.rows = (int64_t (*)(uint64_t, FxZ63ModuleRows *))f[13];
    fw.ui_ready = (uint64_t (*)(void))f[14];
    body = config->body;
    module_id = config->id ? config->id : "module";
    rows_wanted = config->rows > FX_Z63_MODULE_ROWS_MAX ? FX_Z63_MODULE_ROWS_MAX : config->rows;
    title = config->title;

    uint32_t stack_bytes = config->stack_bytes ? config->stack_bytes : 32768u;
    uint8_t *stack = fw.alloc(stack_bytes + 15u, 0u);
    if (!stack) return 0;
    Task task = {.context = 0, .entry = (uintptr_t)worker, .priority = config->priority ? config->priority : 33u,
                 .stack_bytes = stack_bytes, .stack = ((uintptr_t)stack + 15u) & ~(uintptr_t)15u,
                 .processor = 1u, .affinity = UINT32_MAX};
    atomic_store_explicit(&running, 1u, memory_order_release);
    int32_t id = fw.task_create(&task);
    if (id <= 0 || fw.task_resume(id) != 0)
        atomic_store_explicit(&running, 0u, memory_order_release);
    return 0;
}
