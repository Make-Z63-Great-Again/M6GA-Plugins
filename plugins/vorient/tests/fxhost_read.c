/* Exercise the real SDK exchange, including read-only and temporarily busy services. */
#include <assert.h>
#include <string.h>
#include "common/fxhost.c"

static int full, opens, queries;

void fxh_switch(void **save, void *load)
{
    (void)save; (void)load;
    if (!client.pending) { now_ms = wake_ms; return; }
    const FxServiceRequest *q = &api->exchange->request;
    FxServiceReply *r = &api->exchange->reply;
    *r = (FxServiceReply){.sequence = q->sequence};
    if (q->arg[0] == FX_BIND_OPEN) {
        if (full) {
            assert(!strcmp((const char *)q->data, "card.files"));
            if (!opens++) r->result = FX_BUSY;
            else r->value[0] = 3u;
        } else if (!strcmp((const char *)q->data, "card.files")) r->result = FX_CAPABILITY;
        else { assert(!strcmp((const char *)q->data, "z63.file")); r->value[0] = 1u; }
    } else if (q->arg[2] == FX_FILE_QUERY) {
        if (!full) r->result = FX_ARGUMENT;
        else if (!queries++) r->result = FX_BUSY;
        else {
            FxFileInfo info = {.abi = 1u, .bytes = sizeof info,
                               .operations = (1u << FX_FILE_WRITE) | (1u << FX_FILE_DIRECTORY_OPEN)};
            memcpy(r->data, &info, sizeof info);
            r->bytes = sizeof info;
        }
    } else if (q->arg[2] == FX_FILE_OPEN) {
        FxFileRequest req;
        memcpy(&req, q->data, sizeof req);
        assert(req.mode == FX_FILE_READ_ONLY);
        r->value[0] = 2u;
    }
    else if (q->arg[2] == FX_FILE_READ) {
        static const char cfg[] = "4\r\n";
        static uint32_t pos;
        if (pos < sizeof cfg - 1u) { r->data[0] = cfg[pos++]; r->bytes = 1u; }
    } else assert(q->arg[2] == FX_FILE_CLOSE);
    assert(fx_sdk_take(&client, api, &answer) == FX_OK);
}

int main(void)
{
    FxServiceExchange exchange = {0};
    FxServiceModule svc = {.service_abi = FX_SERVICE_ABI, .exchange = &exchange};
    api = &svc;
    char buf[8] = {0};
    assert(fxh_load("VORIENT.CFG", buf, sizeof buf) == 3);
    assert(!strcmp(buf, "4\r\n") && !fxh_can_write());
    assert(fxh_save("VORIENT.CFG", buf, 3u) != 0);
    full = 1;
    card = card_asked = 0u;
    assert(fxh_wait_ui(3000u) && fxh_can_write() && fxd_supported());
    assert(opens == 2 && queries == 2);
    return 0;
}
