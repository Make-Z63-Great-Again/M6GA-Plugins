#include "pixel_shift_native.h"
#include "pixel_shift_menu.h"

/* One LIST_SET replaces a whole page without changing live Nikon widgets. */
enum { GROUP, CLEAR, SCAN, START, STATUS, FIRST_FILE, FILES = 4, PAGE = FIRST_FILE + FILES, ROWS };
_Static_assert(ROWS <= FX_Z63_MENU2_LIST_CHUNK && ROWS <= 10, "one native LIST page");

enum Phase { CHECK, REGISTER, PUT, SHOW, POLL, PAUSE, DRAIN, PROGRESS, REMOVE };
typedef struct {
    FxSdkClient client;
    uint32_t owner, generation, handle, first, initial, renew_ack;
    uint64_t binding, next_poll, next_progress, retry, confirm_until;
    enum Phase phase;
    PxnView shown;
} PxnMenu;
static PxnMenu ui;

static unsigned append(uint16_t *dst, unsigned pos, const uint16_t *text)
{
    while (*text && pos < FX_Z63_MENU2_LIST_LABEL_UTF16 - 1u)
        dst[pos++] = *text++;
    dst[pos] = 0u;
    return pos;
}

static unsigned number(uint16_t *dst, unsigned pos, uint32_t n)
{
    uint16_t digits[11];
    unsigned i = 10u;
    digits[i] = 0u;
    do {
        digits[--i] = (uint16_t)('0' + n % 10u);
        n /= 10u;
    } while (n);
    return append(dst, pos, digits + i);
}

static const uint16_t *failure(uint32_t result)
{
    switch (result) {
    case FX_ARGUMENT: return u"失败: 参数错误";
    case FX_STATE: return u"失败: 当前不可用";
    case FX_CAPABILITY: return u"失败: 不支持此操作";
    case FX_BUDGET: return u"失败: 资源不足";
    case FX_BUSY: return u"相机忙，请重试";
    case FX_STALE: return u"文件已存在或已更改";
    case FX_TIMEOUT: return u"操作超时，请重试";
    case FX_IO: case FX_CLOSE: return u"存储卡读写失败";
    case FX_BOUNDS: return u"失败: 数据超出范围";
    case FX_INTEGRITY: return u"失败: 照片数据无效";
    case FX_EMPTY: return u"没有可用的照片";
    case FX_INTERRUPTED: return u"操作已中断";
    default: return u"合成失败";
    }
}

static int running(const PxnView *v)
{
    return v->busy || v->state == PXS_MERGE_RUNNING;
}

static int can_stop(const PxnView *v)
{
    return v->stop_ready && !v->scanning && !running(v) && !ui.confirm_until &&
           (!v->mask || v->state == PXS_MERGE_DONE);
}

static int ready(const PxnView *v)
{
    return !v->read_only && pxs_supported_group(v->group) && pxs_group_valid(1, v->group, v->mask, v->count, 0);
}

static void filename(uint16_t *dst, const PxnView *v, uint32_t i)
{
    if (i >= v->count) {
        append(dst, 0u, u"-");
        return;
    }
    const char *name = v->frames[i].path;
    for (const char *p = name; *p; ++p)
        if (*p == '/' || *p == '\\') name = p + 1;
    unsigned pos = append(dst, 0u, v->mask & (1u << i) ? u"[x] " : u"[ ] ");
    pos = number(dst, pos, i + 1u);
    dst[pos++] = ' ';
    while (*name && pos < FX_Z63_MENU2_LIST_LABEL_UTF16 - 1u) {
        unsigned char ch = (unsigned char)*name++;
        dst[pos++] = ch >= 32u && ch <= 126u ? ch : '?';
    }
    dst[pos] = 0u;
}

static int more(const PxnView *v)
{
    return v->can_continue && v->count == PXS_MAX_FRAMES;
}

