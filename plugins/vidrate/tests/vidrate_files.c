/* Drive the plugin's own file adapter through the SDK exchange, entirely in memory. */
#include <assert.h>
#include <string.h>
#include "fxhost.c"

static FxServiceExchange exchange;
static FxServiceModule service = {.base = {.abi = FX_ABI, .bytes = sizeof service},
                                 .service_abi = FX_SERVICE_ABI, .exchange = &exchange};
static FxResult open_error, close_error, transfer_error;
static uint32_t opens, closes, transfers, stop_on, short_eof, io_limit, wrong_count;
static char payload[8];

void fxh_switch(void **save, void *load)
{
    (void)save; (void)load;
    const FxServiceRequest *q = &exchange.request;
    const uint32_t op = (uint32_t)q->arg[2];
    assert(client.pending && q->arg[0] == FX_BIND_CALL && q->arg[1] == card);
    FxServiceReply *r = &exchange.reply;
    *r = (FxServiceReply){.sequence = q->sequence};
    if (op == FX_FILE_OPEN) {
        ++opens;
        r->result = open_error;
        if (!open_error) r->value[0] = 17u;
    } else if (op == FX_FILE_CLOSE) {
        ++closes;
        r->result = close_error;
    } else if (op == FX_FILE_SEEK) {
        FxFileSeekRequest seek;
        memcpy(&seek, q->data, sizeof seek);
        assert(seek.whence == FX_SEEK_END && !seek.offset);
        r->value[0] = 4u;
    } else {
        assert(op == FX_FILE_READ || op == FX_FILE_WRITE || op == FX_FILE_READ_MODULE || op == FX_FILE_WRITE_MODULE);
        const int direct = op == FX_FILE_READ_MODULE || op == FX_FILE_WRITE_MODULE;
        const int write = op == FX_FILE_WRITE || op == FX_FILE_WRITE_MODULE;
        FxFileModuleRequest m;
        FxFileRequest f;
        memcpy(&m, q->data, sizeof m);
        memcpy(&f, q->data, sizeof f);
        assert(f.handle == 17u && files[0].used);
        const uint32_t pos = (uint32_t)files[0].at;
        uint32_t n = direct ? m.bytes : f.bytes;
        if (n > io_limit) n = io_limit;
        if (pos >= 4u || (short_eof && pos >= 2u)) n = 0u;
        if (pos) r->result = transfer_error;
        if (write) memcpy(payload + pos, direct ? (void *)(uintptr_t)m.address : q->data + sizeof f, n);
        else memcpy(direct ? (void *)(uintptr_t)m.address : r->data, &"23\r\n"[pos], n);
        if (direct || write) r->value[0] = n;
        else { r->bytes = n; r->value[0] = wrong_count; } /* z63.file normally reports only bytes */
        ++transfers;
    }
    if (op == stop_on) stop = 1u;
    assert(fx_sdk_take(&client, api, &answer) == FX_OK);
}

static void check_transfers(uint32_t ops)
{
    char buf[8] = {0};
    const char *path = "VIDRATE.CFG";
    card_ops = ops;
    opens = closes = transfers = 0;
    io_limit = 2u;
    open_error = FX_EMPTY;
    assert(fxh_load(path, buf, sizeof buf) == FXH_MISSING && !closes);
    open_error = FX_IO;
    assert(fxh_load(path, buf, sizeof buf) == -1 && !closes);
    open_error = FX_BUSY;
    assert(fxh_save(path, "23\r\n", 4) == FXH_BUSY && opens == 3 && !closes);
    open_error = FX_OK;
    close_error = FX_CLOSE;
    assert(fxh_load(path, buf, sizeof buf) == -1 && closes == 1 && !files[0].used);
    assert(fxh_save(path, "23\r\n", 4) == -1 && closes == 2 && !files[0].used);
    close_error = FX_OK;
    transfer_error = FX_IO;
    assert(fxh_load(path, buf, sizeof buf) == -1 && closes == 3);
    assert(fxh_save(path, "23\r\n", 4) == -1 && closes == 4);
    transfer_error = FX_OK;
    short_eof = 1;
    assert(fxh_load(path, buf, sizeof buf) == -1 && closes == 5);
    assert(fxh_save(path, "23\r\n", 4) == -1 && closes == 6);
    short_eof = 0;
    memset(buf, 0, sizeof buf);
    memset(payload, 0, sizeof payload);
    assert(fxh_load(path, buf, sizeof buf) == 4 && !memcmp(buf, "23\r\n", 4));
    assert(!fxh_save("VIDRATE.LOG", "test", 4) && !memcmp(payload, "test", 4));
    assert(opens == 11 && closes == 8 && !files[0].used);
    stop_on = FX_FILE_OPEN;
    transfers = 0;
    assert(fxh_save(path, "23\r\n", 4) == -1 && !transfers && closes == 9 && !files[0].used);
    assert(fxh_load(path, buf, sizeof buf) == -1 && opens == 12);
    stop = stop_on = 0;
}

int main(void)
{
    _Static_assert(FILES_MAX == 1u, "serial card access");
    service.event = FX_EVENT_STOP;
    assert(fxh_entry(&service.base, 0) == 0 && !started && !client.pending);
    stop = 0;
    card = 1u;
    card_chunk = 8u;
    card_ops = 1u << FX_FILE_READ;
    assert(fxh_save("VIDRATE.CFG", "00", 2) == -1 && !opens);
    check_transfers((1u << FX_FILE_SEEK) | (1u << FX_FILE_READ) | (1u << FX_FILE_WRITE));
    check_transfers((1u << FX_FILE_SEEK) | (1u << FX_FILE_READ_MODULE) | (1u << FX_FILE_WRITE_MODULE));
    char buf[8] = {0};
    card_ops = 1u << FX_FILE_READ;
    assert(fxh_load("VIDRATE.CFG", buf, sizeof buf) == 4 && !memcmp(buf, "23\r\n", 4));
    wrong_count = 1u;
    assert(fxh_load("VIDRATE.CFG", buf, sizeof buf) == -1 && !files[0].used);
    return 0;
}
