#ifndef M6GA_MENU2_TOGGLE_H
#define M6GA_MENU2_TOGGLE_H

/* Two z63.menu v2 rows share one z63.gate value and one request stream. */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

enum {
    MM2_IDLE = 0,
    MM2_OPEN_GATE,
    MM2_OPEN_MENU,
    MM2_LOOKUP,
    MM2_GET,
    MM2_RESYNC_GET,
    MM2_REGISTER,
    MM2_EVENT,
    MM2_SET,
    MM2_UPDATE,
    MM2_PERSIST,
};

/* The switch can change without this row: the saved state is compared after
 * boot, and other menus and tools can set it. */
#define MM2_GATE_POLL_MS 2000u
enum { MM2_SWITCH, MM2_PHOTO, MM2_ROWS };

typedef struct {
    const char *row_id;
    const char *photo_id;
    const char *gate_id;
    uint32_t place;
    uint32_t photo_place;
    int32_t order;
    const uint16_t *title_zh;
    const uint16_t *title_en;
    const uint16_t *help_zh;
    const uint16_t *help_en;
} M6gaMenu2Spec;

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t ready;
    uint32_t task;
    uint64_t gate_binding;
    uint64_t menu_binding;
    uint32_t menu_handle[MM2_ROWS];
    uint32_t feature_code;
    uint32_t gate_value;
    uint32_t pending_value;
    uint8_t gate_open;
    uint8_t menu_open;
    uint8_t value_ready;
    uint8_t row;
    uint8_t next_row;
    uint8_t update_pending;
    uint8_t persist_pending;
    uint64_t retry_at;
    uint64_t photo_retry_at;
    uint64_t next_poll_at;
    uint64_t gate_poll_at;
} M6gaMenu2Toggle;

static inline void mm2_zero(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0u; i < n; ++i) b[i] = 0u;
}

static inline void mm2_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static inline void mm2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    while (i < cap) dst[i++] = 0u;
}

static inline void mm2_reset(M6gaMenu2Toggle *m, uint32_t owner, uint32_t generation) {
    mm2_zero(m, (uint32_t)sizeof(*m));
    m->owner = owner;
    m->generation = generation;
    m->ready = 1u;
}

static inline int mm2_open_ok(const FxServiceReply *r) {
    return r->result == (uint32_t)FX_OK && r->value[0] != 0u &&
           r->value[1] == (uint64_t)FX_BIND_DEVICE &&
           r->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static inline int mm2_register(M6gaMenu2Toggle *m, const FxServiceModule *api,
                               const M6gaMenu2Spec *spec) {
    FxZ63Menu2Row row;
    mm2_zero(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    mm2_copy_id(row.id, m->row == MM2_PHOTO ? spec->photo_id : spec->row_id);
    row.place = m->row == MM2_PHOTO ? spec->photo_place : spec->place;
    row.order = spec->order;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    mm2_copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, spec->title_zh);
    mm2_copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, spec->title_en);
    mm2_copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, spec->help_zh);
    mm2_copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, spec->help_en);
    row.value = m->gate_value ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    if (fx_sdk_z63_menu2_register(&m->client, api, m->menu_binding, &row) != FX_OK)
        return 0;
    m->task = MM2_REGISTER;
    return 1;
}

static inline int mm2_update(M6gaMenu2Toggle *m, const FxServiceModule *api) {
    FxZ63Menu2Update upd;
    mm2_zero(&upd, (uint32_t)sizeof(upd));
    upd.handle = m->menu_handle[m->row];
    upd.value = m->gate_value ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = 1u;
    if (fx_sdk_z63_menu2_update(&m->client, api, m->menu_binding, &upd) != FX_OK)
        return 0;
    m->task = MM2_UPDATE;
    return 1;
}

static inline void mm2_sync_rows(M6gaMenu2Toggle *m) {
    for (uint32_t i = 0u; i < MM2_ROWS; ++i)
        if (m->menu_handle[i]) m->update_pending |= 1u << i;
}

