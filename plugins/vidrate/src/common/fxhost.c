/* See fxhost.h (portable host).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxhost.h"
#include "menu2.h"
#include "fenestra_z63_menu3.h"
#include "fxhost_config.h"                               /* this plugin's stack, memory and log sizes */

#ifndef FXH_STACK_BYTES
#define FXH_STACK_BYTES 32768u
#endif
#ifndef FXH_ARENA_BYTES
#define FXH_ARENA_BYTES 4096u
#endif
#ifndef FXH_LOG_BYTES
#define FXH_LOG_BYTES 4096u
#endif
#define FILES_MAX 1u /* VIDRATE.CFG and VIDRATE.LOG are opened and closed sequentially. */
#define BUSY_TRIES 200u
#define MENU_TRIES 50u                   /* 5 s for the menu service to answer */

/* ---- the body's own stack ---- */
void fxh_switch(void **save, void *load);

static const FxhConfig *cfg;
static FxSdkClient client;
static const FxServiceModule *api;
static FxServiceReply answer;
static uint64_t card, menu;
static uint64_t now_ms, wake_ms;
static uint32_t started, ended, stop, waiting, calls;
static uint8_t stack[FXH_STACK_BYTES] __attribute__((aligned(16)));
static void *body_sp, *entry_sp;

static void give_back(void) { fxh_switch(&body_sp, entry_sp); }

static void first(void)
{
    cfg->body();
    if (stop) {
        if (menu) (void)fxh_close_service(menu);
        if (card) (void)fxh_close_service(card);
    }
    ended = 1u;
    for (;;) give_back();
}

static void prepare(void)
{
    /* what fxh_switch takes off: d8..d15 in a SIMD plugin, then x19..x30 */
#ifdef FXH_SIMD
    const uint32_t vectors = 8u;
#else
    const uint32_t vectors = 0u;
#endif
    uint64_t *s = (uint64_t *)(void *)(stack + sizeof stack - 160u);
    for (uint32_t i = 0; i < 20u; ++i) s[i] = 0u;
    s[vectors + 11u] = (uint64_t)(uintptr_t)first;           /* x30 */
    body_sp = s;
}

/* Extension workers may refuse FINISH (app-only). In that case they
 * acknowledge the final empty event poll. Do not spin inside an entry. */
enum { STOP_BEGIN, STOP_FINISH, STOP_DRAIN, STOP_DONE };
static uint32_t stop_step;
static void acknowledge_stop(void)
{
    if (stop_step == STOP_FINISH) {
        if (answer.result == FX_OK) stop_step = STOP_DONE;
        else stop_step = answer.result == FX_BUSY ? STOP_BEGIN : STOP_DRAIN;
    } else if (stop_step == STOP_DRAIN && answer.result == FX_EMPTY) stop_step = STOP_DONE;
    if (stop_step == STOP_BEGIN) {
        if (fx_sdk_lifecycle(&client, api, FX_LIFE_FINISH, 0u) == FX_OK) stop_step = STOP_FINISH;
    } else if (stop_step == STOP_DRAIN) {
        (void)fx_sdk_submit(&client, api, FX_S_EVENT, 0, 0, 0u);
    }
}

int fxh_entry(const FxModuleServices *base, const FxhConfig *config)
{
    const FxServiceModule *a = (const FxServiceModule *)base;
    if (!base || base->abi != FX_ABI || base->bytes < (uint32_t)sizeof *a || a->service_abi != FX_SERVICE_ABI || !a->exchange)
        return (int)FX_ARGUMENT;
    api = a;
    now_ms = a->time_ms;
    if (a->event == FX_EVENT_STOP) stop = 1u;
    if (client.pending) {
        const FxResult r = fx_sdk_take(&client, a, &answer);
        if (r == FX_BUSY) return 0;
        if (r != FX_OK) { client.pending = 0u; answer.result = (uint32_t)FX_IO; answer.bytes = 0u; }
        waiting = 0u;
    } else if (waiting && now_ms < wake_ms && !stop) return 0;
    if (ended || (stop && !started)) {
        if (stop) acknowledge_stop();
        return 0;
    }
    if (!started) { started = 1u; cfg = config; prepare(); }
    fxh_switch(&entry_sp, body_sp);
    if (stop && ended && !client.pending) acknowledge_stop();
    return 0;
}

int fxh_stopping(void) { return stop != 0u; }
uint32_t fxh_ms(void) { return (uint32_t)now_ms; }

static void idle(uint32_t ms) { waiting = 1u; wake_ms = now_ms + ms; give_back(); waiting = 0u; }

/* the request is already in the exchange */
static FxResult finish(void) { ++calls; give_back(); return (FxResult)answer.result; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding)
{
    *binding = 0u;
    if (stop) return FX_INTERRUPTED;
    FxResult r = fx_sdk_open(&client, api, name, version);
    if (r == FX_OK) r = finish();
    if (r == FX_OK) *binding = answer.value[0];
    return r == FX_OK && !*binding ? FX_INTEGRITY : r;
}

FxResult fxh_close_service(uint64_t binding)
{
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
    return r == FX_OK ? finish() : r;
}

FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    FxResult r;
    if (reply) *reply = &answer;
    answer.bytes = 0u;
    if (!binding) return FX_CAPABILITY;
    if (stop && !(binding == card && operation == FX_FILE_CLOSE)) return FX_INTERRUPTED;
    r = fx_sdk_platform(&client, api, FX_BIND_CALL, binding, operation, 0u, data, bytes);
    return r == FX_OK ? finish() : r;
}