static void labels(FxZ63Menu2ListChunk *chunk, const PxnView *v)
{
    uint16_t (*s)[FX_Z63_MENU2_LIST_LABEL_UTF16] = chunk->labels;
    if (v->scanning) {
        const uint16_t *status = v->retrying ? u"暂时不可用，正在重试" : u"正在扫描照片";
        for (unsigned i = 0; i < ROWS; ++i)
            append(s[i], 0u, i == SCAN ? status : u"-");
        return;
    }
    unsigned pos = number(s[GROUP], append(s[GROUP], 0u, u"每组 "), v->group);
    pos = append(s[GROUP], pos, u" 张  已选 ");
    number(s[GROUP], pos, pxs_selected_count(v->mask));
    if (running(v)) {
        append(s[CLEAR], 0u, u"-");
        append(s[SCAN], 0u, u"-");
        append(s[START], 0u, u"取消合成");
        pos = number(s[STATUS], append(s[STATUS], 0u, u"正在合成 "), v->progress > 100u ? 100u : v->progress);
        append(s[STATUS], pos, u"%");
    } else {
        append(s[CLEAR], 0u, u"清空选择");
        append(s[SCAN], 0u, more(v) && pxs_selected_count(v->mask) == 1u
               ? u"从所选照片开始扫描" : v->count ? u"重新扫描" : u"扫描照片");
        append(s[START], 0u, v->read_only ? u"仅可浏览" : ui.confirm_until ? u"取消确认" : ready(v) ? u"开始合成" : u"请先选好照片");
        const uint16_t *status = v->count ? u"选择照片后开始合成" : u"请选择扫描照片";
        if (v->read_only) status = u"当前不支持合成";
        else if (ui.confirm_until) status = u"确认合成并保存";
        else if (v->state == PXS_MERGE_CANCELLED) status = u"已取消合成";
        else if (v->state == PXS_MERGE_FAILED || v->result != FX_OK) status = failure(v->result);
        else if (v->state == PXS_MERGE_DONE) status = u"合成完成";
        append(s[STATUS], 0u, status);
    }
    for (unsigned i = 0; i < FILES; ++i)
        filename(s[FIRST_FILE + i], v, ui.first + i);
    if (!running(v) && v->count > FILES) {
        pos = number(s[PAGE], 0u, ui.first / FILES + 1u);
        pos = number(s[PAGE], append(s[PAGE], pos, u"/"), (v->count + FILES - 1u) / FILES);
        append(s[PAGE], pos, ui.first + FILES < v->count ? u"  下一页" :
               more(v) && !v->mask ? u"  更多照片" : u"  返回首页");
    } else {
        pos = number(s[PAGE], append(s[PAGE], 0u, u"共 "), v->count);
        append(s[PAGE], pos, u" 张");
    }
}

static int valid(const PxnView *v)
{
    if (!v->active) return 0;
    if (v->scanning) return 1;
    if (v->state > PXS_MERGE_CANCELLED || v->count > PXS_MAX_FRAMES ||
        (v->count && !v->frames)) return 0;
    for (uint32_t i = 0u; i < v->count; ++i)
        if (!pxs_frame_path_valid(v->frames[i].path)) return 0;
    return 1;
}

static int changed(const PxnView *v)
{
    const PxnView *s = &ui.shown;
    if (s->scanning && v->scanning) return !s->active || s->retrying != v->retrying;
    return !s->active || s->scanning != v->scanning || s->revision != v->revision || s->count != v->count ||
           s->can_continue != v->can_continue || s->read_only != v->read_only ||
           s->group != v->group || s->mask != v->mask || s->busy != v->busy ||
           s->result != v->result || s->state != v->state || can_stop(s) != can_stop(v);
}

