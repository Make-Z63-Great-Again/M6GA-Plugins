/* debug_bridge — Plan A on-card FDBG business plugin.
 *
 * The Port exposes only the fixed PTP hook/trampoline, APP_READY/preimage
 * gates and the typed camera.debug.control primitives. This EL0 module owns
 * the host wire protocol (FDBG v2 request validation, FDBR response framing,
 * request-id idempotency), the PTP_NEXT -> primitive -> PTP_COMMIT handoff,
 * menu text/actions and the enable state machine. It never touches Flash,
 * NOR, NAND, NVM or raw firmware addresses, and it uses only fixed-size
 * pointer-free FxServiceExchange records.
 */
#include "fenestra_sdk.h"
#include "fenestra_memory.h"
#include "fenestra_debug_control.h"

#define DBG_BINDING FX_Z63_DEBUG_CONTROL_BINDING
#define DBG_VERSION FX_Z63_DEBUG_CONTROL_VERSION
#define DBG_HEADER FX_Z63_DEBUG_HEADER
#define DBG_FRAME_MAX FX_Z63_DEBUG_CONTROL_FRAME_MAX
#define DBG_RESPONSE_MAX FX_Z63_DEBUG_CONTROL_RESPONSE_MAX
#define DBG_RESPONSE_DATA_MAX (DBG_RESPONSE_MAX - DBG_HEADER)
#define DBG_MAX_DATA FX_Z63_DEBUG_MAX_DATA
#define DBG_MAX_NAME FX_Z63_DEBUG_FS_MAX_NAME
#define DBG_FS_BEGIN_BYTES 104u /* sizeof(FxZ63DebugFsBegin) */
#define DBG_PROBE_WRITE_MAX 64u /* FX_Z63_DEBUG_MAX_PAYLOAD */

/* Mirrors Core FX_PTP_* result codes (fenestra_ptp.h); kept local so this
 * portable EL0 module needs no PTP transport internals. */
enum {
    DBG_PTP_OK = 0,
    DBG_PTP_ARGUMENT = 1,
    DBG_PTP_CLOSED = 2,
    DBG_PTP_STALE = 3,
    DBG_PTP_BUSY = 4,
    DBG_PTP_UNSUPPORTED = 5,
    DBG_PTP_INTEGRITY = 6,
    DBG_PTP_EMPTY = 7,
};

enum { PENDING_NONE, PENDING_OPEN, PENDING_STATUS, PENDING_NEXT, PENDING_CALL,
       PENDING_COMMIT, PENDING_BULK, PENDING_UI, PENDING_EVENTS, PENDING_ACTION };

enum { UI_PAGE = 1u, UI_STATUS, UI_ENABLE, UI_DISABLE, UI_INFO };

#define CACHE_SLOTS 2u
typedef struct {
    uint32_t valid, request_id, request_bytes, response_bytes;
    uint8_t request[DBG_FRAME_MAX];
    uint8_t response[DBG_RESPONSE_MAX];
} FxDbgCacheEntry;

static FxSdkClient client;
static uint64_t binding;
static uint32_t pending;
static uint64_t next_open_at, next_poll_at, next_ui_at, hot_until;
static uint32_t enabled;
static uint32_t last_status;
static uint32_t ui_ready, ui_unsupported, ui_dirty, ui_row;
static uint32_t ui_revision[UI_INFO + 1u];
static uint32_t ui_action;
static FxZ63DebugStatus bridge_status;
static FxZ63DebugBindingStatus binding_status;
static FxZ63DebugControlCall active_call;

