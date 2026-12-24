/* A small Fenestra Core on a PC: calls a portable module's entry the way the worker does (one request per call,
 * reply on a later one) and serves "card.files", "z63.menu" v2 and the standard page from a folder on disk.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * mock <card folder> <card: full|small|port|none> <menu: v2|std> <seconds of camera time> [press <row> at <ms>]...
 *   full   everything card.files describes        small  the same without module buffers
 *   port   what the Z6III C2.01 Port has today: read-only open, read, close, query, folders
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "fenestra_sdk.h"
#include "menu2.h"
#include "mock_core.h"

int fenestra_module_entry(const FxModuleServices *base);

/* ---- the switch between the entry and the body, as Windows fibers ---- */
static void *main_fiber, *body_fiber;
static void *main_mark;
static void CALLBACK fiber(void *start) { ((void (*)(void))start)(); }
static uint64_t start_of(void *load)                          /* the only word set on a fresh stack: x30 */
{
    const uint64_t *s = load;
    for (int i = 0; i < 20; ++i) if (s[i]) return s[i];
    return 0;
}
void fxh_switch(void **save, void *load)
{
    if (!main_fiber) main_fiber = ConvertThreadToFiberEx(0, FIBER_FLAG_FLOAT_SWITCH);
    if (GetCurrentFiber() == main_fiber) {
        if (!body_fiber) body_fiber = CreateFiber(1u << 20, fiber, (void *)(uintptr_t)start_of(load));
        *save = &main_mark;
        SwitchToFiber(body_fiber);
    } else { *save = &body_fiber; SwitchToFiber(main_fiber); }
}

static const char *root, *card, *menu;
static uint64_t now = 5000;
static FxServiceExchange x;
unsigned mock_requests, mock_failures;
#define CHECK(c) do { if (!(c)) { printf("MOCK: line %d: %s\n", __LINE__, #c); ++mock_failures; } } while (0)

static int host_path(const char *in, char *out, size_t cap)
{
    if (in[0] && in[1] == ':') {
        if (in[0] != 'A' && in[0] != 'a') return 0;
        snprintf(out, cap, "%s/%s", root, in + 3);
    } else snprintf(out, cap, "%s/FENESTRA/%s", root, in);
    for (char *c = out; *c; ++c) if (*c == '\\') *c = '/';
    return !strstr(out, "..");
}

typedef struct { FILE *f; int write; HANDLE dir; WIN32_FIND_DATAW d; int more; } H;
static H handles[64];
static int is(const char *s, const char *t) { return !strcmp(s, t); }