/* ---- memory: a list of blocks in address order ---- */
typedef struct { uint32_t bytes, used, pad[2]; } Block;
static uint8_t arena[FXH_ARENA_BYTES] __attribute__((aligned(16)));

static Block *block(uint32_t at) { return (Block *)(void *)(arena + at); }

void *fxh_alloc(uint32_t bytes)
{
    const uint32_t end = (uint32_t)sizeof arena & ~15u;
    if (!bytes || bytes > end - (uint32_t)sizeof(Block)) return 0;
    if (!block(0)->bytes) block(0)->bytes = end;
    const uint32_t need = ((bytes + 15u) & ~15u) + (uint32_t)sizeof(Block);
    for (uint32_t at = 0; at < end; at += block(at)->bytes) {
        Block *b = block(at);
        if (b->used) continue;
        while (at + b->bytes < end && !block(at + b->bytes)->used) b->bytes += block(at + b->bytes)->bytes;
        if (b->bytes < need) continue;
        if (b->bytes - need > (uint32_t)sizeof(Block)) {
            *block(at + need) = (Block){.bytes = b->bytes - need};
            b->bytes = need;
        }
        b->used = 1u;
        uint64_t *p = (uint64_t *)(void *)(b + 1);
        for (uint32_t i = 0; i < (need - (uint32_t)sizeof(Block)) / 8u; ++i) p[i] = 0u;
        return p;
    }
    return 0;
}
void fxh_free(void *p) { if (p) ((Block *)p)[-1].used = 0u; }

/* ---- files ---- */
typedef struct { uint64_t handle; int64_t at; uint32_t used, write; char path[160]; } Open;
static Open files[FILES_MAX];
static uint32_t card_asked, card_ops, card_chunk, card_wide;

static int can(uint32_t op) { return (card_ops >> op & 1u) != 0u; }
static FxResult card_call(uint32_t operation, const void *data, uint32_t bytes, const FxServiceReply **reply);

static int card_ready(void)
{
    if (card) return 1;
    if (card_asked && now_ms - card_asked < 1000u) return 0;           /* a failed start is tried again later */
    card_asked = (uint32_t)now_ms | 1u;
    uint32_t only_read = 0u;
    const FxResult opened = fxh_open_service("card.files", 1u, &card);
    if (opened == FX_BUSY) return 0;  /* let fxh_wait_ui retry before selecting the read-only service */
    if (opened != FX_OK) {
        if (fxh_open_service("z63.file", 1u, &card) != FX_OK) return 0;
        only_read = 1u;
    }
    const FxServiceReply *r;
    FxFileInfo info = {0};
    if (card_call(FX_FILE_QUERY, 0, 0u, &r) == FX_OK && r->bytes >= sizeof info)
        for (uint32_t i = 0; i < sizeof info; ++i) ((uint8_t *)&info)[i] = r->data[i];
    card_ops = info.operations ? info.operations : 1u << FX_FILE_OPEN | 1u << FX_FILE_READ | 1u << FX_FILE_CLOSE;
    if (only_read) card_ops &= ~(1u << FX_FILE_WRITE | 1u << FX_FILE_WRITE_MODULE | 1u << FX_FILE_RENAME);
    card_chunk = info.max_chunk && info.max_chunk <= FX_SERVICE_BYTES ? info.max_chunk : 512u;
    card_wide = can(FX_FILE_OPEN_EXT) && !only_read;
    return 1;
}
int fxh_can_write(void) { return card_ready() && (can(FX_FILE_WRITE) || can(FX_FILE_WRITE_MODULE)); }

static uint32_t copy(char *to, uint32_t cap, const char *from)
{
    uint32_t n = 0;
    for (; from[n] && n + 1u < cap; ++n) to[n] = from[n] == '/' ? '\\' : from[n];
    to[n] = 0;
    return from[n] ? 0u : n;                                  /* 0: too long */
}

/* A busy write must return to the recording loop, not stall both codec services. */
static FxResult card_call(uint32_t operation, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    FxResult e = fxh_call(card, operation, data, bytes, reply);
    if (operation == FX_FILE_WRITE || operation == FX_FILE_WRITE_MODULE ||
        (operation == FX_FILE_OPEN && ((const FxFileRequest *)data)->mode != FX_FILE_READ_ONLY)) return e;
    for (uint32_t t = 1; e == FX_BUSY && t < BUSY_TRIES && !stop; ++t) {
        idle(10u);
        e = fxh_call(card, operation, data, bytes, reply);
    }
    return e;
}

/* Keep an explicit missing file distinct from a card error or invalid handle. */
static FxResult open_path(const char *path, uint32_t mode, uint64_t *handle)
{
    static const char root[] = "A:\\FENESTRA\\";
    const FxServiceReply *r;
    uint32_t k = 0;
    while (root[k] && path[k] == root[k]) ++k;
    const char *name = root[k] ? path : path + k;
    uint32_t n = 0;
    while (name[n]) ++n;
    if (!n || !card_ready()) return FX_IO;
    FxResult e;
    if (n < 64u) {
        FxFileRequest q = {.mode = mode};
        (void)copy(q.name, sizeof q.name, name);
        e = card_call(FX_FILE_OPEN, &q, (uint32_t)sizeof q, &r);
    } else {
        if (!card_wide || n >= FX_FILE_PATH_BYTES) return FX_ARGUMENT;
        FxFilePathRequest q = {.mode = mode};
        (void)copy(q.name, sizeof q.name, name);
        e = card_call(FX_FILE_OPEN_EXT, &q, (uint32_t)sizeof q, &r);
    }
    if (e != FX_OK) return e;
    *handle = r->value[0];
    return *handle ? FX_OK : FX_INTEGRITY;
}