static uint32_t click(const PxnView *v, uint32_t item, uint64_t now)
{
    if (running(v)) return item == START ? PXN_CANCEL : 0u;
    if (item == GROUP) return PXM_ACTION_CYCLE_SIZE;
    if (item == CLEAR) return PXM_ACTION_CLEAR;
    if (item == SCAN) return more(v) && pxs_selected_count(v->mask) == 1u ? PXN_CONTINUE : 4u;
    if (item >= FIRST_FILE && item < PAGE) {
        uint32_t i = ui.first + item - FIRST_FILE;
        if (i < v->count) return 16u + i;
    } else if (item == PAGE && v->count > FILES) {
        if (more(v) && !v->mask && ui.first + FILES >= v->count) return PXN_CONTINUE;
        ui.first = ui.first + FILES < v->count ? ui.first + FILES : 0u;
        ui.confirm_until = 0u;
        ui.phase = PAUSE;
    } else if (item == START && ready(v)) {
        ui.confirm_until = ui.confirm_until ? 0u : now + 10000u;
        ui.phase = PAUSE;
    } else if (item == STATUS && now < ui.confirm_until && ready(v)) {
        return PXM_ACTION_MERGE;
    }
    return 0u;
}

int pxn_waiting(const FxServiceModule *api)
{
    return api && api->exchange && ui.owner == api->owner && ui.generation == api->generation &&
           ui.client.pending && api->exchange->reply.sequence < ui.client.pending;
}

static FxResult submit(const FxServiceModule *api, const PxnView *v)
{
    FxSdkClient *c = &ui.client;
    switch (ui.phase) {
    case CHECK:
        return fx_sdk_z63_menu2(c, api, ui.binding, FX_Z63_MENU2_PLACE_INFO, 0, 0u);
    case REGISTER: {
        const FxZ63Menu2Row row = {
            .size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "pxshift.retouch",
            .place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu),
            .control = FX_Z63_MENU2_CONTROL_LIST, .order = 40,
            .title_zh = u"像素位移合成", .title_en = u"Pixel shift",
            .help_zh = u"选择每组张数和照片，开始合成后确认保存。",
            .help_en = u"Pick photos, confirm to save."
        };
        return fx_sdk_z63_menu2_register(c, api, ui.binding, &row);
    }
    case PUT:
    case PROGRESS: {
        FxZ63Menu2ListChunk chunk = {.handle = ui.handle, .total = ROWS, .count = ROWS,
                                      .selected = FX_Z63_MENU2_LIST_NO_SELECTION};
        labels(&chunk, v);
        ui.shown = *v;
        return fx_sdk_z63_menu2(c, api, ui.binding, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk));
    }
    case SHOW:
    case PAUSE: {
        const FxZ63Menu2Update change = {.handle = ui.handle, .visible = 1u, .enabled = ui.phase == SHOW,
            .value = ui.phase == SHOW && can_stop(v) ? Z63_PIXEL_IDLE_ACK : 0u};
        return fx_sdk_z63_menu2_update(c, api, ui.binding, &change);
    }
    case POLL:
    case DRAIN:
        return fx_sdk_z63_menu2_event(c, api, ui.binding, ui.handle);
    case REMOVE:
        return fx_sdk_z63_menu2_unregister(c, api, ui.binding, ui.handle);
    }
    return FX_STATE;
}

static FxResult finish(const FxServiceModule *api, const PxnView *v, uint32_t *action)
{
    FxServiceReply reply;
    FxResult rc = fx_sdk_take(&ui.client, api, &reply);
    if (rc != FX_OK) {
        ui.client.pending = 0u;
        return FX_INTEGRITY;
    }
    rc = (FxResult)reply.result;
    if ((ui.phase == POLL || ui.phase == DRAIN) && rc == FX_EMPTY) {
        if (ui.phase == DRAIN) ui.phase = PUT;
        else if (ui.renew_ack) ui.phase = SHOW;
        else ui.next_poll = api->time_ms + 150u;
        return FX_OK;
    }
    if (rc != FX_OK) return rc;
    switch (ui.phase) {
    case CHECK:
        if (!(reply.value[1] & FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG)) return FX_CAPABILITY;
        ui.phase = REGISTER;
        break;
    case REGISTER:
        if (reply.value[0] > UINT32_MAX || fx_sdk_z63_menu2_take_register(&reply, &ui.handle) != FX_OK)
            return FX_INTEGRITY;
        ui.initial = 1u;
        ui.phase = PUT;
        break;
    case PUT: ui.phase = SHOW; break;
    case SHOW:
        ui.initial = 0u;
        ui.renew_ack = 0u;
        ui.next_poll = api->time_ms;
        ui.phase = POLL;
        break;
    case PROGRESS:
        ui.next_progress = api->time_ms + 250u;
        ui.phase = POLL;
        break;
    case PAUSE: ui.phase = DRAIN; break;
    case DRAIN: break; /* Disabled first, then discard every click on the old labels. */
    case POLL: {
        FxZ63Menu2Event ev;
        ui.next_poll = api->time_ms + 150u;
        if (!v->scanning && !changed(v) && fx_sdk_z63_menu2_take_event(&reply, &ev) == FX_OK &&
            ev.handle == ui.handle && ev.event == 1u && !ev.reserved && ev.value < ROWS) {
            *action = click(v, ev.value, api->time_ms);
            if (*action) {
                ui.confirm_until = 0u;
                ui.phase = PAUSE;
            }
            /* A no-op consumed the ACK. Poll through queued presses before renewing it. */
            if (ui.phase == POLL && can_stop(v)) {
                ui.renew_ack = 1u;
                ui.next_poll = api->time_ms;
            }
        }
        break;
    }
    case REMOVE:
        ui.handle = 0u;
        ui.phase = REGISTER;
        break;
    }
    return FX_OK;
}

