#include "np3_card.h"
#include <assert.h>
#define NP3_FIXTURE_ONLY
#include "parse.c"

static Np3Card card;
static FxSdkClient client;
static FxServiceExchange ex;
static FxServiceModule api = { .service_abi = FX_SERVICE_ABI, .generation = 7, .exchange = &ex };
static const uint64_t dir = (UINT64_C(2) << 32) | 1u;
static uint8_t file[NP3_MAX_BYTES];
static uint32_t size;

static FxResult step(int cancel)
{
    uint32_t before = client.sequence;
    FxResult rc = np3_card_step(&card, &client, &api, 42, cancel);
    assert(client.sequence - before <= 1);
    assert(rc == FX_BUSY || !client.pending);
    return rc;
}

/* A ready request is left pending until the simulated provider replies. */
static FxFileRequest expect(uint32_t op)
{
    if (!client.pending) assert(step(0) == FX_BUSY);
    const FxServiceRequest *q = &ex.request;
    assert(client.pending && q->sequence == client.pending && q->generation == 7);
    assert(q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL);
    assert(q->arg[1] == 42 && q->arg[2] == op);
    FxFileRequest req = {0};
    if (op == FX_FILE_DIRECTORY_OPEN) {
        assert(!q->arg[3] && q->bytes == 4 && !memcmp(q->data, "NP3", 4));
    } else if (op == FX_FILE_DIRECTORY_NEXT || op == FX_FILE_DIRECTORY_CLOSE) {
        assert(q->arg[3] == dir && !q->bytes);
    } else {
        assert(op == FX_FILE_OPEN || op == FX_FILE_READ || op == FX_FILE_CLOSE);
        assert(!q->arg[3] && q->bytes == sizeof req);
        memcpy(&req, q->data, sizeof req);
        assert(req.mode == FX_FILE_READ_ONLY && req.handle == (op == FX_FILE_OPEN ? 0u : 3u));
        if (op == FX_FILE_READ) assert(req.bytes && req.bytes <= FX_SERVICE_BYTES);
    }
    assert(step(0) == FX_BUSY && client.pending == q->sequence);
    return req;
}

static FxResult respond(FxResult result, uint64_t handle, const void *p, uint32_t n)
{
    assert(client.pending);
    ex.reply = (FxServiceReply){ .sequence = client.pending, .result = result, .bytes = n };
    ex.reply.value[0] = handle;
    if (p) memcpy(ex.reply.data, p, n);
    return step(0);
}

static void scan(void)
{
    np3_card_scan(&card);
    expect(FX_FILE_DIRECTORY_OPEN);
    assert(respond(FX_OK, dir, NULL, 0) == FX_BUSY);
}

static void entry(const char *s, uint32_t attr, uint64_t n)
{
    FxFileDirectoryEntry e = { .attributes = attr, .bytes = n };
    for (unsigned i = 0; s[i]; ++i) e.name[i] = (uint8_t)s[i];
    expect(FX_FILE_DIRECTORY_NEXT);
    assert(respond(FX_OK, 0, &e, sizeof e) == FX_BUSY);
}

static void end_scan(FxResult close_rc)
{
    expect(FX_FILE_DIRECTORY_NEXT);
    assert(respond(FX_EMPTY, 0, NULL, 0) == FX_BUSY);
    expect(FX_FILE_DIRECTORY_CLOSE);
    assert(respond(close_rc, 0, NULL, 0) == close_rc);
}

static void other_service(void)
{
    assert(!client.pending);
    assert(fx_sdk_platform(&client, &api, FX_BIND_CALL, 77, 5, 0, NULL, 0) == FX_OK);
    uint32_t seq = client.pending;
    ex.reply = (FxServiceReply){ .sequence = seq, .value = {123} };
    assert(step(0) == FX_BUSY && client.pending == seq);
    FxServiceReply r;
    assert(fx_sdk_take(&client, &api, &r) == FX_OK && r.value[0] == 123);
}

static void start_file(uint32_t index, const char *path)
{
    np3_card_load(&card, index);
    FxFileRequest q = expect(FX_FILE_OPEN);
    assert(!strcmp(q.name, path));
    assert(respond(FX_OK, 3, NULL, 0) == FX_BUSY);
}

static void chunk(const uint8_t *p, uint32_t n)
{
    assert(expect(FX_FILE_READ).bytes >= n);
    assert(respond(FX_OK, 0, p, n) == FX_BUSY && !card.bytes);
}

static void close_file(FxResult close_rc, FxResult expected)
{
    expect(FX_FILE_CLOSE);
    assert(!card.bytes && respond(close_rc, 0, NULL, 0) == expected);
    if (expected != FX_OK) assert(!card.bytes);
}