static int close_handle(uint64_t handle)
{
    const FxFileRequest q = {.handle = handle};
    return fxh_call(card, FX_FILE_CLOSE, &q, (uint32_t)sizeof q, 0) == FX_OK ? 0 : -1;
}

int fxh_open(const char *path, int mode)
{
    uint32_t i = 0;
    while (i < FILES_MAX && files[i].used) ++i;
    if (stop || !path || i == FILES_MAX || (mode == HOST_WRITE && !fxh_can_write())) return -1;
    Open *f = &files[i];
    if (!copy(f->path, sizeof f->path, path)) return -1;
    const FxResult e = open_path(f->path, mode == HOST_WRITE ? FX_FILE_WRITE_TRUNCATE : FX_FILE_READ_ONLY, &f->handle);
    if (e == FX_EMPTY && mode == HOST_READ) return FXH_MISSING;
    if (e == FX_BUSY) return FXH_BUSY;
    if (e != FX_OK) return -1;
    f->used = 1u; f->at = 0; f->write = mode == HOST_WRITE;
    return (int)i;
}
static Open *file(int fd) { return fd >= 0 && (uint32_t)fd < FILES_MAX && files[fd].used ? &files[fd] : 0; }

/* bytes moved, -1 on error; the module's own memory is used directly where the service can */
static int32_t move(Open *f, void *buf, uint32_t len, uint32_t write)
{
    const FxServiceReply *r;
    FxResult e;
    const uint32_t direct = write ? FX_FILE_WRITE_MODULE : FX_FILE_READ_MODULE;
    if (can(direct)) {
        const FxFileModuleRequest q = {f->handle, (uintptr_t)buf, len, 0u};
        e = card_call(direct, &q, (uint32_t)sizeof q, &r);
    } else {
        struct { FxFileRequest q; uint8_t data[FX_SERVICE_BYTES - sizeof(FxFileRequest)]; } m;
        if (len > card_chunk) len = card_chunk;
        if (len > sizeof m.data) len = (uint32_t)sizeof m.data;
        m.q = (FxFileRequest){.handle = f->handle, .bytes = len};
        if (write) for (uint32_t i = 0; i < len; ++i) m.data[i] = ((const uint8_t *)buf)[i];
        e = card_call(write ? FX_FILE_WRITE : FX_FILE_READ, &m, (uint32_t)sizeof m.q + (write ? len : 0u), &r);
        if (e == FX_OK && !write) {
            /* z63.file supplies only bytes. Reject contradictory card.files counts. */
            if (r->bytes > len || (r->value[0] && r->value[0] != r->bytes)) return -1;
            for (uint32_t i = 0; i < r->bytes; ++i) ((uint8_t *)buf)[i] = r->data[i];
            f->at += r->bytes;
            return (int32_t)r->bytes;
        }
    }
    if (e != FX_OK || r->value[0] > len) return -1;
    f->at += (int64_t)r->value[0];
    return (int32_t)r->value[0];
}
static int transfer(int fd, void *buf, uint32_t len, uint32_t write)
{
    Open *f = file(fd);
    if (!f || f->write != write || len > 0x7fffffffu) return -1;
    uint32_t done = 0;
    while (done < len) {
        const int32_t n = move(f, (uint8_t *)buf + done, len - done, write);
        if (n < 0) return -1;
        if (!n) break;
        done += (uint32_t)n;
    }
    return (int)done;
}
int fxh_read(int fd, void *buf, uint32_t len) { return transfer(fd, buf, len, 0u); }
int fxh_write(int fd, const void *buf, uint32_t len) { return transfer(fd, (void *)(uintptr_t)buf, len, 1u); }

