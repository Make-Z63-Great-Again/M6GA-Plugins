#include "np3_card.h"

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

/* NP3/ plus the component and NUL must fit FxFileRequest.name[64]. */
static int valid_filename(const char *s)
{
    unsigned n = 0;
    while (n < NP3_NAME_BYTES && s[n]) {
        unsigned char ch = (unsigned char)s[n++];
        if (ch < 32 || ch > 126 || ch == '/' || ch == '\\' || ch == ':' ||
            ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|')
            return 0;
    }
    return n > 4 && n < NP3_NAME_BYTES && s[0] != ' ' && s[n-4] == '.' &&
           lower(s[n-3]) == 'n' && lower(s[n-2]) == 'p' && s[n-1] == '3';
}

static int compare(const char *a, const char *b)
{
    int tie = 0;
    while (*a || *b) {
        int diff = lower(*a) - lower(*b);
        if (diff) return diff;
        if (!tie) tie = *a - *b;
        ++a;
        ++b;
    }
    return tie;
}

/* Keep the lexicographically first 1024 even if enumeration order changes. */
static void insert_entry(Np3Card *c, const uint8_t *data)
{
    FxFileDirectoryEntry e;
    for (unsigned i = 0; i < sizeof e; ++i) ((uint8_t *)&e)[i] = data[i];
    if ((e.attributes & 0x18u) || !e.bytes || e.bytes > NP3_MAX_BYTES) return;
    char name[NP3_NAME_BYTES] = {0};
    for (unsigned i = 0; i < NP3_NAME_BYTES && e.name[i]; ++i) {
        if (e.name[i] > 126) return;
        name[i] = (char)e.name[i];
    }
    if (!valid_filename(name)) return;
    uint32_t lo = 0, hi = c->count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        int cmp = compare(name, c->names[mid]);
        if (!cmp) return;
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    if (c->count < NP3_CARD_LIMIT) ++c->count;
    else {
        c->truncated = 1;
        if (lo == NP3_CARD_LIMIT) return;
    }
    for (uint32_t i = c->count - 1; i > lo; --i) {
        c->sizes[i] = c->sizes[i-1];
        for (unsigned j = 0; j < NP3_NAME_BYTES; ++j) c->names[i][j] = c->names[i-1][j];
    }
    c->sizes[lo] = (uint16_t)e.bytes;
    for (unsigned j = 0; j < NP3_NAME_BYTES; ++j) c->names[lo][j] = name[j];
}

void np3_card_scan(Np3Card *c)
{
    if (!c || c->op) return;
    c->count = c->truncated = c->bytes = 0;
    c->result = FX_OK;
    c->op = FX_FILE_DIRECTORY_OPEN;
}

void np3_card_load(Np3Card *c, uint32_t index)
{
    if (!c || c->op) return;
    c->bytes = c->filled = 0;
    c->index = index;
    c->result = FX_OK;
    c->op = FX_FILE_OPEN;
}

static uint32_t read_size(const Np3Card *c)
{
    uint32_t left = c->sizes[c->index] - c->filled;
    if (!left) return 1; /* Probe EOF, including at the buffer limit. */
    return left > FX_SERVICE_BYTES ? FX_SERVICE_BYTES : left;
}

static FxResult submit(Np3Card *c, FxSdkClient *client, const FxServiceModule *api,
                       uint64_t binding)
{
    if (c->op == FX_FILE_DIRECTORY_OPEN)
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, c->op, 0, "NP3", sizeof "NP3");
    if (c->op == FX_FILE_DIRECTORY_NEXT || c->op == FX_FILE_DIRECTORY_CLOSE)
        return fx_sdk_platform(client, api, FX_BIND_CALL, binding, c->op, c->handle, 0, 0);

    FxFileRequest req = {0};
    req.handle = c->handle;
    if (c->op == FX_FILE_OPEN) {
        uint32_t i = c->index;
        if (i >= c->count || i >= NP3_CARD_LIMIT || !valid_filename(c->names[i]) ||
            !c->sizes[i] || c->sizes[i] > NP3_MAX_BYTES) return FX_ARGUMENT;
        req.mode = FX_FILE_READ_ONLY;
        req.name[0] = 'N'; req.name[1] = 'P'; req.name[2] = '3'; req.name[3] = '/';
        for (unsigned j = 0; c->names[i][j]; ++j) req.name[4+j] = c->names[i][j];
    } else if (c->op == FX_FILE_READ) {
        req.bytes = read_size(c);
    } else if (c->op != FX_FILE_CLOSE) return FX_STATE;
    return fx_sdk_platform(client, api, FX_BIND_CALL, binding, c->op, 0, &req, sizeof req);
}

