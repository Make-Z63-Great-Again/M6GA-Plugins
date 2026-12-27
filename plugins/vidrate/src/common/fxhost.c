/* See fxhost.h (portable host).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxhost.h"
#include "menu2.h"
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
static uint64_t card;
static uint64_t now_ms, wake_ms;
static uint32_t started, ended, stop, waiting, calls;
static uint8_t stack[FXH_STACK_BYTES] __attribute__((aligned(16)));
static void *body_sp, *entry_sp;

static void give_back(void) { fxh_switch(&body_sp, entry_sp); }

static void first(void)
{
    cfg->body();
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
    if (ended || (stop && !started)) return 0;
    if (!started) { started = 1u; cfg = config; prepare(); }
    fxh_switch(&entry_sp, body_sp);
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
    uint32_t dirty, presses, handle, valued;
    uint16_t name[MENU2_TEXT];                               /* as registered with z63.menu */
} Row;
static Row rows[FXH_ROWS_MAX];
static uint32_t shown, menu_kind, turn, polled;                       /* menu_kind: 1 z63.menu v2, 2 standard controls */
static uint64_t menu;
static uint32_t page_handle, gate_handle, gate_wanted, page_visible;

void fxh_rows2(uint32_t row, const char *a, const char *b)
{
    if (row >= FXH_ROWS_MAX) return;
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
uint32_t fxh_presses(uint32_t row) { return row < FXH_ROWS_MAX ? rows[row].presses : 0u; }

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
static void utf8_cut(char *o, uint32_t cap, const char *s, uint32_t n)
{
    if (n > cap - 1u) { n = cap - 1u; while (n && ((uint8_t)s[n] & 0xc0u) == 0x80u) --n; }
    for (uint32_t i = 0; i < cap; ++i) o[i] = i < n ? s[i] : 0;
}
static uint32_t length(const char *s) { uint32_t n = 0; while (s[n]) ++n; return n; }

static void menu2_id(char *o, uint32_t row)                   /* "<id>.menu", "<id>.r0" */
{
    uint32_t n = 0;
    while (cfg->id[n] && n < 16u) { o[n] = cfg->id[n]; ++n; }
    const char *s = row == UINT32_MAX ? ".menu" : row == FXH_ROWS_MAX ? ".gate" : ".r";
    while (*s) o[n++] = *s++;
    if (row < FXH_ROWS_MAX) o[n++] = (char)('0' + row);
    while (n < MENU2_ID) o[n++] = 0;
}
static void blank(void *p, uint32_t n) { for (uint32_t i = 0; i < n; ++i) ((uint8_t *)p)[i] = 0u; }

static FxResult menu2_top(int gate, uint32_t *handle)
{
    static Menu2Row q;
    blank(&q, (uint32_t)sizeof q);
    q.size = (uint32_t)sizeof q; q.version = MENU2_VERSION;
    menu2_id(q.id, gate ? FXH_ROWS_MAX : UINT32_MAX);
    q.place = gate ? cfg->gate_place : cfg->place;
    q.control = gate ? MENU2_TOGGLE : MENU2_SUBPAGE;
    q.order = 100;
    utf16(q.title_zh, MENU2_TEXT, MENU2_TITLE_MAX, cfg->title, length(cfg->title));
    const char *en = cfg->title_en ? cfg->title_en : cfg->id;
    utf16(q.title_en, MENU2_TEXT, MENU2_TITLE_MAX, en, length(en));
    const char *zh = gate && cfg->gate_help_zh ? cfg->gate_help_zh : cfg->help_zh;
    const char *help = gate && cfg->gate_help_en ? cfg->gate_help_en : cfg->help_en;
    if (zh) utf16(q.help_zh, MENU2_HELP, 30u, zh, length(zh));
    if (help) utf16(q.help_en, MENU2_HELP, 30u, help, length(help));
    q.visible = q.enabled = gate || !cfg->gate_place;
    const FxServiceReply *reply;
    FxResult r = fxh_call(menu, MENU2_OP(MENU2_REGISTER), &q, (uint32_t)sizeof q, &reply);
    if (r == FX_OK) {
        *handle = (uint32_t)reply->value[0];
        if (!*handle || *handle != reply->value[0]) return FX_INTEGRITY;
    }
    return r;
}
static FxResult menu2_remove(uint32_t handle)
{
    const uint32_t h[2] = {handle, 0u};
    return fxh_call(menu, MENU2_OP(MENU2_UNREGISTER), h, (uint32_t)sizeof h, 0);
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

int fxh_gate_enabled(void)
{
    if (!cfg->gate_place) return 1;
    if (!gate_handle || !page_handle || stop) return 0;
    uint32_t value;
    FxResult result = menu2_event(gate_handle, &value);
    if (result == FX_OK) {
        gate_wanted = value;
        /* A queued OFF must win before an ON can restore saved settings. */
        if (value && !page_visible) return 0;
    } else if (result != FX_EMPTY && result != FX_BUSY) gate_wanted = 0u;
    if (page_visible != gate_wanted) {
        if (gate_wanted) {
            if (result != FX_EMPTY) return 0;
            for (uint32_t i = 0; i < cfg->rows; ++i) {
                if (cfg->status_rows >> i & 1u) continue;
                if (menu2_event(rows[i].handle, &value) != FX_EMPTY) return 0;
            }
        }
        Menu2Update upd = {.handle = page_handle, .visible = gate_wanted, .enabled = gate_wanted};
        if (fxh_call(menu, MENU2_OP(MENU2_UPDATE), &upd, (uint32_t)sizeof upd, 0) != FX_OK) return 0;
        page_visible = gate_wanted;
    }
    return page_visible != 0u;
}

static void menu2_options(uint16_t (*o)[MENU2_OPTION], const char *t, uint32_t at)
{
    for (uint32_t i = 0; i < 2u; ++i) utf16(o[i], MENU2_OPTION, MENU2_OPTION_MAX, t + at, length(t + at));
}
static FxResult menu2_row(uint32_t i)
{
    Row *w = &rows[i];
    static Menu2Row q;
    static uint16_t name[MENU2_TEXT];
    const uint32_t status = cfg->status_rows >> i & 1u;
    uint32_t n, at = split(w->text, &n);
    if (status) {                                             /* one fixed name, so that the row stays where it is */
        const char *word = (cfg->row_titles && cfg->row_titles[i]) ? cfg->row_titles[i] : "状态";
        const uint32_t wlen = length(word);
        uint32_t k = 0;
        while (word[k] && w->text[k] == word[k]) ++k;
        if (!cfg->row_titles || !cfg->row_titles[i])
            at = !word[k] && at == k + 2u ? at : 0u;
        utf16(name, MENU2_TEXT, MENU2_TITLE_MAX, word, wlen);
    } else utf16(name, MENU2_TEXT, MENU2_TITLE_MAX, w->text, n);
    const uint32_t valued = at != 0u || status;
    uint32_t same = w->handle != 0u && w->valued == valued;
    for (uint32_t k = 0; k < MENU2_TEXT; ++k) if (name[k] != w->name[k]) same = 0u;
    if (same) {
        static Menu2Update u;
        if (!valued) return FX_OK;
        blank(&u, (uint32_t)sizeof u);
        u.handle = w->handle; u.visible = u.enabled = 1u;
        menu2_options(u.options, w->text, at);
        if (status) blank(u.options[1], sizeof u.options[1]);
        return fxh_call(menu, MENU2_OP(MENU2_UPDATE), &u, (uint32_t)sizeof u, 0);
    }
    if (w->handle) {                                          /* the name of a row cannot be changed */
        const FxResult e = menu2_remove(w->handle);
        if (e != FX_OK) return e;
        w->handle = 0u;
    }
    blank(&q, (uint32_t)sizeof q);
    q.size = (uint32_t)sizeof q; q.version = MENU2_VERSION;
    menu2_id(q.id, i);
    q.place = MENU2_OWN_PAGE; q.order = (int32_t)(i + 1u) * 10;
    for (uint32_t k = 0; k < MENU2_TEXT; ++k) q.title_zh[k] = q.title_en[k] = w->name[k] = name[k];
    if (cfg->row_help_zh && cfg->row_help_zh[i])
        utf16(q.help_zh, MENU2_HELP, 30u, cfg->row_help_zh[i], length(cfg->row_help_zh[i]));
    if (cfg->row_help_en && cfg->row_help_en[i])
        utf16(q.help_en, MENU2_HELP, 30u, cfg->row_help_en[i], length(cfg->row_help_en[i]));
    /* a pressable row with a value is a choice between twice the same text: each press is one event */
    q.control = status ? MENU2_STATUS : valued ? MENU2_CHOICE : MENU2_ACTION;
    q.option_count = status ? 1u : valued ? 2u : 0u;
    if (valued) menu2_options(q.options, w->text[at] ? w->text : "-", at);
    if (status) for (uint32_t k = 0; k < MENU2_OPTION; ++k) q.options[1][k] = 0u;
    q.visible = q.enabled = 1u;
    const FxServiceReply *r;
    const FxResult e = fxh_call(menu, MENU2_OP(MENU2_REGISTER), &q, (uint32_t)sizeof q, &r);
    if (e == FX_OK) {
        if (!r->value[0] || r->value[0] > UINT32_MAX) return FX_INTEGRITY;
        w->handle = (uint32_t)r->value[0]; w->valued = valued;
    }
    return e;
}

static FxResult standard(uint32_t id, uint32_t kind, const char *name, uint32_t n, const char *value)
{
    FxUiControl c = {.abi = 1u, .bytes = sizeof c, .id = id, .parent = id == 1u ? 0u : 1u, .kind = kind,
                     .flags = FX_UI_VISIBLE | FX_UI_ENABLED};
    utf8_cut(c.label, sizeof c.label, name, n);
    if (value) utf8_cut(c.text, sizeof c.text, value, length(value));
    const FxResult r = fx_sdk_ui(&client, api, &c);
    return r == FX_OK ? finish() : r;
}
static FxResult draw(uint32_t i)
{
    if (menu_kind == 1u) return menu2_row(i);
    uint32_t n;
    const uint32_t at = split(rows[i].text, &n);
    return standard(i + 2u, FX_UI_ACTION, rows[i].text, n, at ? rows[i].text + at : 0);
}

static int menu_step(void)                                   /* flush changed rows or poll for presses */
{
    if (!shown) return 0;
    uint32_t flushed = 0u;
    for (uint32_t i = cfg->rows < FXH_ROWS_MAX ? cfg->rows : FXH_ROWS_MAX; i-- > 0u; ) {
        if (!rows[i].dirty) continue;
        rows[i].dirty = 0u;
        const FxResult e = draw(i);
        if (e == FX_BUSY || e == FX_TIMEOUT) rows[i].dirty = 1u;
        flushed = 1u;
    }
    if (flushed) return 0;
    /* an empty answer costs the module a whole period of the Core, so a working body is not asked too often */
    if ((uint32_t)now_ms - polled < 25u) return 0;
    polled = (uint32_t)now_ms;
    if (menu_kind == 1u) {
        if (gate_handle && !page_visible) return 0;
        const uint32_t total = cfg->rows < FXH_ROWS_MAX ? cfg->rows : FXH_ROWS_MAX;
        for (uint32_t k = 0u; k < total; ++k) {
            const uint32_t i = turn++ % total;
            if (!rows[i].handle || (cfg->status_rows >> i & 1u)) continue;
            uint32_t value;
            if (menu2_event(rows[i].handle, &value) == FX_OK) {
                rows[i].presses++;
                return 1;
            }
            return 0;
        }
        return 0;
    }
    if (fx_sdk_events(&client, api) != FX_OK || finish() != FX_OK || answer.bytes < sizeof(FxUiEvent)) return 0;
    FxUiEvent v;
    for (uint32_t i = 0; i < sizeof v; ++i) ((uint8_t *)&v)[i] = answer.data[i];
    if (v.event == FX_INPUT_ACTIVATE && v.control >= 2u && v.control - 2u < cfg->rows) {
        rows[v.control - 2u].presses++;
        return 1;
    }
    return 0;
}

int fxh_rows_show(void)
{
    if (!cfg->rows || shown) return shown != 0u;
    if (cfg->rows > FXH_ROWS_MAX) return 0;
    for (uint32_t t = 0; t < BUSY_TRIES && !stop; ++t) {
        const FxServiceReply *r;
        if (!menu) {
            static uint64_t found;
            FxResult o = found ? FX_OK : fxh_open_service("z63.menu", 1u, &found);
            if (o == FX_OK) o = fxh_call(found, MENU2_OP(MENU2_PLACES), 0, 0u, &r);
            if (o == FX_OK) {
                const uint32_t slots = (1u << FXH_PLACE_NATIVE_VIDEO_FILE) | (1u << MENU2_OWN_PAGE) |
                                       (cfg->gate_place ? 1u << cfg->gate_place : 0u);
                if (cfg->place == FXH_PLACE_NATIVE_VIDEO_FILE && (r->value[0] & slots) != slots) return 0;
                menu = found;
            }
            /* Retry a busy Port. Video choices need the native menu and its child page. */
            else if (o != FX_ARGUMENT && o != FX_CAPABILITY && t < MENU_TRIES) { idle(100u); continue; }
        }
        if (!menu && cfg->place == FXH_PLACE_NATIVE_VIDEO_FILE) return 0;
        const FxResult e = menu ? menu2_top(0, &page_handle) : standard(1u, FX_UI_PAGE, cfg->title, length(cfg->title), 0);
        if (e == FX_OK) {
            menu_kind = menu ? 1u : 2u;
            shown = 1u;
            for (uint32_t i = 0; i < cfg->rows && i < FXH_ROWS_MAX; ++i) rows[i].dirty = 1u;
            (void)menu_step();
            if (cfg->place == FXH_PLACE_NATIVE_VIDEO_FILE) {
                for (uint32_t n = 0; !stop; ++n) {
                    uint32_t pending = 0u, missing = 0u;
                    for (uint32_t i = 0; i < cfg->rows; ++i) {
                        pending |= rows[i].dirty;
                        missing |= !rows[i].dirty && !rows[i].handle;
                    }
                    if (missing) break;
                    if (!pending) {
                        if (!cfg->gate_place) return 1;
                        FxResult g = menu2_top(1, &gate_handle);
                        if (g == FX_OK) return 1;
                        if (g != FX_BUSY) break;
                    }
                    if (n >= MENU_TRIES) break;
                    idle(100u);
                    (void)menu_step();
                }
                shown = 0u;
                for (uint32_t i = 0; i < cfg->rows; ++i) {
                    if (rows[i].handle) (void)menu2_remove(rows[i].handle);
                    rows[i].handle = 0u;
                }
                (void)menu2_remove(page_handle);
                page_handle = 0u;
                return 0;
            }
            return 1;
        }
        if (e != FX_BUSY && e != FX_TIMEOUT && e != FX_INTERRUPTED) return 0;
        idle(100u);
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