static int64_t seek_to(Open *f, int64_t offset, uint32_t whence)
{
    const FxServiceReply *r;
    const FxFileSeekRequest q = {f->handle, offset, whence, 0u};
    if (fxh_call(card, FX_FILE_SEEK, &q, (uint32_t)sizeof q, &r) != FX_OK || r->value[0] > INT64_MAX) return -1;
    return f->at = (int64_t)r->value[0];
}
/* reads on to `offset` (or the end) on a service that cannot seek */
static int64_t skip_to(Open *f, int64_t offset)
{
    static uint8_t waste[512];
    if (f->write) return f->at == offset ? offset : -1;
    if (offset < f->at) {
        uint64_t again;
        if (open_path(f->path, FX_FILE_READ_ONLY, &again) != FX_OK) return -1;
        (void)close_handle(f->handle);
        f->handle = again; f->at = 0;
    }
    while (f->at < offset) {
        const int64_t left = offset - f->at;
        const int32_t n = move(f, waste, left > (int64_t)sizeof waste ? (uint32_t)sizeof waste : (uint32_t)left, 0u);
        if (n < 0) return -1;
        if (!n) break;
    }
    return f->at;
}
int64_t fxh_seek(int fd, int64_t offset)
{
    Open *f = file(fd);
    if (!f || offset < 0) return -1;
    if (f->at == offset) return offset;
    return can(FX_FILE_SEEK) ? seek_to(f, offset, FX_SEEK_SET) : skip_to(f, offset);
}
int64_t fxh_size(int fd)
{
    Open *f = file(fd);
    if (!f) return -1;
    const int64_t at = f->at, end = can(FX_FILE_SEEK) ? seek_to(f, 0, FX_SEEK_END) : skip_to(f, INT64_MAX);
    return fxh_seek(fd, at) == at ? end : -1;
}
int fxh_close(int fd)
{
    Open *f = file(fd);
    if (!f) return -1;
    f->used = 0u;
    return close_handle(f->handle);
}
int fxh_remove(const char *path)
{
    const int fd = fxh_open(path, HOST_READ);                 /* do not create one that is not there */
    if (fd < 0) return -1;
    (void)fxh_close(fd);
    return fxh_save(path, "", 0u);
}
int fxh_rename(const char *from, const char *to)
{
    FxFileRename q = {{0}, {0}};
    if (!from || !to || !card_ready() || !can(FX_FILE_RENAME)) return -1;
    if (!copy(q.from, sizeof q.from, from) || !copy(q.to, sizeof q.to, to)) return -1;
    return card_call(FX_FILE_RENAME, &q, (uint32_t)sizeof q, 0) == FX_OK ? 0 : -1;
}
int fxh_load(const char *path, void *buf, uint32_t cap)
{
    const int fd = fxh_open(path, HOST_READ);
    if (fd < 0) return fd;
    int n = fxh_read(fd, buf, cap);
    /* A zero transfer after two digits can also be a premature EOF. */
    if (n >= 0 && (uint32_t)n < cap && can(FX_FILE_SEEK) && seek_to(file(fd), 0, FX_SEEK_END) != n) n = -1;
    return fxh_close(fd) == 0 && !stop ? n : -1;
}
int fxh_save(const char *path, const void *buf, uint32_t len)
{
    const int fd = fxh_open(path, HOST_WRITE);
    if (fd < 0) return fd;
    const int n = len ? fxh_write(fd, buf, len) : 0;
    return fxh_close(fd) == 0 && n == (int)len ? 0 : -1;
}

/* ---- folders ---- */
#include "fxdir.h"
int (*fxd_keep)(const char *name);

int fxd_supported(void) { return card_ready() && can(FX_FILE_DIRECTORY_OPEN); }

static int entry_name(const FxFileDirectoryEntry *e, char *out)
{
    uint32_t n = 0;
    for (; e->name[n]; ++n) {
        if (e->name[n] < 0x20u || e->name[n] > 0x7eu || n + 1u >= FXD_NAME_MAX) return 0;
        out[n] = (char)e->name[n];
    }
    out[n] = 0;
    return n && !(out[0] == '.' && (!out[1] || (out[1] == '.' && !out[2])));
}

int32_t fxd_list_from(const char *dir, uint32_t want, uint32_t skip, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap)
{
    static const char root[] = "A:\\FENESTRA\\";
    const FxServiceReply *r;
    char path[FX_FILE_PATH_BYTES] = {0};
    if (!fxd_supported()) return -1;
    uint32_t k = 0, len, n = 0, seen = 0;
    while (root[k] && dir[k] == root[k]) ++k;
    if (!(len = copy(path, sizeof path, root[k] ? dir : dir + k))) return -1;
    FxResult e = FX_BUSY;
    for (uint32_t t = 0; e == FX_BUSY && t < BUSY_TRIES && !stop; ++t) {
        if (t) idle(10u);
        e = fxh_call(card, FX_FILE_DIRECTORY_OPEN, path, len + 1u, &r);
    }
    if (e != FX_OK) return e == FX_EMPTY ? 0 : -1;
    const uint64_t handle = r->value[0];
    int32_t result = -1;
    for (;;) {
        FxFileDirectoryEntry d;
        char name[FXD_NAME_MAX];
        if (n >= cap) { result = (int32_t)n; break; }
        e = fx_sdk_platform(&client, api, FX_BIND_CALL, card, FX_FILE_DIRECTORY_NEXT, handle, 0, 0u);
        if (e == FX_OK) e = finish();
        if (e == FX_EMPTY) { result = (int32_t)n; break; }
        if (e != FX_OK || answer.bytes < sizeof d) break;
        for (uint32_t i = 0; i < sizeof d; ++i) ((uint8_t *)&d)[i] = answer.data[i];
        const uint32_t folder = d.attributes >> 4 & 1u;
        if ((want == FXD_FILES && folder) || (want == FXD_FOLDERS && !folder) || !entry_name(&d, name)) continue;
        if (fxd_keep && !fxd_keep(name)) continue;
        if (seen++ < skip) continue;
        for (uint32_t i = 0; i < FXD_NAME_MAX; ++i) { names[n][i] = name[i]; if (!name[i]) break; }
        if (sizes) sizes[n] = d.bytes;
        ++n;
    }
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, card, FX_FILE_DIRECTORY_CLOSE, handle, 0, 0u) == FX_OK) (void)finish();
    return result;
}
int32_t fxd_list(const char *dir, uint32_t want, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap)
{
    return fxd_list_from(dir, want, 0u, names, sizes, cap);
}