static FxResult files(uint64_t op, uint64_t arg3, const FxServiceRequest *q, FxServiceReply *a)
{
    const int port = is(card, "port"), direct = is(card, "full");
    char p[700];
    if (op == FX_FILE_QUERY) {
        FxFileInfo i = {.abi = 1, .bytes = sizeof i, .max_chunk = FX_SERVICE_BYTES - (uint32_t)sizeof(FxFileRequest)};
        for (uint32_t k = 1; k <= 16; ++k) i.operations |= 1u << k;
        if (!direct) i.operations &= ~(1u << 7 | 1u << 8 | 1u << 13 | 1u << 14);
        if (port) i.operations &= ~(1u << 3 | 1u << 5 | 1u << 9 | 1u << 15 | 1u << 16);
        memcpy(a->data, &i, sizeof i); a->bytes = sizeof i;
        return FX_OK;
    }
    if (op == FX_FILE_OPEN || op == FX_FILE_OPEN_EXT) {
        char name[257] = {0}; uint32_t mode;
        if (op == FX_FILE_OPEN) { FxFileRequest r; CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r); mode = r.mode; memcpy(name, r.name, 64); CHECK(!r.handle && !r.bytes); }
        else { FxFilePathRequest r; CHECK(!port && q->bytes == sizeof r); memcpy(&r, q->data, sizeof r); mode = r.mode; memcpy(name, r.name, 256); }
        if (port && mode != FX_FILE_READ_ONLY) return FX_CAPABILITY;
        CHECK(mode == FX_FILE_READ_ONLY || mode == FX_FILE_WRITE_TRUNCATE);
        if (!host_path(name, p, sizeof p)) return FX_ARGUMENT;
        for (int i = 1; i < 64; ++i) if (!handles[i].f && !handles[i].dir) {
            handles[i].f = fopen(p, mode ? "w+b" : "rb");
            if (!handles[i].f) return FX_EMPTY;
            handles[i].write = mode != 0; a->value[0] = (uint64_t)i;
            return FX_OK;
        }
        return FX_BUDGET;
    }
    if (op == FX_FILE_DIRECTORY_OPEN) {
        CHECK(q->bytes && !q->data[q->bytes - 1]);
        if (!host_path((const char *)q->data, p, sizeof p)) return FX_ARGUMENT;
        strcat(p, "/*");
        wchar_t w[700]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 700);
        for (int i = 1; i < 64; ++i) if (!handles[i].f && !handles[i].dir) {
            HANDLE h = FindFirstFileW(w, &handles[i].d);
            if (h == INVALID_HANDLE_VALUE) return FX_EMPTY;
            handles[i].dir = h; handles[i].more = 1; a->value[0] = (uint64_t)i;
            return FX_OK;
        }
        return FX_BUDGET;
    }
    if (op == FX_FILE_DIRECTORY_NEXT || op == FX_FILE_DIRECTORY_CLOSE) {
        CHECK(arg3 && arg3 < 64 && handles[arg3].dir);
        H *h = &handles[arg3];
        if (op == FX_FILE_DIRECTORY_CLOSE) { FindClose(h->dir); memset(h, 0, sizeof *h); return FX_OK; }
        if (!h->more) return FX_EMPTY;
        FxFileDirectoryEntry e = {.bytes = (uint64_t)h->d.nFileSizeHigh << 32 | h->d.nFileSizeLow,
                                  .attributes = h->d.dwFileAttributes & 0x3fu};
        for (int i = 0; i < 255 && h->d.cFileName[i]; ++i) e.name[i] = h->d.cFileName[i];
        memcpy(a->data, &e, sizeof e); a->bytes = sizeof e;
        h->more = FindNextFileW(h->dir, &h->d) != 0;
        return FX_OK;
    }
    if (op == FX_FILE_RENAME) {
        FxFileRename r; char t[700]; CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        if (port) return FX_CAPABILITY;
        return host_path(r.from, p, sizeof p) && host_path(r.to, t, sizeof t) && !rename(p, t) ? FX_OK : FX_IO;
    }
    if (op == FX_FILE_SEEK) {
        FxFileSeekRequest r; CHECK(!port && q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        CHECK(r.handle && r.handle < 64 && handles[r.handle].f && !r.reserved && r.whence <= 2);
        if (_fseeki64(handles[r.handle].f, r.offset, (int)r.whence)) return FX_IO;
        a->value[0] = (uint64_t)_ftelli64(handles[r.handle].f);
        return FX_OK;
    }
    if (op == FX_FILE_READ_MODULE || op == FX_FILE_WRITE_MODULE) {
        FxFileModuleRequest r; CHECK(direct && q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        CHECK(r.handle && r.handle < 64 && handles[r.handle].f && r.bytes);
        H *h = &handles[r.handle];
        CHECK(h->write == (op == FX_FILE_WRITE_MODULE));
        a->value[0] = h->write ? fwrite((void *)(uintptr_t)r.address, 1, r.bytes, h->f) : fread((void *)(uintptr_t)r.address, 1, r.bytes, h->f);
        return FX_OK;
    }
    FxFileRequest r; CHECK(q->bytes >= sizeof r); memcpy(&r, q->data, sizeof r);
    CHECK(r.handle && r.handle < 64 && handles[r.handle].f && !r.name[0]);
    H *h = &handles[r.handle];
    if (op == FX_FILE_CLOSE) { const int bad = fclose(h->f); memset(h, 0, sizeof *h); return bad ? FX_CLOSE : FX_OK; }
    CHECK(r.bytes && r.bytes <= FX_SERVICE_BYTES - sizeof r);
    if (op == FX_FILE_READ) {
        CHECK(q->bytes == sizeof r && !h->write);
        a->bytes = (uint32_t)fread(a->data, 1, r.bytes, h->f); a->value[0] = a->bytes;
        return FX_OK;
    }
    if (op == FX_FILE_WRITE) {
        CHECK(!port && q->bytes == sizeof r + r.bytes && h->write);
        a->value[0] = fwrite(q->data + sizeof r, 1, r.bytes, h->f);
        return FX_OK;
    }
    CHECK(!"known file operation");
    return FX_ARGUMENT;
}

/* ---- menus ---- */
typedef struct { char id[32]; unsigned control, options, events; char title[80], value[80]; int used; } R;
static R rows[33];
static void narrow(const uint16_t *s, char *o) { wchar_t w[64] = {0}; for (int i = 0; i < 63 && s[i]; ++i) w[i] = s[i]; WideCharToMultiByte(CP_UTF8, 0, w, -1, o, 80, 0, 0); }
static unsigned count16(const uint16_t *s, unsigned cap) { unsigned n = 0; while (n < cap && s[n]) ++n; CHECK(n < cap); return n; }
static void show(const char *what, const R *r) { printf("%8.1f s  %-6s %-14s [%u] %s | %s\n", (double)now / 1000.0, what, r->id, r->control, r->title, r->value); }

static FxResult menu2(uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    CHECK(op >> 8 == 2u);
    op &= 255u;
    static int late = -1;                                     /* MOCK_MENU_LATE=n: no answer in time to the first n questions */
    if (late < 0) late = getenv("MOCK_MENU_LATE") ? atoi(getenv("MOCK_MENU_LATE")) : 0;
    if (op == MENU2_PLACES && late > 0) { --late; return late & 1 ? FX_BUSY : FX_TIMEOUT; }
    if (op == MENU2_PLACES) { memset(a->data, 0, 40); a->bytes = 40; return FX_OK; }
    if (op == MENU2_REGISTER) {
        Menu2Row r; CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        CHECK(r.size == sizeof r && r.version == 2 && !r.reserved && r.visible <= 1 && r.enabled <= 1);
        const unsigned tz = count16(r.title_zh, 24), te = count16(r.title_en, 24);
        CHECK(tz && tz <= 16 && te && te <= 16);
        if (r.control == MENU2_CHOICE) CHECK(r.option_count >= 1 && r.option_count <= 4 && r.value < r.option_count);
        else if (r.control == MENU2_STATUS) CHECK(r.option_count == 1 && !r.value);
        else CHECK(!r.option_count);
        for (unsigned i = 0; i < r.option_count; ++i) { const unsigned n = count16(r.options[i], 16); CHECK(n && n <= 12); }
        for (int i = 1; i < 33; ++i) if (rows[i].used && is(rows[i].id, r.id)) return FX_BUSY;
        for (int i = 1; i < 33; ++i) if (!rows[i].used) {
            rows[i] = (R){.used = 1, .control = r.control, .options = r.option_count};
            memcpy(rows[i].id, r.id, 31); narrow(r.title_zh, rows[i].title);
            if (r.option_count) narrow(r.options[0], rows[i].value);
            show("row", &rows[i]); a->value[0] = (uint64_t)i;
            return FX_OK;
        }
        return FX_BUDGET;
    }
    uint32_t h; memcpy(&h, q->data, 4);
    if (!h || h > 32 || !rows[h].used) return FX_STALE;
    if (op == MENU2_UPDATE) {
        Menu2Update u; CHECK(q->bytes == sizeof u); memcpy(&u, q->data, sizeof u);
        CHECK(!u.reserved && u.value < (rows[h].options ? rows[h].options : 2u));
        for (unsigned i = 0; i < rows[h].options; ++i) { const unsigned n = count16(u.options[i], 16); CHECK(n && n <= 12); }
        if (rows[h].options) narrow(u.options[0], rows[h].value);
        show("update", &rows[h]);
        return FX_OK;
    }
    CHECK(q->bytes == 8);
    if (op == MENU2_UNREGISTER) { rows[h].used = 0; return FX_OK; }
    if (op == MENU2_EVENT) { if (!rows[h].events) return FX_EMPTY; --rows[h].events; a->value[0] = 1; return FX_OK; }
    return FX_ARGUMENT;
}
static unsigned std_events[8];
static FxResult ui(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->arg[0] == FX_UI_PUT) {
        FxUiControl c; CHECK(q->bytes == sizeof c); memcpy(&c, q->data, sizeof c);
        CHECK(c.abi == 1 && c.bytes == sizeof c && memchr(c.label, 0, sizeof c.label) && memchr(c.text, 0, sizeof c.text) && c.label[0]);
        printf("%8.1f s  put %u in %u kind %u: %s | %s\n", (double)now / 1000.0, c.id, c.parent, c.kind, c.label, c.text);
        return FX_OK;
    }
    CHECK(q->arg[0] == FX_UI_POLL);
    for (unsigned i = 0; i < 8; ++i) if (std_events[i]) {
        --std_events[i];
        FxUiEvent e = {.event = FX_INPUT_ACTIVATE, .control = i + 2u};
        memcpy(a->data, &e, sizeof e); a->bytes = sizeof e;
        return FX_OK;
    }
    return FX_EMPTY;
}