static uint32_t job_active, job_need_commit;
static uint32_t job_generation, job_request_id, job_echoed_id, job_opcode;
static uint64_t job_session;
static uint8_t job_frame[DBG_FRAME_MAX];
static uint32_t job_frame_bytes;
static uint8_t response_frame[DBG_RESPONSE_MAX];
static uint32_t response_bytes;
static FxDbgCacheEntry cache[CACHE_SLOTS];
static uint32_t cache_next;

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}
static uint64_t get64(const uint8_t *p) {
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}
static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    for (uint32_t i = 0u; i < 4u; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

/* Menu text migrated from the legacy EL0 shell. It stays ASCII because
 * C2.01's stock font has no guaranteed CJK coverage for module labels. */
static const char *status_text(void) {
    if (!binding) return "Service unavailable on this port.";
    if (last_status != FX_Z63_DEBUG_OK) {
        return enabled ? "Enabled; last request was rejected."
                       : "Request rejected; debug bridge is disabled.";
    }
    if (!enabled) return "Disabled. PTP closed; Flash/NVM blocked.";
    return "Enabled. RAM debug active; Flash/NVM blocked.";
}

static void text_copy(char *out, uint32_t capacity, const char *text) {
    uint32_t i = 0u;
    if (!out || !capacity) return;
    while (text && text[i] && i + 1u < capacity) {
        out[i] = text[i];
        ++i;
    }
    out[i] = 0;
}

static uint32_t make_response(uint8_t *out, uint32_t opcode, uint32_t request_id,
                              uint32_t status, const uint8_t *data,
                              uint32_t data_bytes) {
    if (!out) return 0u;
    if (status != FX_Z63_DEBUG_OK) data_bytes = 0u;
    if (data_bytes > DBG_RESPONSE_DATA_MAX) {
        status = FX_Z63_DEBUG_INTEGRITY;
        data_bytes = 0u;
    }
    memset(out, 0, DBG_HEADER);
    memcpy(out, "FDBR", 4u);
    put16(out + 4, (uint16_t)FX_Z63_DEBUG_PROTOCOL_VERSION);
    put16(out + 6, (uint16_t)opcode);
    put32(out + 8, request_id);
    put32(out + 12, status);
    put32(out + 16, data_bytes);
    put32(out + 20, 1u);
    put32(out + 24, 0u);
    put32(out + 28, 0u);
    if (data_bytes) memcpy(out + DBG_HEADER, data, data_bytes);
    return DBG_HEADER + data_bytes;
}

static void cache_store(const uint8_t *request, uint32_t request_bytes,
                        const uint8_t *response, uint32_t bytes) {
    if (!request || !response || request_bytes > DBG_FRAME_MAX ||
        bytes > DBG_RESPONSE_MAX)
        return;
    FxDbgCacheEntry *entry = &cache[cache_next % CACHE_SLOTS];
    ++cache_next;
    entry->request_id = (uint32_t)get32(request + 8);
    entry->request_bytes = request_bytes;
    memcpy(entry->request, request, request_bytes);
    entry->response_bytes = bytes;
    memcpy(entry->response, response, bytes);
    entry->valid = 1u;
}

static const FxDbgCacheEntry *cache_lookup(const uint8_t *request,
                                           uint32_t request_bytes, int *conflict) {
    if (conflict) *conflict = 0;
    if (!request || request_bytes < DBG_HEADER) return 0;
    const uint32_t id = get32(request + 8);
    for (uint32_t i = 0u; i < CACHE_SLOTS; ++i) {
        const FxDbgCacheEntry *entry = &cache[i];
        if (!entry->valid || entry->request_id != id) continue;
        if (entry->request_bytes == request_bytes &&
            memcmp(entry->request, request, request_bytes) == 0)
            return entry;
        if (conflict) *conflict = 1;
        return 0;
    }
    return 0;
}

/* Translate a validated FDBG opcode into the Port's typed primitive call. */
static uint32_t map_call(const uint8_t *in, uint32_t bytes,
                         FxZ63DebugControlCall *call) {
    if (!in || !call || bytes < DBG_HEADER) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t opcode = get16(in + 6);
    const uint32_t arg0 = get32(in + 12);
    const uint64_t address = get64(in + 16);
    const uint32_t arg1 = get32(in + 24);
    const uint32_t payload_bytes = bytes - DBG_HEADER;
    if (bytes > DBG_FRAME_MAX) return FX_Z63_DEBUG_ARGUMENT;

    switch (opcode) {
    case FX_Z63_DEBUG_PROBE_WRITE:
        if (payload_bytes != arg1 || !payload_bytes || payload_bytes > DBG_PROBE_WRITE_MAX)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_STAT:
    case FX_Z63_DEBUG_FS_READ_CHUNK:
        if (payload_bytes != arg1 || !payload_bytes || payload_bytes >= DBG_MAX_NAME)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_WRITE_BEGIN:
        if (payload_bytes != arg1 || payload_bytes != DBG_FS_BEGIN_BYTES)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_WRITE_CHUNK:
        if (payload_bytes != arg1 || !payload_bytes ||
            payload_bytes > FX_Z63_DEBUG_FS_CHUNK)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_LIST:
        if (payload_bytes != arg1 || arg1 > 12u) return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_DELETE:
    case FX_Z63_DEBUG_FS_ROLLBACK:
        if (payload_bytes != arg1 || !payload_bytes || payload_bytes >= DBG_MAX_NAME)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_BACKUPS:
        if (payload_bytes != arg1 || arg1 >= DBG_MAX_NAME)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    case FX_Z63_DEBUG_FS_CAPS:
        if (payload_bytes != 0u || arg1 != 0u || address != 0u)
            return FX_Z63_DEBUG_ARGUMENT;
        break;
    default:
        if (bytes != DBG_HEADER) return FX_Z63_DEBUG_ARGUMENT;
        break;
    }

    memset(call, 0, sizeof(*call));
    call->arg0 = arg0;
    call->arg1 = arg1;
    call->address = address;
    call->bytes = payload_bytes;
    if (payload_bytes) memcpy(call->payload, in + DBG_HEADER, payload_bytes);
    switch (opcode) {
    case FX_Z63_DEBUG_STATUS: call->command = FX_Z63_DEBUG_CONTROL_STATUS; break;
    case FX_Z63_DEBUG_REGISTERS: call->command = FX_Z63_DEBUG_CONTROL_REGISTERS; break;
    case FX_Z63_DEBUG_READ_MEMORY: call->command = FX_Z63_DEBUG_CONTROL_READ_MEMORY; break;
    case FX_Z63_DEBUG_MODULES: call->command = FX_Z63_DEBUG_CONTROL_MODULES; break;
    case FX_Z63_DEBUG_LOGS: call->command = FX_Z63_DEBUG_CONTROL_LOGS; break;
    case FX_Z63_DEBUG_MENU: call->command = FX_Z63_DEBUG_CONTROL_MENU; break;
    case FX_Z63_DEBUG_TRIGGER: call->command = FX_Z63_DEBUG_CONTROL_TRIGGER; break;
    case FX_Z63_DEBUG_WRITE_MEMORY:
        /* Hard refusal before any Port call; the Port has no such primitive. */
        return FX_Z63_DEBUG_DENIED;
    case FX_Z63_DEBUG_REMOTE_KEY: call->command = FX_Z63_DEBUG_CONTROL_REMOTE_KEY; break;
    case FX_Z63_DEBUG_REMOTE_TOGGLE:
        call->command = FX_Z63_DEBUG_CONTROL_REMOTE_TOGGLE; break;
    case FX_Z63_DEBUG_REMOTE_TEST: call->command = FX_Z63_DEBUG_CONTROL_REMOTE_TEST; break;
    case FX_Z63_DEBUG_CONFIG_GET: call->command = FX_Z63_DEBUG_CONTROL_CONFIG_GET; break;
    case FX_Z63_DEBUG_CONFIG_SET: call->command = FX_Z63_DEBUG_CONTROL_CONFIG_SET; break;
    case FX_Z63_DEBUG_PROBE_WRITE: call->command = FX_Z63_DEBUG_CONTROL_PROBE_WRITE; break;
    case FX_Z63_DEBUG_PROBE_READ: call->command = FX_Z63_DEBUG_CONTROL_PROBE_READ; break;
    case FX_Z63_DEBUG_GATE_GET: call->command = FX_Z63_DEBUG_CONTROL_GATE_GET; break;
    case FX_Z63_DEBUG_GATE_SET: call->command = FX_Z63_DEBUG_CONTROL_GATE_SET; break;
    case FX_Z63_DEBUG_DIAG_DUMP: call->command = FX_Z63_DEBUG_CONTROL_DIAG_DUMP; break;
    case FX_Z63_DEBUG_DIAG_READ: call->command = FX_Z63_DEBUG_CONTROL_DIAG_READ; break;
    case FX_Z63_DEBUG_FLAG_CLEAR: call->command = FX_Z63_DEBUG_CONTROL_FLAG_CLEAR; break;
    case FX_Z63_DEBUG_FS_STAT: call->command = FX_Z63_DEBUG_CONTROL_FS_STAT; break;
    case FX_Z63_DEBUG_FS_READ_CHUNK:
        call->command = FX_Z63_DEBUG_CONTROL_FS_READ_CHUNK; break;
    case FX_Z63_DEBUG_FS_WRITE_BEGIN:
        call->command = FX_Z63_DEBUG_CONTROL_FS_WRITE_BEGIN; break;
    case FX_Z63_DEBUG_FS_WRITE_CHUNK:
        call->command = FX_Z63_DEBUG_CONTROL_FS_WRITE_CHUNK; break;
    case FX_Z63_DEBUG_FS_WRITE_COMMIT:
        call->command = FX_Z63_DEBUG_CONTROL_FS_WRITE_COMMIT; break;
    case FX_Z63_DEBUG_FS_WRITE_ABORT:
        call->command = FX_Z63_DEBUG_CONTROL_FS_WRITE_ABORT; break;
    case FX_Z63_DEBUG_UI_TAP: call->command = FX_Z63_DEBUG_CONTROL_UI_TAP; break;
    case FX_Z63_DEBUG_UI_GOTO: call->command = FX_Z63_DEBUG_CONTROL_UI_GOTO; break;
    case FX_Z63_DEBUG_UI_STATE: call->command = FX_Z63_DEBUG_CONTROL_UI_STATE; break;
    case FX_Z63_DEBUG_FS_LIST: call->command = FX_Z63_DEBUG_CONTROL_FS_LIST; break;
    case FX_Z63_DEBUG_FS_DELETE: call->command = FX_Z63_DEBUG_CONTROL_FS_DELETE; break;
    case FX_Z63_DEBUG_FS_BACKUPS: call->command = FX_Z63_DEBUG_CONTROL_FS_BACKUPS; break;
    case FX_Z63_DEBUG_FS_ROLLBACK: call->command = FX_Z63_DEBUG_CONTROL_FS_ROLLBACK; break;
    case FX_Z63_DEBUG_FS_AUDIT: call->command = FX_Z63_DEBUG_CONTROL_FS_AUDIT; break;
    case FX_Z63_DEBUG_FS_CAPS: call->command = FX_Z63_DEBUG_CONTROL_CAPS; break;
    default: return FX_Z63_DEBUG_UNSUPPORTED;
    }
    return FX_Z63_DEBUG_OK;
}

static uint32_t map_service_result(FxResult result) {
    switch (result) {
    case FX_OK: return FX_Z63_DEBUG_OK;
    case FX_ARGUMENT: return FX_Z63_DEBUG_ARGUMENT;
    case FX_BUSY: return FX_Z63_DEBUG_BUSY;
    case FX_CAPABILITY: return FX_Z63_DEBUG_DENIED;
    case FX_INTEGRITY: return FX_Z63_DEBUG_INTEGRITY;
    case FX_BOUNDS: return FX_Z63_DEBUG_BOUNDS;
    case FX_STALE: return FX_Z63_DEBUG_STALE;
    case FX_INTERRUPTED: return FX_Z63_DEBUG_NOT_READY;
    case FX_STATE: return FX_Z63_DEBUG_NOT_READY;
    default: return FX_Z63_DEBUG_NOT_READY;
    }
}

static FxResult submit_call(const FxServiceModule *api, uint32_t command,
                            const void *data, uint32_t bytes) {
    return fx_sdk_platform(&client, api, FX_BIND_CALL, binding, command, 0u,
                           data, bytes);
}

static void take_binding_status(const FxServiceReply *reply) {
    if (reply->result == FX_OK && reply->bytes == sizeof(binding_status)) {
        memcpy(&binding_status, reply->data, sizeof(binding_status));
        enabled = binding_status.enable ? 1u : 0u;
        if (!binding_status.attached) binding = 0u;
        ui_dirty = 1u;
    }
}

static void submit_ui(const FxServiceModule *api) {
    FxUiControl control;
    memset(&control, 0, sizeof(control));
    control.abi = FX_PLATFORM_ABI;
    control.bytes = sizeof(control);
    control.id = ui_row;
    control.parent = ui_row == UI_PAGE ? 0u : UI_PAGE;
    control.kind = FX_UI_ACTION;
    control.flags = FX_UI_VISIBLE;
    if (ui_row == UI_PAGE) {
        control.kind = FX_UI_PAGE;
        text_copy(control.label, sizeof(control.label), "Debug bridge");
    } else if (ui_row == UI_STATUS) {
        control.kind = FX_UI_DIALOG;
        control.flags |= FX_UI_ENABLED;
        text_copy(control.label, sizeof(control.label), "USB debug status");
        text_copy(control.text, sizeof(control.text), status_text());
    } else if (ui_row == UI_ENABLE) {
        control.flags |= binding && !enabled ? FX_UI_ENABLED : 0u;
        text_copy(control.label, sizeof(control.label), "Enable USB debug");
    } else if (ui_row == UI_DISABLE) {
        control.flags |= binding && enabled ? FX_UI_ENABLED : 0u;
        text_copy(control.label, sizeof(control.label), "Disable USB debug");
    } else {
        control.kind = FX_UI_DIALOG;
        control.flags |= FX_UI_ENABLED;
        text_copy(control.label, sizeof(control.label), "Debug trigger state");
        text_copy(control.text, sizeof(control.text), "Plan A on-card protocol");
    }
    pending = PENDING_UI;
    (void)fx_sdk_ui(&client, api, &control);
}

static void start_ptp_call(const FxServiceModule *api) {
    pending = PENDING_NEXT;
    (void)submit_call(api, FX_Z63_DEBUG_CONTROL_PTP_NEXT, 0, 0u);
}

static void start_commit(const FxServiceModule *api) {
    FxZ63DebugControlPtpCommit commit;
    memset(&commit, 0, sizeof(commit));
    commit.session = job_session;
    commit.generation = job_generation;
    commit.request_id = job_request_id;
    commit.status = DBG_PTP_OK;
    commit.payload_bytes = response_bytes;
    if (response_bytes) memcpy(commit.payload, response_frame, response_bytes);
    pending = PENDING_COMMIT;
    (void)submit_call(api, FX_Z63_DEBUG_CONTROL_PTP_COMMIT, &commit, sizeof(commit));
}

static void begin_job(const FxServiceModule *api, const FxServiceReply *reply) {
    job_active = 0u;
    job_need_commit = 0u;
    response_bytes = 0u;
    if (reply->bytes < sizeof(FxZ63DebugControlPtpRequest)) {
        next_poll_at = api->time_ms + 5u;
        return;
    }
    FxZ63DebugControlPtpRequest req;
    memcpy(&req, reply->data, sizeof(req));
    const uint32_t rc = (uint32_t)reply->value[0];
    if (rc == DBG_PTP_EMPTY) {
        next_poll_at = api->time_ms + (api->time_ms < hot_until ? 2u : 15u);
        return;
    }
    if (rc != DBG_PTP_OK) {
        next_poll_at = api->time_ms + 20u;
        return;
    }
    job_session = req.session;
    job_generation = req.generation;
    job_request_id = req.request_id;
    job_echoed_id = 0u;
    job_frame_bytes = req.frame_bytes;
    job_opcode = 0u;
    uint32_t echoed_id = 0u;
    uint32_t status = FX_Z63_DEBUG_OK;
    if (job_frame_bytes > DBG_FRAME_MAX) job_frame_bytes = 0u;
    if (job_frame_bytes) memcpy(job_frame, req.frame, job_frame_bytes);
    if (job_frame_bytes < DBG_HEADER) {
        status = FX_Z63_DEBUG_ARGUMENT;
    } else {
        job_opcode = get16(job_frame + 6);
        echoed_id = get32(job_frame + 8);
        job_echoed_id = echoed_id;
        if (get32(job_frame) != UINT32_C(0x47424446) ||
            get16(job_frame + 4) != FX_Z63_DEBUG_PROTOCOL_VERSION ||
            !echoed_id || get32(job_frame + 28) != 0u)
            status = FX_Z63_DEBUG_INTEGRITY;
    }
    job_active = 1u;
    if (status != FX_Z63_DEBUG_OK) {
        response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                       status, 0, 0u);
        job_need_commit = 1u;
        return;
    }
    if (req.reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK) {
        if (job_opcode != FX_Z63_DEBUG_FS_READ_CHUNK &&
            job_opcode != FX_Z63_DEBUG_FS_WRITE_CHUNK &&
            job_opcode != FX_Z63_DEBUG_FS_AUDIT &&
            job_opcode != FX_Z63_DEBUG_DIAG_READ) {
            response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                           FX_Z63_DEBUG_UNSUPPORTED, 0, 0u);
            job_need_commit = 1u;
            return;
        }
        FxZ63DebugControlBulkExec exec;
        memset(&exec, 0, sizeof(exec));
        exec.session = job_session;
        exec.generation = job_generation;
        exec.request_id = job_request_id;
        exec.opcode = job_opcode;
        exec.echoed_id = echoed_id;
        exec.arg0 = get32(job_frame + 12);
        exec.address = get64(job_frame + 16);
        exec.arg1 = get32(job_frame + 24);
        if (job_opcode == FX_Z63_DEBUG_FS_READ_CHUNK) {
            const uint32_t meta = job_frame_bytes - DBG_HEADER;
            if (!meta || meta != exec.arg1 || meta >= DBG_MAX_NAME || meta > sizeof(exec.payload)) {
                response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                               FX_Z63_DEBUG_ARGUMENT, 0, 0u);
                job_need_commit = 1u;
                return;
            }
            exec.bytes = meta;
            memcpy(exec.payload, job_frame + DBG_HEADER, meta);
        }
        pending = PENDING_BULK;
        if (submit_call(api, FX_Z63_DEBUG_CONTROL_BULK_EXEC, &exec, sizeof(exec)) != FX_OK) {
            pending = PENDING_NONE;
            response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                           FX_Z63_DEBUG_BUSY, 0, 0u);
            job_need_commit = 1u;
        }
        return;
    }
    int conflict = 0;
    const FxDbgCacheEntry *hit = cache_lookup(job_frame, job_frame_bytes, &conflict);
    if (hit) {
        response_bytes = hit->response_bytes <= DBG_RESPONSE_MAX ? hit->response_bytes : 0u;
        if (response_bytes) memcpy(response_frame, hit->response, response_bytes);
        job_need_commit = 1u;
        return;
    }
    if (conflict) {
        response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                       FX_Z63_DEBUG_INTEGRITY, 0, 0u);
        job_need_commit = 1u;
        return;
    }
    uint32_t call_status = map_call(job_frame, job_frame_bytes, &active_call);
    if (call_status != FX_Z63_DEBUG_OK) {
        response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                       call_status, 0, 0u);
        cache_store(job_frame, job_frame_bytes, response_frame, response_bytes);
        job_need_commit = 1u;
        return;
    }
    pending = PENDING_CALL;
    if (submit_call(api, active_call.command, &active_call, sizeof(active_call)) != FX_OK) {
        pending = PENDING_NONE;
        response_bytes = make_response(response_frame, job_opcode, echoed_id,
                                       FX_Z63_DEBUG_BUSY, 0, 0u);
        job_need_commit = 1u;
    }
}