/* ---- menu rows ---- */
#define ROW_BYTES 128u
typedef struct {
    char text[ROW_BYTES];
    uint32_t dirty, presses, handle;
} Row;
static Row rows[3];
static uint32_t shown, gate_handle, gate_wanted, status_visible;
enum { RATE_STEPS = 4u, RATE_ROWS = 2u * RATE_STEPS };
static uint32_t rates[RATE_ROWS], picked_rate, grades[3], picked_grade, controls;

void fxh_rows2(uint32_t row, const char *a, const char *b)
{
    if (row >= 3u) return;
    char t[ROW_BYTES];
    uint32_t n = 0;
    for (uint32_t k = 0; k < 2u; ++k)
        for (const char *s = k ? b : a; s && *s && n + 1u < ROW_BYTES; ++s) t[n++] = *s;
    while (n && ((uint8_t)t[n - 1u] & 0xc0u) == 0x80u && n + 1u == ROW_BYTES) --n;
    t[n] = 0;
    uint32_t same = 1u;
    for (uint32_t i = 0; i <= n; ++i) if (rows[row].text[i] != t[i]) { same = 0u; rows[row].text[i] = t[i]; }
    if (!same) rows[row].dirty = 1u;
}
void fxh_row(uint32_t row, const char *utf8) { fxh_rows2(row, utf8, 0); }
uint32_t fxh_presses(uint32_t row) { return row < 3u ? rows[row].presses : 0u; }

/* where the value starts, 0 when the text has none; *name: length of the name */
static uint32_t split(const char *t, uint32_t *name)
{
    for (uint32_t i = 0; t[i]; ++i)
        if (t[i] == ':' && t[i + 1u] == ' ' && t[i + 2u]) { *name = i; return i + 2u; }
    uint32_t n = 0;
    while (t[n]) ++n;
    if (n && t[n - 1u] == ':') --n;
    *name = n;
    return 0u;
}
/* at most `most` characters: the Port refuses a row whose text is longer than its place on the screen */
static void utf16(uint16_t *o, uint32_t cap, uint32_t most, const char *s, uint32_t n)
{
    uint32_t k = 0, i = 0;
    while (i < n && s[i] && k < most) {
        uint32_t c = (uint8_t)s[i++];
        if (c >= 0xe0u && s[i] && s[i + 1u]) {
            c = (c & 15u) << 12 | ((uint32_t)s[i] & 63u) << 6 | ((uint32_t)s[i + 1u] & 63u); i += 2u;
        } else if (c >= 0xc0u && s[i]) { c = (c & 31u) << 6 | ((uint32_t)s[i] & 63u); i += 1u; }
        else if (c >= 0x80u) c = '?';
        o[k++] = (uint16_t)c;
    }
    while (k < cap) o[k++] = 0u;
}
static uint32_t length(const char *s) { uint32_t n = 0; while (s[n]) ++n; return n; }

/* A handle confirms a registration. Never use a truncated or missing handle. */
static int bind_row(uint32_t op, const void *q, uint32_t size, uint32_t *handle)
{
    for (uint32_t t = 0; t < MENU_TRIES && !stop; ++t) {
        const FxServiceReply *r;
        FxResult e = fxh_call(menu, op, q, size, &r);
        if (e == FX_BUSY) { idle(100u); continue; }
        if (e != FX_OK || !r->value[0] || r->value[0] > UINT32_MAX) return 0;
        *handle = (uint32_t)r->value[0];
        return 1;
    }
    return 0;
}

static int unbind(uint32_t *handle, int v3)
{
    if (!*handle) return 1;
    const uint32_t h[2] = {*handle, 0u};
    const uint32_t op = v3 ? FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER) : MENU2_OP(MENU2_UNREGISTER);
    for (uint32_t n = 0; n < MENU_TRIES && !stop; ++n) {
        FxResult e = fxh_call(menu, op, h, v3 ? 4u : 8u, 0);
        if (e == FX_BUSY) { idle(100u); continue; }
        if (e != FX_OK && e != FX_EMPTY && e != FX_STALE) return 0;
        *handle = 0u;
        return 1;
    }
    return 0;
}

static FxResult menu2_event(uint32_t handle, uint32_t *value)
{
    const uint32_t h[2] = {handle, 0u};
    const FxServiceReply *r;
    FxResult result = fxh_call(menu, MENU2_OP(MENU2_EVENT), h, (uint32_t)sizeof h, &r);
    if (result != FX_OK) return result;
    uint32_t event[4];
    if (r->bytes != sizeof event) return FX_INTEGRITY;
    for (uint32_t i = 0; i < sizeof event; ++i) ((uint8_t *)event)[i] = r->data[i];
    if (event[0] != handle || event[1] != 1u || event[2] > 1u || event[3]) return FX_INTEGRITY;
    *value = event[2];
    return FX_OK;
}

static void fill_options(uint16_t (*o)[MENU2_OPTION], uint32_t i)
{
    uint32_t n;
    const char *t = rows[i].text;
    const char *v = t + split(t, &n);
    utf16(o[0], MENU2_OPTION, MENU2_OPTION_MAX, v, length(v));
}

static int update_row(uint32_t i, uint32_t visible)
{
    Menu2Update u = {.handle = rows[i].handle, .visible = visible, .enabled = visible};
    fill_options(u.options, i);
    if (fxh_call(menu, MENU2_OP(MENU2_UPDATE), &u, sizeof u, 0) != FX_OK) return 0;
    rows[i].dirty = 0u;
    return 1;
}

