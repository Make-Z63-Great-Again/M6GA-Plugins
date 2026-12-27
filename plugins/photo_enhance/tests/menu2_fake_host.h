/* Host-side stand-in for the z63.menu v2 service, shared by module tests.
 * It keeps the registered rows, applies updates to them and hands out one
 * queued press at a time, the way the Port does. */
#ifndef M6GA_TEST_MENU2_FAKE_HOST_H
#define M6GA_TEST_MENU2_FAKE_HOST_H

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"

#include <string.h>

#define FAKE_MENU_BINDING UINT64_C(0x5678)
#define FAKE_MENU_ROWS 16u
#define FAKE_MENU_HANDLE 0x30u

typedef struct {
    FxZ63Menu2Row row[FAKE_MENU_ROWS];
    uint8_t live[FAKE_MENU_ROWS];
    uint8_t is_m3[FAKE_MENU_ROWS];
    uint32_t count, live_count, updates, list_sets, bad_requests;
    const char *refuse_id;      /* this row is never accepted */
    uint32_t refused;
    uint32_t press_handle, press_kind, press_value, press_ready;
    uint32_t m3_gate_on, m3_recording_busy;
} FakeMenu;

static inline FxZ63Menu2Row *fake_menu_row(FakeMenu *menu, uint32_t handle) {
    uint32_t i = handle - FAKE_MENU_HANDLE;
    return handle >= FAKE_MENU_HANDLE && i < menu->count && menu->live[i]
        ? &menu->row[i] : NULL;
}

static inline uint32_t fake_menu_handle(const FakeMenu *menu, const char *id) {
    for (uint32_t i = 0u; i < menu->count; ++i)
        if (menu->live[i] && strcmp(menu->row[i].id, id) == 0)
            return FAKE_MENU_HANDLE + i;
    return 0u;
}

/* Queue a press. The Port changes the row value itself before it reports. */
static inline int fake_menu_press(FakeMenu *menu, const char *id, uint32_t value) {
    uint32_t handle = fake_menu_handle(menu, id);
    FxZ63Menu2Row *row = fake_menu_row(menu, handle);
    if (!row) return 0;
    row->value = value;
    menu->press_handle = handle;
    menu->press_kind = 1u; /* C2.01 uses activation for every control. */
    menu->press_value = value;
    menu->press_ready = 1u;
    return 1;
}

/* The Port's own limits (z63_menu_declare.c): with a longer text it refuses
 * the whole row, and the row never shows. */
static inline int fake_menu_fits(const uint16_t *text, uint32_t cap, uint32_t max) {
    uint32_t n = 0u;
    while (n < cap && text[n]) ++n;
    return n < cap && n <= max;
}

static inline int fake_menu_texts_fit(const FxZ63Menu2Row *row) {
    if (!fake_menu_fits(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, 16u) ||
        !fake_menu_fits(row->title_en, FX_Z63_MENU2_TEXT_UTF16, 16u) ||
        !fake_menu_fits(row->help_zh, FX_Z63_MENU2_HELP_UTF16, 30u) ||
        !fake_menu_fits(row->help_en, FX_Z63_MENU2_HELP_UTF16, 30u))
        return 0;
    for (uint32_t i = 0u; i < row->option_count && i < FX_Z63_MENU2_OPTIONS; ++i)
        if (!fake_menu_fits(row->options[i], FX_Z63_MENU2_OPTION_UTF16, 12u)) return 0;
    return 1;
}