static void test_folder(void)
{
    scan();
    entry("z.Np3", 0x20, NP3_MAX_BYTES);
    other_service();
    entry("blue.nP3", 0, size);
    entry("Alpha.NP3", 0, size - 4);
    entry("dir.np3", 0x10, size);
    entry("../bad.np3", 0, size);
    entry("A:bad.np3", 0, size);
    entry("bad\\x.np3", 0, size);
    entry("*.np3", 0, size);
    entry("\x80.np3", 0, size);
    entry(".np3", 0, size);
    entry("wrong.np2", 0, size);
    entry("empty.np3", 0, 0);
    entry("huge.np3", 0, UINT64_C(0x100000001));
    char longest[61];
    memset(longest, 'x', 56);
    memcpy(longest + 56, ".np3", 5);
    entry(longest, 0, size);
    memcpy(longest + 55, ".np3", 5);
    entry(longest, 0, size);
    end_scan(FX_OK);
    assert(card.count == 4 && !card.truncated);
    assert(!strcmp(card.names[0], "Alpha.NP3") && !strcmp(card.names[1], "blue.nP3"));
    assert(!strcmp(card.names[2], longest) && !strcmp(card.names[3], "z.Np3"));
    np3_card_load(&card, card.count);
    assert(step(0) == FX_ARGUMENT);
    card.names[2][0] = '/';
    np3_card_load(&card, 2);
    assert(step(0) == FX_ARGUMENT);
}

static void test_read(void)
{
    start_file(1, "NP3/blue.nP3");
    chunk(file, 23);
    other_service();
    chunk(file + 23, 700);
    chunk(file + 723, size - 723);
    assert(expect(FX_FILE_READ).bytes == 1);
    chunk(NULL, 0);
    close_file(FX_OK, FX_OK);
    assert(card.bytes == size && !memcmp(card.data, file, size));
    assert(card.recipe.version == 0x310 && !strcmp(card.recipe.name, "Test Light"));

    start_file(1, "NP3/blue.nP3");
    chunk(file, 700);
    chunk(file + 700, size - 704); /* Valid unterminated NP3, shorter than listed. */
    chunk(NULL, 0);
    close_file(FX_OK, FX_INTEGRITY);
    start_file(3, "NP3/z.Np3");
    chunk(file, 512);
    chunk(file + 512, 512);
    chunk(file, 1);
    close_file(FX_OK, FX_BOUNDS);

    for (unsigned bad = 0; bad < 2; ++bad) {
        start_file(0, "NP3/Alpha.NP3");
        file[0] = bad ? 0 : 'N';
        chunk(file, 600);
        chunk(file + 600, size - 604);
        chunk(NULL, 0);
        close_file(bad ? FX_OK : FX_CLOSE, bad ? FX_INTEGRITY : FX_CLOSE);
    }
    start_file(0, "NP3/Alpha.NP3");
    expect(FX_FILE_READ);
    assert(respond(FX_IO, 0, NULL, 0) == FX_BUSY);
    close_file(FX_OK, FX_IO);
    start_file(0, "NP3/Alpha.NP3");
    expect(FX_FILE_READ);
    assert(respond(FX_OK, 0, NULL, FX_SERVICE_BYTES + 1) == FX_BUSY);
    close_file(FX_OK, FX_INTEGRITY);
}

static void test_cancel(void)
{
    np3_card_load(&card, 0);
    assert(step(1) == FX_INTERRUPTED);
    np3_card_load(&card, 0);
    expect(FX_FILE_OPEN);
    assert(step(1) == FX_BUSY);
    assert(respond(FX_OK, 3, NULL, 0) == FX_BUSY);
    close_file(FX_OK, FX_INTERRUPTED);
    start_file(0, "NP3/Alpha.NP3");
    expect(FX_FILE_READ);
    assert(step(1) == FX_BUSY);
    assert(respond(FX_OK, 0, file, 4) == FX_BUSY);
    close_file(FX_OK, FX_INTERRUPTED);
    scan();
    entry("a.np3", 0, size);
    assert(step(1) == FX_BUSY);
    expect(FX_FILE_DIRECTORY_CLOSE);
    assert(respond(FX_OK, 0, NULL, 0) == FX_INTERRUPTED && !card.count);
    scan();
    entry("a.np3", 0, size);
    end_scan(FX_CLOSE);
    assert(!card.count);
}

static void test_limit(void)
{
    scan();
    for (unsigned i = 0; i <= 1024; ++i) {
        char name[] = "0000.np3";
        unsigned x = i == 1024 ? 0 : i + 1;
        for (unsigned j = 4; j; --j, x /= 10) name[j-1] = (char)('0' + x % 10);
        if (i == 1024) assert(card.count == 1024 && !card.truncated);
        entry(name, 0, size);
    }
    end_scan(FX_OK);
    assert(card.count == 1024 && card.truncated);
    assert(!strcmp(card.names[0], "0000.np3") && !strcmp(card.names[1023], "1023.np3"));
}

int main(void)
{
    size = (uint32_t)np3_fixture(file);
    test_folder();
    test_read();
    test_cancel();
    test_limit();
    return 0;
}
