#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pixel_shift_native.h"
#include "pixel_shift_menu.h"

static FxServiceExchange exchange;
static FxServiceModule api = {.owner = 3, .generation = 1, .service_abi = FX_SERVICE_ABI,
                              .capabilities = FX_SDK_BINDING | FX_SDK_MENU | FX_SDK_QUERY,
                              .exchange = &exchange, .event = FX_EVENT_TICK};
static FxSdkClient client = {.sequence = 17};
static pxs_frame frames[32];
static PxnView view = {.frames = frames, .group = 4, .count = 32, .revision = 1};
static uint64_t binding = 71u;
static FxZ63Menu2ListChunk list;
static uint32_t ack;
static unsigned enabled, live, clicks, fail_op = UINT32_MAX, dynamic = 1;
static FxZ63Menu2Event queue[8];

static void press(unsigned item)
{
    assert(live && enabled && clicks < 8);
    ack = 0u;
    queue[clicks++] = (FxZ63Menu2Event){1u, 1u, item, 0u};
}

static int equal(const uint16_t *a, const uint16_t *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static void respond(void)
{
    FxServiceRequest *q = &exchange.request;
    FxServiceReply *r = &exchange.reply;
    assert(q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL && q->arg[1] == binding);
    assert(q->sequence == client.sequence && q->generation == api.generation);
    *r = (FxServiceReply){.sequence = q->sequence};
    unsigned op = (unsigned)q->arg[2] - 512u;
    if (op == fail_op) {
        fail_op = UINT32_MAX;
        r->result = FX_BUSY;
    } else if (op == FX_Z63_MENU2_PLACE_INFO) {
        assert(!q->bytes && !live);
        if (dynamic) r->value[1] = 0x80000000u;
    } else if (op == FX_Z63_MENU2_REGISTER) {
        FxZ63Menu2Row row;
        assert(q->bytes == sizeof(row) && !live && dynamic);
        memcpy(&row, q->data, sizeof(row));
        assert(row.place == 0x8002033bu && row.control == FX_Z63_MENU2_CONTROL_LIST);
        assert(row.help_zh[0] && row.help_en[0] && !row.help_zh[30] && !row.help_en[30]);
        assert(!row.visible && !row.enabled);
        r->value[0] = live = 1;
    } else {
        uint32_t handle;
        memcpy(&handle, q->data, sizeof(handle));
        assert(live && handle == 1);
        if (op == FX_Z63_MENU2_LIST_SET) {
            ack = 0u;
            assert(q->bytes == sizeof(list));
            memcpy(&list, q->data, sizeof(list));
            assert(list.total == 10 && list.count == list.total && !list.offset && !list.reserved);
            for (unsigned i = 0; i < list.count; ++i) assert(list.labels[i][0] && !list.labels[i][23]);
        } else if (op == FX_Z63_MENU2_UPDATE) {
            FxZ63Menu2Update change;
            assert(q->bytes == sizeof(change));
            memcpy(&change, q->data, sizeof(change));
            enabled = change.enabled && change.visible;
            ack = change.value;
            assert(!ack || (ack == UINT32_C(0x50584944) && enabled && view.stop_ready && !view.scanning &&
                            !view.busy && view.state != PXS_MERGE_RUNNING));
            if (enabled) assert(list.count && !clicks);
        } else if (op == FX_Z63_MENU2_UNREGISTER) {
            live = enabled = clicks = ack = 0;
        } else {
            assert(op == FX_Z63_MENU2_EVENT && q->bytes == 8);
            if (!clicks) r->result = FX_EMPTY;
            else {
                r->bytes = sizeof(queue[0]);
                memcpy(r->data, queue, r->bytes);
                --clicks;
                memmove(queue, queue + 1, clicks * sizeof(queue[0]));
            }
        }
    }
}

static uint32_t tick(void)
{
    uint32_t before = client.sequence, action = 0u;
    int used = pxn_step(&client, &api, binding, &view, &action);
    assert(!client.pending && client.sequence == before + (unsigned)pxn_waiting(&api));
    if (pxn_waiting(&api)) {
        assert(used && !action);
        assert(pxn_step(&client, &api, binding, &view, &action) && !action && client.sequence == before + 1u);
        respond();
        assert(!pxn_waiting(&api));
    } else assert(!action || used);
    api.time_ms += 10u;
    return action;
}

static void settle(void)
{
    for (unsigned i = 0; i < 24u; ++i) {
        uint32_t before = client.sequence;
        assert(!tick());
        if (client.sequence == before) return;
    }
    assert(0 && "menu starved the main client");
}

static void pick(unsigned item, unsigned expected)
{
    press(item);
    api.time_ms += 200;
    assert(!tick());
    assert(tick() == expected);
    if (!expected) settle();
}

int main(void)
{
    for (unsigned i = 0u; i < 32; ++i)
        snprintf(frames[i].path, PXS_PATH_BYTES, "DCIM/100NIKON/DSC_%04u.NEF", i + 1);
    settle();
    view.active = 1;
    binding = 0;
    settle();
    assert(!live && client.sequence == 17);
    binding = 71;
    api.capabilities &= ~FX_SDK_BINDING;
    settle();
    assert(client.sequence == 17);
    api.capabilities |= FX_SDK_BINDING;
    client.pending = 17;
    uint32_t action = 0;
    assert(!pxn_step(&client, &api, binding, &view, &action) && client.sequence == 17);
    client.pending = 0;
    dynamic = 0;
    settle();
    assert(!live);
    dynamic = 1;
    view.scanning = 1;
    api.time_ms += 600;
    fail_op = FX_Z63_MENU2_LIST_SET;
    settle();
    assert(live && !enabled);
    api.time_ms += 600;
    settle();
    assert(live && enabled && equal(list.labels[2], u"正在扫描照片"));
    assert(equal(list.labels[5], u"-"));
    press(5);
    view.retrying = 1;
    settle();
    assert(enabled && equal(list.labels[2], u"暂时不可用，正在重试"));
    view.scanning = view.retrying = 0;
    settle();
    assert(live && enabled && !clicks && equal(list.labels[0], u"每组 4 张  已选 0"));
    assert(!ack);
    view.stop_ready = 1u;
    settle();
    assert(ack == Z63_PIXEL_IDLE_ACK);
    pick(3, 0);
    pick(4, 0);
    assert(ack == Z63_PIXEL_IDLE_ACK); /* ignored clicks must not pin the worker */
    press(4u); /* An ignored click must not acknowledge or discard the next real action. */
    press(2u);
    api.time_ms += 200u;
    assert(!tick());
    assert(!tick() && !ack);
    assert(tick() == 4u && !ack);
    view.stop_ready = 0u;
    settle();
    assert(!ack);
    view.stop_ready = 1u;
    settle();
    for (unsigned i = 0; i < 4; ++i) {
        pick(0, 1);
        view.group = pxs_next_group(view.group);
        settle();
    }
    assert(view.group == 4u);
    for (unsigned i = 0; i < 32; ++i) {
        if (i && i % 4u == 0u) pick(9, 0);
        unsigned row = 5u + i % 4u;
        if (i == 31u) assert(equal(list.labels[row], u"[ ] 32 DSC_0032.NEF"));
        pick(row, 16u + i);
        assert(!ack);
        assert(pxs_toggle_frame(view.mask, i, view.count, 1, &view.mask));
        settle();
        assert(!ack && list.labels[row][1] == 'x');
    }
    assert(view.mask == UINT32_MAX && equal(list.labels[0], u"每组 4 张  已选 32"));
    pick(3, 0);
    pick(4, 0);
    pick(9, 0);
    assert(equal(list.labels[5], u"[x] 1 DSC_0001.NEF"));
    pick(1, 2);
    view.mask = 0;
    settle();
    assert(ack == Z63_PIXEL_IDLE_ACK);
    pick(2, 4);
    view.can_continue = 1;
    ++view.revision;
    settle();
    for (unsigned page = 1; page < 8; ++page) pick(9, 0);
    pick(9, PXN_CONTINUE);
    view.mask = 1u << 31;
    ++view.revision;
    settle();
    assert(equal(list.labels[2], u"从所选照片开始扫描"));
    pick(2, PXN_CONTINUE);
    view.can_continue = 0;
    ++view.revision;
    view.count = 4;
    view.mask = 15u;
    view.read_only = 1u;
    settle();
    pick(3, 0);
    pick(4, 0);
    assert(equal(list.labels[3], u"仅可浏览"));
    view.read_only = 0;
    settle();
    /* A rescan can arrive while the old confirmation reply is in flight.
     * Discard it and the rest of the old queue before reusing this LIST. */
    pick(3, 0);
    press(4);
    api.time_ms += 200;
    assert(!tick());
    press(5);
    press(2);
    press(3);
    press(4);
    view.scanning = 1;
    view.frames = NULL;
    settle();
    assert(live && !enabled && !ack && !clicks && equal(list.labels[2], u"正在扫描照片"));
    assert(equal(list.labels[4], u"-") && equal(list.labels[5], u"-"));
    uint32_t paused = client.sequence;
    api.time_ms += 1000u;
    settle();
    assert(client.sequence == paused); /* the scan owns the exchange */
    view.frames = frames;
    view.scanning = 0;
    ++view.revision;
    settle();
    assert(enabled && equal(list.labels[3], u"开始合成"));
    pick(4, 0);
    /* A busy disable can outlast a short scan. Late clicks still belong to
     * the old revision even if the new group size and mask are identical. */
    pick(3, 0);
    pick(2, 4);
    view.scanning = 1;
    fail_op = FX_Z63_MENU2_UPDATE;
    settle();
    press(4);
    press(5);
    view.scanning = 0;
    ++view.revision;
    api.time_ms += 600;
    settle();
    assert(live && enabled && !clicks && equal(list.labels[3], u"开始合成"));
    pick(4, 0);
    /* A queued double press is never a confirmation of freshly painted labels. */
    press(3);
    pick(4, 0);
    assert(!ack && equal(list.labels[4], u"确认合成并保存"));
    pick(3, 0);
    pick(4, 0);
    pick(3, 0);
    api.time_ms += 10001;
    press(4);
    settle();
    assert(!equal(list.labels[4], u"确认合成并保存"));
    pick(3, 0);
    press(4);
    api.time_ms += 200;
    assert(!tick());
    ++view.revision;
    strcpy(frames[0].path, "NEW.NEF");
    settle();
    assert(equal(list.labels[5], u"[x] 1 NEW.NEF"));
    pick(4, 0);
    pick(3, 0);
    view.mask = 7;
    press(4);
    settle();
    view.mask = 15;
    settle();
    for (unsigned i = 0; i < 4; ++i) {
        press(3);
        queue[0] = (FxZ63Menu2Event){i == 0 ? 9u : 1u, i == 1 ? 7u : 1u, i == 2 ? 99u : 3u, i == 3};
        api.time_ms += 200;
        settle();
        assert(!equal(list.labels[4], u"确认合成并保存"));
    }
    pick(3, 0);
    pick(4, 3);
    view.state = PXS_MERGE_RUNNING;
    view.busy = 1;
    settle();
    view.progress = 57;
    api.time_ms += 300;
    settle();
    assert(!ack && equal(list.labels[4], u"正在合成 57%"));
    pick(5, 0);
    pick(2, 0);
    /* Slow ticks and changing progress must not starve cancellation. */
    press(3);
    for (unsigned i = 0; i < 4 && !action; ++i) {
        api.time_ms += 300;
        ++view.progress;
        action = tick();
    }
    assert(action == PXN_CANCEL);
    view.busy = 0;
    view.stop_ready = 0;
    view.mask = 0u;
    view.state = PXS_MERGE_CANCELLED;
    settle();
    assert(!ack && equal(list.labels[4], u"已取消合成"));
    view.stop_ready = 1;
    settle();
    assert(ack == Z63_PIXEL_IDLE_ACK);
    view.state = PXS_MERGE_FAILED;
    view.result = FX_IO;
    settle();
    assert(equal(list.labels[4], u"存储卡读写失败"));
    view.state = PXS_MERGE_DONE;
    view.mask = 15u;
    view.result = FX_OK;
    settle();
    assert(ack == Z63_PIXEL_IDLE_ACK && equal(list.labels[4], u"合成完成"));
    pick(3, 0);
    assert(!ack && equal(list.labels[4], u"确认合成并保存"));
    api.time_ms += 10001u;
    settle();
    assert(ack == Z63_PIXEL_IDLE_ACK);
    binding = 0;
    settle();
    binding = 71;
    settle();
    assert(enabled);
    pick(3, 0);
    press(4);
    api.time_ms += 200;
    assert(!tick());
    view.active = 0;
    api.event = FX_EVENT_STOP;
    settle();
    assert(!live && !enabled && !ack);
    ++api.generation;
    api.event = FX_EVENT_TICK;
    view.active = 1;
    view.count = 33;
    settle();
    assert(!live);
    view.count = 0;
    view.mask = 0;
    view.state = PXS_MERGE_IDLE;
    settle();
    assert(enabled && ack == Z63_PIXEL_IDLE_ACK);
    pick(5, 0);
    pick(2, 4);
    view.scanning = 1;
    settle();
    assert(live && !enabled);
    view.active = 0;
    settle();
    assert(!live);
    for (unsigned i = 0u; i < 100u; ++i) {
        ++api.generation;
        api.event = FX_EVENT_TICK;
        view = (PxnView){.active = 1u, .group = 4u, .stop_ready = 1u};
        settle();
        assert(live && enabled && ack == Z63_PIXEL_IDLE_ACK && !clicks);
        api.event = FX_EVENT_STOP;
        settle();
        assert(!live && !enabled && !ack && !pxn_waiting(&api));
    }
    puts("PASS pixel shift native LIST");
    return 0;
}