static void finish_call(const FxServiceModule *api, const FxServiceReply *reply) {
    uint32_t status = FX_Z63_DEBUG_OK;
    uint32_t data_bytes = 0u;
    const uint8_t *data = 0;
    if (reply->result == FX_STALE) {
        binding = 0u;
        next_open_at = api->time_ms + 500u;
        job_active = 0u;
        job_need_commit = 0u;
        response_bytes = 0u;
        return;
    }
    if (reply->result != FX_OK) {
        status = map_service_result(reply->result);
    } else {
        status = (uint32_t)reply->value[0];
        if (status == FX_Z63_DEBUG_OK) {
            if (reply->bytes > DBG_MAX_DATA || reply->bytes > DBG_RESPONSE_DATA_MAX) {
                status = FX_Z63_DEBUG_INTEGRITY;
            } else {
                data_bytes = reply->bytes;
                data = reply->data;
            }
        }
    }
    /* Echo the request id from the FDBG frame: host-side PTP job ids are
     * transport-level and may be rewritten/randomized independently. */
    response_bytes = make_response(response_frame, job_opcode, job_echoed_id,
                                   status, data, data_bytes);
    cache_store(job_frame, job_frame_bytes, response_frame, response_bytes);
    job_need_commit = 1u;
}

static void finish_commit(const FxServiceModule *api, const FxServiceReply *reply) {
    if (reply->result == FX_STALE) {
        binding = 0u;
        next_open_at = api->time_ms + 500u;
    } else if (reply->result == FX_OK) {
        const uint32_t rc = (uint32_t)reply->value[0];
        if (rc == DBG_PTP_STALE || rc == DBG_PTP_CLOSED) {
            /* Job was cancelled or the session changed; never republish. */
        }
    }
    job_active = 0u;
    job_need_commit = 0u;
    response_bytes = 0u;
    next_poll_at = api->time_ms + 1u;
    /* Stay responsive for a short burst of host requests (list pages, read
     * chunks), then fall back to the normal idle poll cadence. Polling is
     * scheduled through next_poll_at so a burst never spins in one tick. */
    if (binding)
        hot_until = api->time_ms + 2000u;
}