__attribute__((weak)) FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{ (void)name; (void)op; (void)q; (void)a; return FX_CAPABILITY; }
__attribute__((weak)) void mock_tick(uint64_t ms) { (void)ms; }
static char opened[32][64];

static void serve(void)
{
    const FxServiceRequest *q = &x.request; FxServiceReply *a = &x.reply;
    static uint32_t last;
    if (q->sequence == last) return;
    CHECK(q->sequence == last + 1u && q->bytes <= FX_SERVICE_BYTES && q->generation == 7);
    ++mock_requests;
    memset(a, 0, sizeof *a);
    FxResult r = FX_ARGUMENT;
    if (q->operation == FX_S_QUERY) r = FX_OK;
    else if (q->operation == FX_S_UI) { CHECK(is(menu, "std")); r = ui(q, a); }
    else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *n = (const char *)q->data;
        int have = is(n, "card.files") ? !is(card, "none") : is(n, "z63.menu") ? is(menu, "v2") : mock_service(n, 0, 0, 0) == FX_OK;
        r = have ? FX_BUDGET : FX_CAPABILITY;
        for (int i = 1; have && i < 32; ++i) if (!opened[i][0] || is(opened[i], n)) { strcpy(opened[i], n); a->value[0] = (uint64_t)i; r = FX_OK; break; }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL) {
        const char *n = q->arg[1] < 32 ? opened[q->arg[1]] : "";
        CHECK(n[0]);
        r = is(n, "card.files") ? files(q->arg[2], q->arg[3], q, a) : is(n, "z63.menu") ? menu2(q->arg[2], q, a) : mock_service(n, q->arg[2], q, a);
    } else CHECK(!"known request");
    a->result = (uint32_t)r; last = q->sequence; a->sequence = q->sequence;
}

