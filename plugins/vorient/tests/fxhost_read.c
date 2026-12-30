/* Exercise the real SDK exchange, including read-only and temporarily busy services. */
#include <assert.h>
#include <string.h>
#include "common/fxhost.c"

static int full, opens, queries, gates, pages;
static FxResult open_result;

void fxh_switch(void **save, void *load)
{
    (void)save; (void)load;
    if (!client.pending) { now_ms = wake_ms; return; }
    const FxServiceRequest *q = &api->exchange->request;
    FxServiceReply *r = &api->exchange->reply;
    *r = (FxServiceReply){.sequence = q->sequence};
    if (q->arg[1] == 9u && q->arg[2] == MENU2_OP(MENU2_REGISTER)) {
        Menu2Row row;
        assert(q->bytes == sizeof row);
        memcpy(&row, q->data, sizeof row);
        if (row.place == FXH_PLACE_VIDEO) {
            assert(!strcmp(row.id, "vorient.gate") && row.control == MENU2_TOGGLE && row.visible);
            if (!gates++) r->result = FX_BUSY;
            else r->value[0] = 5u;
        } else if (row.place == FXH_PLACE_NATIVE_VIDEO_EXTRA) {
            assert(row.control == MENU2_SUBPAGE);
            if (!pages++) r->result = FX_TIMEOUT;
            else r->value[0] = 6u;
        } else {
            assert(row.place == MENU2_OWN_PAGE);
            r->value[0] = 7u;
        }
    } else if (q->arg[0] == FX_BIND_OPEN) {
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
        r->result = open_result;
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
    open_result = FX_EMPTY;
    assert(fxh_load("VORIENT.CFG", buf, sizeof buf) == FXH_FILE_MISSING);
    open_result = FX_IO;
    assert(fxh_load("VORIENT.CFG", buf, sizeof buf) == -1);
    static const FxhConfig conf = {.id="vorient", .title="Video direction", .rows=1u,
        .place=FXH_PLACE_NATIVE_VIDEO_EXTRA, .gate_place=FXH_PLACE_VIDEO};
    cfg = &conf;
    menu = 9u;
    fxh_row(0u, "Orientation");
    assert(fxh_rows_show() && gate_handle == 5u && page_handle == 6u);
    assert(fxh_rows_show() && gates == 2 && pages == 2);
    return 0;
}