static void finish_bulk(const FxServiceModule *api, const FxServiceReply *reply) {
    if (reply->result == FX_STALE) {
        binding = 0u;
        next_open_at = api->time_ms + 500u;
    } else if (reply->result == FX_CAPABILITY) {
        /* Older Port without BULK_EXEC: answer with UNSUPPORTED. */
        response_bytes = make_response(response_frame, job_opcode, job_echoed_id,
                                       FX_Z63_DEBUG_UNSUPPORTED, 0, 0u);
        job_need_commit = 1u;
        return;
    }
    job_active = 0u;
    job_need_commit = 0u;
    response_bytes = 0u;
    next_poll_at = api->time_ms + 1u;
    if (binding)
        hot_until = api->time_ms + 2000u;
}

static int take_reply(const FxServiceModule *api) {
    FxServiceReply reply;
    const FxResult taken = fx_sdk_take(&client, api, &reply);
    if (taken == FX_BUSY) return 0;
    if (taken != FX_OK) {
        pending = PENDING_NONE;
        return 0;
    }
    const uint32_t was = pending;
    pending = PENDING_NONE;
    switch (was) {
    case PENDING_OPEN:
        if (reply.result == FX_OK && reply.value[0] &&
            reply.value[1] == FX_BIND_DEVICE && reply.value[2] == FX_CALL_DEVICE) {
            binding = reply.value[0];
            FxZ63DebugControlCall call;
            memset(&call, 0, sizeof(call));
            call.command = FX_Z63_DEBUG_CONTROL_STATUS;
            pending = PENDING_STATUS;
            (void)submit_call(api, FX_Z63_DEBUG_CONTROL_STATUS, &call, sizeof(call));
        } else {
            binding = 0u;
            next_open_at = api->time_ms + 1000u;
        }
        break;
    case PENDING_STATUS:
        if (reply.result == FX_OK && reply.value[0] == FX_Z63_DEBUG_OK &&
            reply.bytes == sizeof(bridge_status)) {
            memcpy(&bridge_status, reply.data, sizeof(bridge_status));
            enabled = bridge_status.enabled ? 1u : 0u;
            last_status = FX_Z63_DEBUG_OK;
            if (!ui_unsupported) {
                ui_ready = 1u;
                ui_row = UI_PAGE;
                ui_dirty = 1u;
                next_ui_at = api->time_ms;
            }
        } else if (reply.result == FX_STALE) {
            binding = 0u;
            next_open_at = api->time_ms + 500u;
        } else {
            last_status = reply.result == FX_OK ? (uint32_t)reply.value[0]
                                                : map_service_result(reply.result);
        }
        break;
    case PENDING_NEXT:
        if (reply.result == FX_OK) {
            begin_job(api, &reply);
            if (job_active && job_need_commit)
                start_commit(api);
        } else if (reply.result == FX_STALE) {
            binding = 0u;
            next_open_at = api->time_ms + 500u;
        } else {
            next_poll_at = api->time_ms + 20u;
        }
        break;
    case PENDING_CALL:
        finish_call(api, &reply);
        if (job_active && job_need_commit)
            start_commit(api);
        break;
    case PENDING_COMMIT:
        finish_commit(api, &reply);
        break;
    case PENDING_BULK:
        finish_bulk(api, &reply);
        if (job_active && job_need_commit)
            start_commit(api);
        break;
    case PENDING_ACTION:
        take_binding_status(&reply);
        last_status = reply.result == FX_OK ? (uint32_t)reply.value[0]
                                            : map_service_result(reply.result);
        ui_action = 0u;
        ui_dirty = 1u;
        ui_row = UI_PAGE;
        next_ui_at = api->time_ms;
        break;
    case PENDING_UI:
        if (reply.result == FX_OK) {
            if (ui_row <= UI_INFO) ui_revision[ui_row] = (uint32_t)reply.value[0];
            if (ui_row >= UI_INFO) {
                ui_row = UI_PAGE;
                ui_dirty = 0u;
            } else {
                ++ui_row;
            }
            next_ui_at = api->time_ms + 10u;
        } else if (reply.result == FX_CAPABILITY || reply.result == FX_EMPTY) {
            ui_ready = 0u;
            ui_unsupported = 1u;
            ui_dirty = 0u;
        } else {
            next_ui_at = api->time_ms + 100u;
        }
        break;
    case PENDING_EVENTS:
        if (reply.result == FX_OK && reply.bytes == sizeof(FxUiEvent)) {
            FxUiEvent event;
            memcpy(&event, reply.data, sizeof(event));
            if (event.event == FX_INPUT_ACTIVATE &&
                event.reserved == ui_revision[event.control]) {
                if (event.control == UI_ENABLE && !enabled) ui_action = 1u;
                else if (event.control == UI_DISABLE && enabled) ui_action = 2u;
            }
        }
        next_ui_at = api->time_ms + 30u;
        break;
    default:
        break;
    }
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (api->service_abi != FX_SERVICE_ABI || (api->capabilities & required) != required)
        return 2;

    if (client.pending) return take_reply(api);

    if (!binding) {
        if (api->time_ms < next_open_at) return 0;
        pending = PENDING_OPEN;
        if (fx_sdk_open(&client, api, DBG_BINDING, DBG_VERSION) != FX_OK)
            pending = PENDING_NONE;
        return 0;
    }
    if (job_active && job_need_commit) {
        start_commit(api);
        return 0;
    }
    if (ui_action) {
        FxZ63DebugControlCall call;
        memset(&call, 0, sizeof(call));
        call.command = ui_action == 1u ? FX_Z63_DEBUG_CONTROL_ENABLE
                                       : FX_Z63_DEBUG_CONTROL_DISABLE;
        pending = PENDING_ACTION;
        if (submit_call(api, call.command, &call, sizeof(call)) != FX_OK)
            pending = PENDING_NONE;
        return 0;
    }
    if (api->time_ms >= next_poll_at) {
        start_ptp_call(api);
        return 0;
    }
    if (ui_ready && api->time_ms >= next_ui_at) {
        if (ui_dirty) {
            submit_ui(api);
            return 0;
        }
        pending = PENDING_EVENTS;
        if (fx_sdk_events(&client, api) != FX_OK) pending = PENDING_NONE;
        return 0;
    }
    return 0;
}