int main(int n, char **v)
{
    if (n < 5) { printf("usage: mock <card folder> full|small|port|none v2|std <seconds> [press <row> at <ms>]...\n"); return 2; }
    SetConsoleOutputCP(CP_UTF8);
    root = v[1]; card = v[2]; menu = v[3];
    const uint64_t end = now + (uint64_t)atoi(v[4]) * 1000u;
    FxServiceModule api = {.base = {FX_ABI, sizeof api, 0, 0}, .service_abi = FX_SERVICE_ABI, .owner = 3, .generation = 7,
                           .capabilities = 0x370000, .exchange = &x, .event = FX_EVENT_INIT};
    unsigned stopped = 0;
    const DWORD t0 = GetTickCount();
    while (stopped < 200000u) {
        api.time_ms = now;
        const uint32_t before = x.request.sequence;
        const int r = fenestra_module_entry(&api.base);
        if (r) { printf("MOCK: entry returned %d\n", r); return 1; }
        api.event = FX_EVENT_TICK;
        serve();
        /* a served request is followed up at once, an idle module waits its period; computing takes real time */
        const uint64_t real = 5000u + (GetTickCount() - t0);
        if (x.request.sequence == before) now += 33u;
        if (real > now) now = real;
        mock_tick(now);
        for (int i = 5; i + 3 < n; i += 4) if (is(v[i], "press") && now >= (uint64_t)atoi(v[i + 3]) + 5000u) {
            const int row = atoi(v[i + 1]);
            v[i] = "done";
            printf("%8.1f s  press row %d\n", (double)now / 1000.0, row);
            if (is(menu, "std")) ++std_events[row];
            else for (int k = 1; k < 33; ++k) if (rows[k].used && strstr(rows[k].id, ".r") && rows[k].id[strlen(rows[k].id) - 1] == '0' + row) ++rows[k].events;
        }
        if (now >= end) { api.event = FX_EVENT_STOP; ++stopped; if (x.request.sequence == before && stopped > 100u) break; }
    }
    int left = 0;
    for (int i = 1; i < 64; ++i) left += handles[i].f || handles[i].dir;
    CHECK(!left);
    printf("requests %u, files left open %d, failures %u, %.1f s\n", mock_requests, left, mock_failures, (GetTickCount() - t0) / 1000.0);
    return mock_failures != 0u;
}