static FxResult finish(Np3Card *c, FxResult result)
{
    if (c->result == FX_INTERRUPTED) result = FX_INTERRUPTED;
    if (result != FX_OK && c->op >= FX_FILE_DIRECTORY_OPEN)
        c->count = c->truncated = 0;
    c->handle = c->op = 0;
    c->result = result;
    return result;
}

static FxResult consume(Np3Card *c, const FxServiceReply *r, FxResult rc)
{
    if (rc == FX_OK) rc = (FxResult)r->result;
    if (c->op == FX_FILE_CLOSE || c->op == FX_FILE_DIRECTORY_CLOSE) {
        if (rc != FX_OK) return finish(c, rc == FX_BUSY ? FX_CLOSE : rc);
        if (c->result == FX_OK && c->op == FX_FILE_CLOSE) {
            if (!np3_parse(c->data, c->filled, &c->recipe)) return finish(c, FX_INTEGRITY);
            c->bytes = c->filled;
        }
        return finish(c, c->result);
    }
    if (c->op == FX_FILE_OPEN || c->op == FX_FILE_DIRECTORY_OPEN) {
        if (rc != FX_OK) return rc == FX_BUSY ? FX_BUSY : finish(c, rc);
        c->handle = r->value[0];
        if (!c->handle) return finish(c, FX_INTEGRITY);
        c->op = c->op == FX_FILE_OPEN ? FX_FILE_READ : FX_FILE_DIRECTORY_NEXT;
        return FX_BUSY;
    }
    if (c->result == FX_INTERRUPTED || rc == FX_BUSY) return FX_BUSY;
    if (c->op == FX_FILE_DIRECTORY_NEXT) {
        if (rc == FX_EMPTY) c->op = FX_FILE_DIRECTORY_CLOSE;
        else if (rc != FX_OK) c->result = rc;
        else if (r->bytes != sizeof(FxFileDirectoryEntry)) c->result = FX_INTEGRITY;
        else insert_entry(c, r->data);
    } else {
        if (rc != FX_OK) c->result = rc;
        else if (r->bytes > read_size(c)) c->result = FX_INTEGRITY;
        else if (c->filled == c->sizes[c->index]) {
            if (r->bytes) c->result = FX_BOUNDS;
            c->op = FX_FILE_CLOSE;
        } else if (!r->bytes) c->result = FX_INTEGRITY;
        else {
            for (unsigned i = 0; i < r->bytes; ++i) c->data[c->filled++] = r->data[i];
        }
    }
    return FX_BUSY;
}

FxResult np3_card_step(Np3Card *c, FxSdkClient *client, const FxServiceModule *api,
                       uint64_t binding, int cancel)
{
    if (!c || !client || !api || !api->exchange || !binding || api->service_abi != FX_SERVICE_ABI)
        return FX_ARGUMENT;
    if (cancel) c->result = FX_INTERRUPTED;
    if (client->pending && client->pending != c->pending) return FX_BUSY;
    if (!c->op) return c->result;
    if (c->pending) {
        FxServiceReply reply;
        FxResult rc = fx_sdk_take(client, api, &reply);
        if (rc == FX_BUSY) return FX_BUSY;
        /* The SDK leaves an oversized, sequence-matched reply pending. */
        if (rc == FX_INTEGRITY) client->pending = 0;
        c->pending = 0;
        rc = consume(c, &reply, rc);
        if (rc != FX_BUSY) return rc;
        if (c->result == FX_OK && (c->op == FX_FILE_READ || c->op == FX_FILE_DIRECTORY_NEXT))
            return FX_BUSY; /* Yield the exchange between chunks/entries. */
    }
    if (c->result != FX_OK) {
        if (!c->handle) return finish(c, c->result);
        c->op = c->op == FX_FILE_DIRECTORY_NEXT || c->op == FX_FILE_DIRECTORY_CLOSE
              ? FX_FILE_DIRECTORY_CLOSE : FX_FILE_CLOSE;
    }
    FxResult rc = submit(c, client, api, binding);
    if (rc != FX_OK) return finish(c, rc);
    c->pending = client->pending;
    return FX_BUSY;
}