static int remove_inactive(void)
{
    int done = 1;
    if (!(controls & 1u)) {
        picked_rate = 0u;
        for (uint32_t i = 0; i < RATE_ROWS; ++i) done &= unbind(&rates[i], 1);
    }
    if (!(controls & 2u)) {
        picked_grade = 0u;
        for (uint32_t i = 0; i < 3u; ++i) done &= unbind(&grades[i], 1);
    }
    return done;
}

int fxh_gate_enabled(void)
{
    if (!shown || stop) return 0;
    /* A failed hide must not make the next ON look like an already enabled gate. */
    if (!gate_wanted && status_visible) {
        if (!update_row(2u, 0u)) return 0;
        status_visible = 0u;
    }
    if (!controls && !remove_inactive()) return 0;
    uint32_t value;
    /* A pending OFF takes precedence over a choice already read by menu_step. */
    FxResult e = FX_BUSY;
    for (uint32_t n = 0; n < MENU_TRIES && !stop; ++n) {
        e = menu2_event(gate_handle, &value);
        if (e != FX_BUSY) break;
        if (!status_visible) return 0;
        idle(100u);
    }
    if (stop || e == FX_BUSY) return 0;
    if (e == FX_OK) {
        gate_wanted = value;
        /* Drain a rapid ON/OFF before restoring any preferences. */
        if (value && !status_visible) return 0;
    } else if (e != FX_EMPTY) gate_wanted = 0u;
    if (gate_wanted != status_visible) {
        if (gate_wanted && e != FX_EMPTY) return 0;
        if (!update_row(2u, gate_wanted)) return 0;
        status_visible = gate_wanted;
    }
    return status_visible != 0u;
}

/* QUERY_TARGET distinguishes fixed, selectable file-type slots from a Port
 * which only accepts registry entries. Never restore a hidden choice. */
static int fixed_option(uint32_t id)
{
    const FxZ63Menu3TargetQuery q = {sizeof q, FX_Z63_MENU3_VERSION, FX_Z63_M3_NATIVE_ROW,
                                     2u, FX_Z63_M3_PAGE_VIDEO_FILE, id};
    for (uint32_t t = 0; t < MENU_TRIES && !stop; ++t) {
        const FxServiceReply *r;
        FxResult e = fxh_call(menu, FX_Z63_M3_CMD(FX_Z63_MENU3_QUERY_TARGET), &q, sizeof q, &r);
        if (e == FX_BUSY) { idle(100u); continue; }
        FxZ63Menu3TargetInfo info;
        if (e != FX_OK || r->bytes != sizeof info) return 0;
        for (uint32_t i = 0; i < sizeof info; ++i) ((uint8_t *)&info)[i] = r->data[i];
        return info.size == sizeof info && info.version == FX_Z63_MENU3_VERSION &&
               (info.evidence & FX_Z63_M3_EVIDENCE_FIXED) && (info.ops_mask & FX_Z63_M3_CAP_MUTEX_OPTION);
    }
    return 0;
}

static int bind_h265(void)
{
    static const char *const ids[] = {"vidrate.h10.60", "vidrate.h10.45", "vidrate.h10.30", "vidrate.h10.20",
                                      "vidrate.h8.60", "vidrate.h8.45", "vidrate.h8.30", "vidrate.h8.20"};
    static const char *const names[] = {"H.265 10位 60%", "H.265 10位 45%", "H.265 10位 30%", "H.265 10位 20%",
                                        "H.265 8位 60%", "H.265 8位 45%", "H.265 8位 30%", "H.265 8位 20%"};
    static const char *const english[] = {"H.265 10-bit 60%", "H.265 10-bit 45%", "H.265 10-bit 30%", "H.265 10-bit 20%",
                                          "H.265 8-bit 60%", "H.265 8-bit 45%", "H.265 8-bit 30%", "H.265 8-bit 20%"};
    for (uint32_t i = 0; i < RATE_ROWS; ++i)
        if (rates[i] || !fixed_option(FX_Z63_M3_RATE_BASE + i)) return 0;
    for (uint32_t i = 0; i < RATE_ROWS; ++i) {
        FxZ63Menu3Mutex mx = {.size = sizeof mx, .version = FX_Z63_MENU3_VERSION, .group = 2u,
            .page_id = FX_Z63_M3_PAGE_VIDEO_FILE, .group_key = FX_Z63_M3_RATE_GROUP,
            .option_id = FX_Z63_M3_RATE_BASE + i, .order = (int32_t)(20u + i), .flags = FX_Z63_M3_FLAG_KEEP_GATE,
            .help_zh = u"目标码率比例，部分格式受原厂下限限制。", .help_en = u"Target rate. Limits may apply."};
        (void)copy(mx.id, sizeof mx.id, ids[i]);
        utf16(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, MENU2_TITLE_MAX, names[i], length(names[i]));
        utf16(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, MENU2_TITLE_MAX, english[i], length(english[i]));
        if (!bind_row(FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), &mx, sizeof mx, &rates[i])) return 0;
    }
    return 1;
}