/* An older Port may reject native rows. Keep the catalog switch and RAW work live. */
static inline void mm2_row_error(M6gaMenu2Toggle *m, uint64_t now, FxResult res) {
    int unsupported = res == FX_CAPABILITY || res == FX_ARGUMENT || res == FX_INTERRUPTED;
    if (res == FX_STALE || unsupported) {
        m->menu_handle[m->row] = 0u;
        m->update_pending &= ~(1u << m->row);
    }
    if (m->row == MM2_PHOTO)
        m->photo_retry_at = unsupported ? UINT64_MAX : now + 500u;
    else
        m->retry_at = now + 500u;
}

static inline int mm2_run(M6gaMenu2Toggle *m, const FxServiceModule *api,
                          const M6gaMenu2Spec *spec) {
    if (!m || !api || !spec) return 0;
    if (!m->ready || m->owner != api->owner || m->generation != api->generation)
        mm2_reset(m, api->owner, api->generation);
    if (api->event == FX_EVENT_STOP)
        return 0;
    if (m->client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&m->client, api, &reply);
        if (taken == FX_BUSY) return 1;
        uint32_t done = m->task;
        m->task = MM2_IDLE;
        if (taken != FX_OK) {
            m->client.pending = 0u;
            m->value_ready = 0u;
            m->retry_at = api->time_ms + 1000u;
            return 0;
        }
        FxResult res = (FxResult)reply.result;
        switch (done) {
        case MM2_OPEN_GATE:
            if (mm2_open_ok(&reply)) {
                m->gate_binding = reply.value[0];
                m->gate_open = 1u;
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case MM2_OPEN_MENU:
            if (mm2_open_ok(&reply)) {
                m->menu_binding = reply.value[0];
                m->menu_open = 1u;
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case MM2_LOOKUP: {
            uint32_t code = 0u;
            if (fx_sdk_z63_gate_take_lookup(&reply, &code) == FX_OK && code)
                m->feature_code = code;
            else
                m->retry_at = api->time_ms + 1000u;
            break;
        }
        case MM2_GET:
        case MM2_RESYNC_GET:
            m->gate_poll_at = api->time_ms + MM2_GATE_POLL_MS;
            if (res == FX_OK && reply.value[0] <= 1u) {
                const uint32_t was = m->gate_value;
                m->gate_value = (uint32_t)reply.value[0];
                m->value_ready = 1u;
                if (done == MM2_RESYNC_GET || m->gate_value != was)
                    mm2_sync_rows(m);
            } else {
                m->value_ready = 0u;
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case MM2_REGISTER: {
            uint32_t h = 0u;
            FxResult r = fx_sdk_z63_menu2_take_register(&reply, &h);
            if (r == FX_OK && h != m->menu_handle[!m->row]) {
                m->menu_handle[m->row] = h;
                m->next_poll_at = api->time_ms + 250u;
            } else {
                mm2_row_error(m, api->time_ms, r);
            }
            break;
        }
        case MM2_EVENT: {
            FxZ63Menu2Event ev;
            FxResult r = fx_sdk_z63_menu2_take_event(&reply, &ev);
            m->next_poll_at = api->time_ms + 250u;
            if (r == FX_OK && ev.handle == m->menu_handle[m->row] &&
                ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && !ev.reserved && ev.value <= 1u) {
                m->pending_value = ev.value;
                if (fx_sdk_z63_gate_set(&m->client, api, m->gate_binding,
                                        m->feature_code, ev.value) == FX_OK) {
                    m->task = MM2_SET;
                    return 1;
                }
                m->retry_at = api->time_ms + 500u;
            } else if (r != FX_OK && r != FX_EMPTY)
                mm2_row_error(m, api->time_ms, r);
            break;
        }
        case MM2_SET:
            if (res == FX_OK) {
                m->gate_value = m->pending_value;
                mm2_sync_rows(m);
                m->persist_pending = 1u;
            } else {
                if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding,
                                        m->feature_code) == FX_OK) {
                    m->task = MM2_RESYNC_GET;
                    return 1;
                }
                m->retry_at = api->time_ms + 500u;
            }
            break;
        case MM2_UPDATE:
            if (res == FX_OK)
                m->update_pending &= ~(1u << m->row);
            else
                mm2_row_error(m, api->time_ms, res);
            break;
        case MM2_PERSIST:
            if (res == FX_OK || res == FX_STATE || res == FX_CAPABILITY)
                m->persist_pending = 0u;
            else
                m->retry_at = api->time_ms + 500u;
            break;
        default:
            break;
        }
    }
    if (api->time_ms < m->retry_at)
        return 0;
    if (!m->gate_open) {
        if (fx_sdk_open(&m->client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION) == FX_OK) {
            m->task = MM2_OPEN_GATE;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->menu_open) {
        if (fx_sdk_open(&m->client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION) == FX_OK) {
            m->task = MM2_OPEN_MENU;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->feature_code) {
        if (fx_sdk_z63_gate_lookup(&m->client, api, m->gate_binding, spec->gate_id) == FX_OK) {
            m->task = MM2_LOOKUP;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->value_ready) {
        if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding, m->feature_code) == FX_OK) {
            m->task = MM2_GET;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    for (uint32_t i = 0; i < MM2_ROWS; ++i) {
        if (i == MM2_PHOTO && api->time_ms < m->photo_retry_at) continue;
        if (m->menu_handle[i] && !(m->update_pending & (1u << i))) continue;
        m->row = (uint8_t)i;
        if (m->menu_handle[i] ? mm2_update(m, api) : mm2_register(m, api, spec)) return 1;
        mm2_row_error(m, api->time_ms, FX_BUSY);
        return 0;
    }
    if (m->persist_pending) {
        if (fx_sdk_z63_gate_persist(&m->client, api, m->gate_binding) == FX_OK) {
            m->task = MM2_PERSIST;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (api->time_ms >= m->gate_poll_at) {
        if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding, m->feature_code) == FX_OK) {
            m->task = MM2_GET;
            return 1;
        }
        m->gate_poll_at = api->time_ms + 250u;
    }
    if (api->time_ms >= m->next_poll_at) {
        /* Rotate once per poll so a busy menu never monopolizes a RAW tick. */
        m->row = m->next_row && m->menu_handle[MM2_PHOTO] && api->time_ms >= m->photo_retry_at
            ? MM2_PHOTO : MM2_SWITCH;
        if (fx_sdk_z63_menu2_event(&m->client, api, m->menu_binding, m->menu_handle[m->row]) == FX_OK) {
            m->next_row = !m->row;
            m->task = MM2_EVENT;
            return 1;
        }
        m->next_poll_at = api->time_ms + 250u;
    }
    return 0;
}

/* 1 while a menu request is still waiting for its reply. Check it before a stop
 * path submits anything: the module has a single request slot. A reply that is
 * already past ours means ours was answered and dropped by the stop path. */
static inline int mm2_waiting(const M6gaMenu2Toggle *m, const FxServiceModule *api) {
    return m->owner == api->owner && m->generation == api->generation &&
           m->client.pending && api->exchange &&
           api->exchange->reply.sequence < m->client.pending;
}

/* Returns 1 when a menu exchange is in flight, 0 when idle.
 * Core numbers all requests of one module as a single gapless series, so the
 * menu continues the numbering of the module's own client and hands it back.
 * It never submits while that client has a request in flight. */
static inline int mm2_step(M6gaMenu2Toggle *m, FxSdkClient *client,
                           const FxServiceModule *api, const M6gaMenu2Spec *spec) {
    if (!m || !client || !api || !spec || client->pending) return 0;
    if (!m->ready || m->owner != api->owner || m->generation != api->generation)
        mm2_reset(m, api->owner, api->generation);
    m->client.sequence = client->sequence;
    int busy = mm2_run(m, api, spec);
    client->sequence = m->client.sequence;
    return busy;
}

#endif