int pxn_step(FxSdkClient *client, const FxServiceModule *api, uint64_t menu_binding,
             const PxnView *v, uint32_t *action)
{
    if (!client || client->pending || !api || !api->exchange || !v || !action) return 0;
    if (ui.owner != api->owner || ui.generation != api->generation)
        ui = (PxnMenu){.owner = api->owner, .generation = api->generation, .binding = menu_binding};
    int bound = menu_binding && (api->capabilities & FX_SDK_BINDING);
    int active = bound && api->event != FX_EVENT_STOP && valid(v);
    if (!active || ui.binding != menu_binding || changed(v) ||
        (ui.confirm_until && api->time_ms >= ui.confirm_until)) {
        ui.confirm_until = 0u;
        ui.shown.active = 0u;
    }
    if (!active || ui.shown.revision != v->revision || ui.shown.count != v->count) ui.first = 0u;
    if (pxn_waiting(api)) return 1;
    if (menu_binding && ui.binding != menu_binding) {
        ui = (PxnMenu){.owner = api->owner, .generation = api->generation, .binding = menu_binding};
    }
    if (ui.client.pending) {
        enum Phase done = ui.phase;
        FxResult rc = finish(api, v, action);
        if (rc == FX_STALE) {
            ui.handle = 0u;
            ui.phase = CHECK;
        }
        if (rc != FX_OK) {
            ui.confirm_until = 0u;
            ui.shown.active = 0u;
            ui.retry = api->time_ms + 500u;
        }
        if (*action) return 1;
        if (active && done == PROGRESS && !changed(v)) return 0;
    }
    if (!bound) return 0;
    if (!active) {
        if (!ui.handle) return 0;
        if (ui.phase == REMOVE && api->time_ms < ui.retry) return 0;
        ui.phase = REMOVE;
    } else {
        if (api->time_ms < ui.retry) return 0;
        /* Publish the first status page even on a slow scan. A rescan keeps
         * the existing LIST paused until the old events have been drained. */
        if (ui.phase == SHOW) {
            if (ui.shown.scanning && !ui.initial) {
                if (!v->scanning) ui.phase = DRAIN;
                else if (changed(v)) ui.phase = PUT;
                else return 0;
            } else if (changed(v)) ui.phase = PUT;
        }
        if (ui.phase == POLL || ui.phase == PROGRESS) {
            if (ui.shown.scanning && v->scanning) {
                if (!changed(v)) return 0;
                ui.phase = PROGRESS;
            } else if (changed(v)) ui.phase = PAUSE;
            else if (api->time_ms >= ui.next_poll) ui.phase = POLL;
            else if (running(v) && ui.shown.progress != v->progress && api->time_ms >= ui.next_progress)
                ui.phase = PROGRESS;
            else return 0;
        }
    }
    ui.client.sequence = client->sequence;
    FxResult rc = submit(api, v);
    client->sequence = ui.client.sequence;
    return rc == FX_OK;
}