static int bind_grades(void)
{
    static const char *const ids[] = {"vidrate.pr422", "vidrate.prlt", "vidrate.prproxy"};
    static const char *const names[] = {"ProRes 422", "ProRes 422 LT", "ProRes 422 Proxy"};
    static const char *const badges[] = {"422", "LT", "PXY"};
    for (uint32_t i = 0; i < 3u; ++i) {
        FxZ63Menu3Mutex mx = {.size = sizeof mx, .version = FX_Z63_MENU3_VERSION, .group = 2u,
            .page_id = FX_Z63_M3_PAGE_VIDEO_FILE, .group_key = 1u, .option_id = FX_Z63_M3_FILE_GRADE_BASE + i,
            .order = (int32_t)(10u + i), .flags = FX_Z63_M3_FLAG_KEEP_GATE,
            .help_zh = u"切换 ProRes 422 压缩档位。", .help_en = u"Pick ProRes 422 grade."};
        (void)copy(mx.id, sizeof mx.id, ids[i]);
        (void)copy(mx.badge, sizeof mx.badge, badges[i]);
        utf16(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, MENU2_TITLE_MAX, names[i], length(names[i]));
        utf16(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, MENU2_TITLE_MAX, names[i], length(names[i]));
        if (!bind_row(FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), &mx, sizeof mx, &grades[i])) return 0;
    }
    return 1;
}

/* Re-registering a live mutex would reuse its handle and accept old queued picks. */
uint32_t fxh_rate_controls(uint32_t mask)
{
    if ((mask & 1u) && !(controls & 1u) && bind_h265()) controls |= 1u;
    if ((mask & 2u) && !(controls & 2u) && !grades[0] && !grades[1] && !grades[2] && bind_grades()) controls |= 2u;
    controls &= mask;
    (void)remove_inactive();
    return controls;
}

uint32_t fxh_grade(void) { return picked_grade; }
uint32_t fxh_rate(void) { return picked_rate ? (picked_rate - 1u) % RATE_STEPS + 1u : 0u; }

static int confirm_option(uint32_t choice, uint32_t *picked, const uint32_t *handles)
{
    if (choice == *picked) return 1;
    /* A saved grade has no preceding key event. Reflect it so the original
     * HQ row can clear it. Also undo a click rejected by the recorder. */
    const FxZ63Menu3SetValue mark = {handles[(choice ? choice : *picked) - 1u], choice != 0u};
    for (uint32_t n = 0; n < MENU_TRIES && !stop; ++n) {
        FxResult e = fxh_call(menu, FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), &mark, sizeof mark, 0);
        if (e == FX_BUSY) { idle(100u); continue; }
        if (e != FX_OK) return 0;
        *picked = choice;
        return 1;
    }
    return 0;
}

int fxh_confirm_grade(uint32_t grade)
{
    return (controls & 2u) && grade <= 3u && confirm_option(grade, &picked_grade, grades);
}

int fxh_confirm_rate(uint32_t rate)
{
    if (!(controls & 1u) || rate > RATE_STEPS) return 0;
    /* Both depths share a preference. Retain the clicked format when possible. */
    uint32_t index = rate && picked_rate > RATE_STEPS ? rate + RATE_STEPS : rate;
    return confirm_option(index, &picked_rate, rates);
}

static int grade_event(void)
{
    const FxServiceReply *r;
    FxZ63Menu3Event ev;
    if (fxh_call(menu, FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0, 0u, &r) != FX_OK ||
        r->bytes != sizeof ev) return 0;
    for (uint32_t i = 0; i < sizeof ev; ++i) ((uint8_t *)&ev)[i] = r->data[i];
    if (ev.group != 2u || ev.page_id != FX_Z63_M3_PAGE_VIDEO_FILE || !ev.handle || ev.reserved) return 0;
    if (controls & 1u) for (uint32_t i = 0; i < RATE_ROWS; ++i) {
        if (ev.handle != rates[i]) continue;
        if (ev.kind == FX_Z63_M3_EV_MUTEX_SELECT && ev.row_or_option == FX_Z63_M3_RATE_BASE + i)
            picked_rate = i + 1u;
        else if (ev.kind == FX_Z63_M3_EV_STOCK_SELECT &&
                 (ev.row_or_option == FX_Z63_M3_ROW_H265_10 || ev.row_or_option == FX_Z63_M3_ROW_H265_8 ||
                  ev.row_or_option == 0x30f8u || ev.row_or_option == 0x30f9u)) picked_rate = 0u;
        else return 0;
        ++rows[0].presses;
        return 1;
    }
    if (!(controls & 2u)) return 0;
    for (uint32_t i = 0; i < 3u; ++i) {
        if (ev.handle != grades[i]) continue;
        if (ev.kind == FX_Z63_M3_EV_MUTEX_SELECT && ev.row_or_option == FX_Z63_M3_FILE_GRADE_BASE + i)
            picked_grade = i + 1u;
        /* The native confirm path uses 0 for HQ. Some Ports send its original row id. */
        else if (ev.kind == FX_Z63_M3_EV_STOCK_SELECT &&
                 (!ev.row_or_option || ev.row_or_option == FX_Z63_M3_ROW_PRORES_HQ)) picked_grade = 0u;
        else return 0;
        ++rows[1].presses;
        return 1;
    }
    return 0;
}

static int menu_step(void)
{
    if (!shown || !status_visible || !gate_wanted || stop) return 0;
    if (rows[2].dirty) (void)update_row(2u, 1u);
    return controls && grade_event();
}

