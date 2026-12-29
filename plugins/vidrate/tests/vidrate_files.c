/* Drive the plugin's file and native menu adapters through the SDK exchange in memory. */
#include <assert.h>
#include <string.h>
#include "fxhost.c"
#include "../src/module.c"

static FxServiceExchange exchange;
static FxServiceModule service = {.base = {.abi = FX_ABI, .bytes = sizeof service},
                                 .service_abi = FX_SERVICE_ABI, .exchange = &exchange};
static FxResult open_error, close_error, transfer_error;
static uint32_t opens, closes, transfers, stop_on, short_eof, io_limit, wrong_count;
static char payload[8];
static uint32_t places, registered, missing_handle, retry_row, removed;
static uint32_t native_count, native_removed, refuse, gate, busy, status_on;
static FxZ63Menu3Event pick;
static uint32_t rate_event[4], rate_selected, rate_visible, publish_count, list_error;
static uint32_t live[3], stuck, retries, gate_busy, rapid_off;
static uint32_t locked, starts, polls, writes, sets, poll_after_pick;
static ProresGradeStatus grade;

void fxh_switch(void **save, void *load)
{
    (void)save; (void)load;
    if (waiting && !client.pending) { now_ms = wake_ms; return; }
    const FxServiceRequest *q = &exchange.request;
    const uint32_t op = (uint32_t)q->arg[2];
    assert(client.pending);
    FxServiceReply *r = &exchange.reply;
    *r = (FxServiceReply){.sequence = q->sequence};
    if (q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        if (!strcmp(name, "z63.menu")) r->value[0] = 2u;
        else if (!strcmp(name, H265_RATE_NAME)) { ++starts; r->value[0] = 3u; }
        else { assert(!strcmp(name, PRORES_GRADE_NAME)); r->value[0] = 4u; }
    } else if (q->arg[0] == FX_BIND_CLOSE) {
        assert(q->arg[1] == 3u || q->arg[1] == 4u);
    } else if (q->arg[1] == 3u) {
        assert(op == RWHQ_OP_STATUS);
        RwhqStatus st = {.size=sizeof st, .version=RWHQ_VERSION, .percent=100u,
            .blocked_by=RWHQ_REASON_UNVERIFIED, .unverified=RWHQ_UNVERIFIED_SESSION};
        memcpy(r->data, &st, sizeof st);
        r->bytes = sizeof st;
    } else if (q->arg[1] == 4u) {
        if (op == PRORES_GRADE_SET) {
            assert(!locked);
            ++sets;
            memcpy(&grade.grade, q->data, sizeof grade.grade);
            grade.active = grade.grade != 0u;
        } else assert(op == PRORES_GRADE_STATUS);
        memcpy(r->data, &grade, sizeof grade);
        r->bytes = sizeof grade;
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 2u) {
        if (op == MENU2_OP(MENU2_PLACES)) {
            r->value[0] = places;
        } else if (op == MENU2_OP(MENU2_UNREGISTER)) {
            uint32_t h[2];
            assert(q->bytes == sizeof h);
            memcpy(h, q->data, sizeof h);
            assert(h[0] && h[0] <= registered && !h[1]);
            if (h[0] == stuck && retries) { --retries; r->result = FX_BUSY; }
            else {
                if (h[0] == rate_handle) rate_visible = publish_count = 0u;
                removed |= 1u << h[0];
            }
        } else if (op == MENU2_OP(MENU2_REGISTER)) {
            Menu2Row row;
            assert(q->bytes == sizeof row);
            memcpy(&row, q->data, sizeof row);
            assert(row.help_zh[0] && row.help_en[0]);
            if (!strcmp(row.id, "vidrate.h265")) {
                assert(row.place == 21u && row.control == 7u && !row.visible && !row.enabled);
                assert(!memcmp(row.title_zh, u"视频品质（H265）", sizeof u"视频品质（H265）"));
                assert(!memcmp(row.title_en, u"H.265 quality", sizeof u"H.265 quality"));
            } else {
                assert(row.place == FXH_PLACE_VIDEO);
                if (!strcmp(row.id, "vidrate.status")) {
                    assert(row.control == MENU2_STATUS && !row.visible && !row.enabled && row.option_count == 1u);
                } else {
                    assert(!strcmp(row.id, "vidrate.gate") && row.control == MENU2_TOGGLE);
                    assert(row.visible && row.enabled && !row.value);
                }
            }
            if (registered && retry_row) { r->result = FX_BUSY; retry_row = 0; }
            else if (++registered != missing_handle) r->value[0] = registered;
        } else if (op == MENU2_OP(MENU2_LIST_SET)) {
            Menu2ListChunk list;
            assert(q->bytes == sizeof list);
            memcpy(&list, q->data, sizeof list);
            assert(list.handle && list.handle == rate_handle && list.total == 5u && !list.offset);
            assert(list.count == 5u && list.selected < 5u && !list.reserved);
            const uint16_t labels[5][24] = {u"100%", u"60%", u"45%", u"30%", u"20%"};
            assert(!memcmp(list.labels, labels, sizeof labels));
            if (list_error) r->result = FX_BUDGET;
            else if (busy) { --busy; r->result = FX_BUSY; }
            else { ++publish_count; rate_selected = list.selected; }
        } else if (op == MENU2_OP(MENU2_EVENT)) {
            uint32_t h[2];
            memcpy(h, q->data, sizeof h);
            assert(q->bytes == sizeof h && h[0] && !h[1]);
            if (h[0] == rate_handle) {
                assert(rate_visible);
                if (!rate_event[0]) r->result = FX_EMPTY;
                else {
                    r->bytes = sizeof rate_event;
                    memcpy(r->data, rate_event, sizeof rate_event);
                    rate_event[0] = 0u;
                }
            } else {
                assert(h[0] == gate_handle);
                if (++polls == 20u) stop = 1u;
                if (gate_busy) { --gate_busy; r->result = FX_BUSY; }
                else if (gate == 2u) r->result = FX_EMPTY;
                else {
                    const uint32_t ev[] = {h[0], 1u, gate, 0u};
                    r->bytes = sizeof ev;
                    memcpy(r->data, ev, sizeof ev);
                    if (gate && rapid_off) { gate = 0u; gate_busy = 2u; rapid_off = 0u; }
                    else gate = 2u;
                }
            }
        } else if (op == MENU2_OP(MENU2_UPDATE)) {
            Menu2Update u;
            memcpy(&u, q->data, sizeof u);
            assert(u.handle && u.visible == u.enabled);
            if (u.handle == rate_handle) {
                assert(publish_count && !rate_visible && u.visible && rate_selected == 0u);
                rate_visible = 1u;
            } else {
                assert(u.handle == rows[2].handle);
                if (busy) { busy = 0u; r->result = FX_BUSY; }
                else status_on = u.visible;
            }
        } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION)) {
            FxZ63Menu3Mutex mx;
            assert(q->bytes == sizeof mx);
            memcpy(&mx, q->data, sizeof mx);
            assert(mx.group == 2u && mx.page_id == 0x116u);
            assert(mx.group_key == 1u && mx.option_id >= 11821u && mx.option_id <= 11823u);
            if (mx.option_id == refuse) r->result = FX_CAPABILITY;
            else {
                /* Same token and mutex option reuse the live handle on the Port. */
                uint32_t *slot = &live[mx.option_id - FX_Z63_M3_FILE_GRADE_BASE];
                if (!*slot) *slot = 10u + ++native_count;
                r->value[0] = *slot;
            }
        } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE)) {
            FxZ63Menu3SetValue mark;
            assert(q->bytes == sizeof mark);
            memcpy(&mark, q->data, sizeof mark);
            assert(mark.handle == grades[starts ? 2 : 1] && (mark.value == 0 || mark.value == 1));
            if (busy) { busy = 0u; r->result = FX_BUSY; }
        } else if (op == FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER)) {
            assert(q->bytes == 4u);
            uint32_t h;
            memcpy(&h, q->data, sizeof h);
            if (h == stuck && retries) { --retries; r->result = FX_BUSY; }
            else if (busy) { r->result = FX_BUSY; busy = 0u; }
            else {
                for (unsigned i = 0; i < 3; ++i) if (live[i] == h) live[i] = 0;
                ++native_removed;
            }
        } else {
            assert(op == FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT));
            if (poll_after_pick) {
                pick = (FxZ63Menu3Event){grades[1], FX_Z63_M3_EV_MUTEX_SELECT, 2u, 0x116u, 11822u, 1u, 0u, 0u};
                if (poll_after_pick == 1u) gate = 0u;
                poll_after_pick = 0u;
                gate_busy = 1u;
            }
            if (!pick.handle) r->result = FX_EMPTY;
            else {
                memcpy(r->data, &pick, sizeof pick);
                r->bytes = sizeof pick;
                if (starts) pick.handle = 0;
            }
        }
    } else {
        assert(q->arg[0] == FX_BIND_CALL && q->arg[1] == card);
    }
    if (q->arg[0] != FX_BIND_CALL || q->arg[1] != card) {
        assert(fx_sdk_take(&client, api, &answer) == FX_OK);
        return;
    }
    if (op == FX_FILE_OPEN) {
        assert(!locked);
        FxFileRequest file;
        memcpy(&file, q->data, sizeof file);
        if (file.mode == FX_FILE_WRITE_TRUNCATE) ++writes;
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

static void restart(const char *fault)
{
    locked = !strcmp(fault, "locked");
    grade.ready = !locked;
    grade.reason = locked ? FX_CAPABILITY : 0;
    card_ops = (1u << FX_FILE_READ) | (1u << FX_FILE_WRITE);
    io_limit = 4u;
    gate = 1u;
    assert(!fxh_gate_enabled() && fxh_gate_enabled());
    if (!strncmp(fault, "poll-", 5u)) {
        const int off = !strcmp(fault, "poll-off");
        poll_after_pick = off ? 1u : 2u;
        body();
        assert(!poll_after_pick && !gate_busy && starts == 1u);
        if (off) assert(!status_on && !writes && sets == 1u);
        else assert(status_on && writes == 1u && sets == 2u && !memcmp(payload, "22\r\n", 4));
        return;
    }
    if (!strcmp(fault, "percent")) {
        assert(fxh_rate_controls(1u) == 1u);
        stuck = rate_handle;
        retries = MENU_TRIES + 1u;
        assert(!fxh_rate_controls(0u));
        assert(!fxh_rate_controls(1u));
        assert(fxh_rate_controls(1u) == 1u && !retries && rate_handle != stuck);
        return;
    }
    if (!strcmp(fault, "unregister")) {
        assert(fxh_rate_controls(2u) == 2u);
        stuck = grades[1];
        retries = 3u * MENU_TRIES + 1u;
        pick = (FxZ63Menu3Event){stuck, FX_Z63_M3_EV_MUTEX_SELECT, 2u, 0x116u, 11822u, 1u, 0u, 0u};
    } else busy = 1u;
    gate = 0u;
    assert(!fxh_gate_enabled());
    assert(!fxh_rate_controls(0u));
    gate = 1u;
    if (stuck) {
        assert(!fxh_gate_enabled() && !fxh_gate_enabled());
        assert(retries && grades[1] == stuck && !controls && !status_on && !starts);
    }
    rapid_off = !strcmp(fault, "hide");
    body();
    if (locked) assert(starts == 1u && !opens && !sets && !writes && !native_count && status_on);
    else if (!stuck) assert(!sets && !opens && !writes && !starts && !status_on);
    else {
        assert(!writes && sets == 1u && grade.grade == 3u && !fxh_presses(1u));
        assert(!retries && grades[1] != stuck && !pick.handle);
    }
}

int main(int argc, char **argv)
{
    _Static_assert(FILES_MAX == 1u, "serial card access");
    service.event = FX_EVENT_STOP;
    assert(fxh_entry(&service.base, 0) == 0 && !started && client.pending);
    assert(exchange.request.operation == FX_S_LIFECYCLE && exchange.request.arg[0] == FX_LIFE_FINISH);
    exchange.reply = (FxServiceReply){.sequence = client.pending, .result = FX_STATE};
    assert(!fxh_entry(&service.base, 0) && client.pending && exchange.request.operation == FX_S_EVENT);
    exchange.reply = (FxServiceReply){.sequence = client.pending, .result = FX_OK};
    assert(!fxh_entry(&service.base, 0) && client.pending && exchange.request.operation == FX_S_EVENT);
    exchange.reply = (FxServiceReply){.sequence = client.pending, .result = FX_EMPTY};
    assert(!fxh_entry(&service.base, 0) && !client.pending && stop_step == STOP_DONE);
    stop_step = STOP_BEGIN;
    stop = 0;
    card = 1u;
    card_chunk = 8u;
    static const FxhConfig config = {.id="vidrate", .title="Rate", .title_en="Rate",
        .help_zh="Rate", .help_en="Rate", .gate_place=FXH_PLACE_VIDEO};
    cfg = &config;
    if (argc == 2) {
        places = (1u << FXH_PLACE_VIDEO) | (1u << FXH_PLACE_NATIVE_VIDEO_H265);
        if (!strcmp(argv[1], "no-slot")) {
            places = 1u << FXH_PLACE_VIDEO;
            assert(fxh_rows_show() && fxh_rate_controls(3u) == 2u && !rate_handle && native_count == 3u);
            return 0;
        }
        assert(fxh_rows_show());
        restart(argv[1]);
        return 0;
    }
    card_ops = 1u << FX_FILE_READ;
    assert(fxh_save("VIDRATE.CFG", "00", 2) == -1 && !opens);
    check_transfers((1u << FX_FILE_SEEK) | (1u << FX_FILE_READ) | (1u << FX_FILE_WRITE));
    check_transfers((1u << FX_FILE_SEEK) | (1u << FX_FILE_READ_MODULE) | (1u << FX_FILE_WRITE_MODULE));
    char buf[8] = {0};
    card_ops = 1u << FX_FILE_READ;
    assert(fxh_load("VIDRATE.CFG", buf, sizeof buf) == 4 && !memcmp(buf, "23\r\n", 4));
    wrong_count = 1u;
    assert(fxh_load("VIDRATE.CFG", buf, sizeof buf) == -1 && !files[0].used);
    fxh_row(0, "H.265: 60%");
    fxh_row(2, "状态: 仅原厂码率");
    places = 1u << FXH_PLACE_NATIVE_VIDEO_FILE;
    assert(!fxh_rows_show() && !registered);
    places = (1u << FXH_PLACE_VIDEO) | (1u << FXH_PLACE_NATIVE_VIDEO_H265);
    missing_handle = 1u;
    assert(!fxh_rows_show() && !shown && registered == 1u && !removed);
    registered = 0;
    missing_handle = 2u;
    assert(!fxh_rows_show() && !shown && registered == 2u && removed == 2u);
    registered = missing_handle = 0;
    retry_row = 1u;
    assert(fxh_rows_show() && !retry_row && registered == 2u && rows[2].handle && gate_handle);
    gate = 1u;
    assert(!fxh_gate_enabled());
    gate = 0u;
    assert(!fxh_gate_enabled() && !status_on && !native_count);
    gate = busy = 1u;
    assert(!fxh_gate_enabled() && !fxh_gate_enabled() && !status_on);
    assert(fxh_gate_enabled() && status_on && !fxh_rate_controls(0u) && !native_count);
    list_error = 1u;
    assert(!fxh_rate_controls(1u) && !native_count && !rate_handle && !rate_visible);
    list_error = 0u;
    busy = 1u;
    refuse = 11822u;
    assert(fxh_rate_controls(3u) == 1u && rate_handle && rate_visible && !busy && native_count == 1u && native_removed == 1u);
    refuse = 0u;
    assert(fxh_rate_controls(3u) == 3u && native_count == 4u);
    busy = 1u;
    assert(fxh_confirm_grade(2u) && !busy && fxh_grade() == 2u);
    assert(fxh_confirm_grade(0u) && !fxh_grade());
    assert(fxh_confirm_rate(3u) && rate_selected == 3u);
    for (unsigned i = 0; i < RATE_COUNT; ++i) {
        rate_event[0] = rate_handle;
        rate_event[1] = 1u;
        rate_event[2] = i;
        assert(menu_step() && fxh_rate() == i && fxh_presses(0u) == i + 1u);
        assert(fxh_confirm_rate(i) && rate_selected == i);
    }
    rate_event[0] = rate_handle;
    rate_event[2] = 5u;
    assert(!menu_step() && !fxh_confirm_rate(5u) && fxh_presses(0u) == RATE_COUNT);
    rate_event[0] = rate_handle + 1u;
    rate_event[2] = 0u;
    assert(!menu_step() && fxh_presses(0u) == RATE_COUNT);
    rate_event[0] = rate_handle;
    rate_event[2] = 1u;
    assert(menu_step() && fxh_rate() == 1u);
    busy = 1u;
    assert(fxh_confirm_rate(4u) && !busy && rate_selected == 4u); /* refused pick */
    assert(fxh_rate() == 1u); /* a deferred choice must outlive a busy status */
    assert(fxh_confirm_rate(0u) && !rate_selected);
    pick = (FxZ63Menu3Event){grades[2], FX_Z63_M3_EV_MUTEX_SELECT, 2u, 0x116u, 11823u, 1u, 0u, 0u};
    assert(grade_event() && fxh_grade() == 3u);
    pick.row_or_option = 11822u;
    assert(!grade_event());
    pick.kind = FX_Z63_M3_EV_STOCK_SELECT;
    pick.row_or_option = 0u;
    assert(grade_event() && !fxh_grade());
    pick.row_or_option = 0x31b9u;
    assert(grade_event() && !fxh_grade());
    pick.handle++;
    assert(!grade_event() && fxh_presses(1u) == 3u);
    pick.handle = grades[2];
    gate = 0u;
    assert(!fxh_gate_enabled() && !status_on);
    busy = 1u;
    assert(!fxh_rate_controls(0u) && !busy && native_removed == native_count && !rate_handle && !rate_visible);
    assert(fxh_rate_controls(2u) == 2u && !grade_event());
    return 0;
}