/* Answer one FX_BIND_CALL on the menu binding. */
static inline void fake_menu_call(FakeMenu *menu, const FxServiceRequest *request,
                                  FxServiceReply *reply) {
    uint32_t cmd = (uint32_t)request->arg[2];
    if ((cmd >> 8) == 3u) {
        uint32_t op3 = cmd & 0xffu;
        reply->result = (uint32_t)FX_ARGUMENT;
        if (op3 == FX_Z63_MENU3_INSERT_ROW && request->bytes == sizeof(FxZ63Menu3Insert) &&
            menu->count < FAKE_MENU_ROWS) {
            FxZ63Menu3Insert ins;
            memcpy(&ins, request->data, sizeof(ins));
            uint32_t existing = fake_menu_handle(menu, ins.id);
            if (existing) {
                reply->value[0] = existing;
                reply->result = (uint32_t)FX_OK;
                return;
            }
            FxZ63Menu2Row *dst = &menu->row[menu->count];
            memset(dst, 0, sizeof(*dst));
            memcpy(dst->id, ins.id, FX_Z63_MENU2_ID_BYTES);
            dst->control = ins.control;
            dst->value = ins.value;
            dst->visible = 1u;
            dst->enabled = 1u;
            menu->live[menu->count] = 1u;
            menu->is_m3[menu->count] = 1u;
            reply->value[0] = FAKE_MENU_HANDLE + menu->count++;
            ++menu->live_count;
            reply->result = (uint32_t)FX_OK;
            return;
        }
        if (op3 == FX_Z63_MENU3_SET_VALUE && request->bytes == sizeof(FxZ63Menu3SetValue)) {
            FxZ63Menu3SetValue sv;
            memcpy(&sv, request->data, sizeof(sv));
            FxZ63Menu2Row *row = fake_menu_row(menu, sv.handle);
            if (row) {
                row->value = (uint32_t)sv.value;
                ++menu->updates;
                reply->result = (uint32_t)FX_OK;
                return;
            }
        }
        if (op3 == FX_Z63_MENU3_POLL_EVENT) {
            if (menu->press_ready && menu->press_handle >= FAKE_MENU_HANDLE &&
                menu->press_handle - FAKE_MENU_HANDLE < menu->count &&
                menu->is_m3[menu->press_handle - FAKE_MENU_HANDLE]) {
                FxZ63Menu3Event ev = {0};
                ev.handle = menu->press_handle;
                ev.kind = FX_Z63_M3_EV_CHOICE;
                ev.value = menu->press_value;
                memcpy(reply->data, &ev, sizeof(ev));
                reply->bytes = (uint32_t)sizeof(ev);
                menu->press_ready = 0u;
                reply->result = (uint32_t)FX_OK;
                return;
            }
            reply->result = (uint32_t)FX_EMPTY;
            return;
        }
        if (op3 == FX_Z63_MENU3_UNREGISTER && request->bytes == 4u) {
            uint32_t h = 0u;
            memcpy(&h, request->data, 4u);
            if (fake_menu_row(menu, h)) {
                menu->live[h - FAKE_MENU_HANDLE] = 0u;
                --menu->live_count;
                reply->result = (uint32_t)FX_OK;
                return;
            }
        }
        ++menu->bad_requests;
        return;
    }
    uint32_t op = cmd - FX_Z63_MENU2_VERSION * 256u;
    uint32_t handle = 0u;
    reply->result = (uint32_t)FX_ARGUMENT;
    if (request->bytes >= sizeof(handle))
        memcpy(&handle, request->data, sizeof(handle));
    if (op == FX_Z63_MENU2_REGISTER) {
        FxZ63Menu2Row row;
        if (request->bytes == sizeof(row) && menu->count < FAKE_MENU_ROWS) {
            memcpy(&row, request->data, sizeof(row));
            if (menu->refuse_id && strcmp(menu->refuse_id, row.id) == 0) {
                ++menu->refused;
                return;
            }
            if (row.size == sizeof(row) && row.version == FX_Z63_MENU2_VERSION &&
                row.id[0] && !row.id[FX_Z63_MENU2_ID_BYTES - 1u] && row.title_zh[0] &&
                row.title_en[0] && row.place &&
            (row.place < FX_Z63_MENU_PLACE_COUNT || FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(row.place)) &&
                !row.reserved && fake_menu_texts_fit(&row) &&
                !fake_menu_handle(menu, row.id)) {
                menu->row[menu->count] = row;
                menu->live[menu->count] = 1u;
                reply->value[0] = FAKE_MENU_HANDLE + menu->count++;
                ++menu->live_count;
                reply->result = (uint32_t)FX_OK;
            }
        }
    } else if (op == FX_Z63_MENU2_UPDATE) {
        FxZ63Menu2Update change;
        FxZ63Menu2Row *row = fake_menu_row(menu, handle);
        if (row && request->bytes == sizeof(change)) {
            memcpy(&change, request->data, sizeof(change));
            if (!change.reserved) {
                row->value = change.value;
                row->visible = change.visible;
                row->enabled = change.enabled;
                for (uint32_t i = 0u; i < row->option_count; ++i)
                    memcpy(row->options[i], change.options[i], sizeof(row->options[i]));
                ++menu->updates;
                reply->result = (uint32_t)FX_OK;
            }
        }
    } else if (op == FX_Z63_MENU2_UNREGISTER) {
        if (fake_menu_row(menu, handle)) {
            menu->live[handle - FAKE_MENU_HANDLE] = 0u;
            --menu->live_count;
            reply->result = (uint32_t)FX_OK;
        }
    } else if (op == FX_Z63_MENU2_EVENT) {
        if (!fake_menu_row(menu, handle)) {
            reply->result = (uint32_t)FX_STALE;
        } else if (menu->press_ready && menu->press_handle == handle) {
            FxZ63Menu2Event event = {handle, menu->press_kind, menu->press_value, 0u};
            memcpy(reply->data, &event, sizeof(event));
            reply->bytes = (uint32_t)sizeof(event);
            menu->press_ready = 0u;
            reply->result = (uint32_t)FX_OK;
        } else {
            reply->result = (uint32_t)FX_EMPTY;
        }
    } else if (op == FX_Z63_MENU2_LIST_SET) {
        FxZ63Menu2Row *row = fake_menu_row(menu, handle);
        if (row && row->control == FX_Z63_MENU2_CONTROL_LIST &&
            request->bytes == sizeof(FxZ63Menu2ListChunk)) {
            ++menu->list_sets;
            reply->result = (uint32_t)FX_OK;
        }
    }
    if (reply->result == (uint32_t)FX_ARGUMENT) ++menu->bad_requests;
}
#endif