int fxh_rows_show(void)
{
    if (shown) return 1;
    const FxServiceReply *r;
    for (uint32_t t = 0; t < MENU_TRIES && !stop; ++t) {
        FxResult e = menu ? FX_OK : fxh_open_service("z63.menu", 1u, &menu);
        if (e == FX_OK) e = fxh_call(menu, MENU2_OP(MENU2_PLACES), 0, 0u, &r);
        if (e == FX_BUSY) { idle(100u); continue; }
        if (e != FX_OK || !(r->value[0] & (1u << FXH_PLACE_VIDEO))) return 0;
        Menu2Row status = {.size = sizeof status, .version = MENU2_VERSION, .id = "vidrate.status",
            .place = FXH_PLACE_VIDEO, .control = MENU2_STATUS, .order = 101,
            .title_zh = u"码率状态", .title_en = u"Rate status", .option_count = 1u,
            .help_zh = u"显示编码目标，成片码率以文件为准。", .help_en = u"Target, not file bitrate."};
        fill_options(status.options, 2u);
        if (!bind_row(MENU2_OP(MENU2_REGISTER), &status, sizeof status, &rows[2].handle)) return 0;
        Menu2Row gate = {.size = sizeof gate, .version = MENU2_VERSION, .id = "vidrate.gate",
            .place = FXH_PLACE_VIDEO, .control = MENU2_TOGGLE, .order = 100, .visible = 1u, .enabled = 1u};
        utf16(gate.title_zh, MENU2_TEXT, MENU2_TITLE_MAX, cfg->title, length(cfg->title));
        utf16(gate.title_en, MENU2_TEXT, MENU2_TITLE_MAX, cfg->title_en, length(cfg->title_en));
        utf16(gate.help_zh, MENU2_HELP, 30u, cfg->help_zh, length(cfg->help_zh));
        utf16(gate.help_en, MENU2_HELP, 30u, cfg->help_en, length(cfg->help_en));
        if (bind_row(MENU2_OP(MENU2_REGISTER), &gate, sizeof gate, &gate_handle)) {
            shown = 1u;
            return 1;
        }
        (void)unbind(&rows[2].handle, 0);
        return 0;
    }
    return 0;
}

void fxh_sleep(uint32_t ms)
{
    static uint32_t before;
    const uint64_t until = now_ms + ms;
    if (ms <= 2u && calls != before) {                        /* its service calls already let others run */
        (void)menu_step();
        before = calls;
        return;
    }
    before = calls;
    do {
        if (menu_step()) break;
        if (now_ms < until || !ms) idle(until - now_ms > 25u && now_ms < until ? 25u : 1u);
    } while (!stop && now_ms < until);
}
/* A service that touches the card or the menu answers only once the camera is ready for it. */
int fxh_wait_ui(uint32_t max_ms)
{
    const uint64_t until = now_ms + max_ms;
    while (!stop) {
        if (card_ready()) return 1;
        if (now_ms >= until) return 0;
        idle(200u);
    }
    return 0;
}

/* ---- log ---- */
static char log_buf[FXH_LOG_BYTES];
static uint32_t log_len;
void fxh_log_clear(void) { log_len = 0u; }
void fxh_log(const char *text) { while (*text && log_len < sizeof log_buf - 1u) log_buf[log_len++] = *text++; }
void fxh_log_num(const char *text, uint64_t value)
{
    char t[32];
    fxh_log(text); (void)fxh_num(t, value); fxh_log(t); fxh_log("\r\n");
}
void fxh_log_hex(const char *text, uint64_t value)
{
    char t[32];
    fxh_log(text); fxh_log("0x"); (void)fxh_hex(t, value, value >> 32 ? 16u : 8u); fxh_log(t); fxh_log("\r\n");
}
void fxh_log_save(void)
{
    char name[24], *o = name;
    for (const char *s = cfg->id; *s && o < name + 12; ++s) *o++ = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
    (void)fxh_put(o, ".LOG");
    (void)fxh_save(name, log_buf, log_len);
}

/* ---- struct host ---- */
static int h_seek(int fd, int64_t offset) { const int64_t r = fxh_seek(fd, offset); return r < 0 || r > 0x7fffffff ? -1 : (int)r; }
static int32_t h_menu(const char *t, const char *const *r, uint32_t n, uint32_t s) { (void)t; (void)r; (void)n; (void)s; return HOST_BACK; }
static int h_patch(void *address, const void *bytes, uint32_t len) { (void)address; (void)bytes; (void)len; return -1; }
void fxh_fill_host(struct host *h)
{
    h->open = fxh_open; h->read = fxh_read; h->write = fxh_write; h->seek = h_seek; h->close = fxh_close;
    h->dir_names = 0; h->menu = h_menu; h->sleep_ms = fxh_sleep; h->patch_code = h_patch;
    h->autorun_listed = 1; h->autorun = 1;
    h->card_root[0] = 'A'; h->card_root[1] = ':'; h->card_root[2] = '\\'; h->card_root[3] = 0;
    h->folder = "FENESTRA";
}

/* ---- text ---- */
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
char *fxh_num(char *o, uint64_t v)
{
    char t[24];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}
char *fxh_hex(char *o, uint64_t v, uint32_t digits)
{
    while (digits) *o++ = "0123456789abcdef"[v >> (4u * --digits) & 15u];
    *o = 0;
    return o;
}
