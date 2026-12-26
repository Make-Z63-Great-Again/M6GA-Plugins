/* Exercise the actual WLM state machine with an in-memory SDK exchange. */
#include <assert.h>
#include "../src/module.c"

static FxServiceExchange bus;
static FxServiceModule api;
static FxZ63DebugControlPtpRequest req;

static void request(uint32_t op, uint32_t arg0, uint32_t arg1, uint32_t bytes) {
    ++req.request_id;
    req.frame_bytes = DBG_HEADER + bytes;
    req.reserved = req.frame_bytes > DBG_FRAME_MAX ? FX_Z63_DEBUG_CONTROL_FLAG_BULK : 0u;
    put16(req.frame + 6, (uint16_t)op);
    put32(req.frame + 8, req.request_id);
    put32(req.frame + 12, arg0);
    put32(req.frame + 24, arg1);
    dispatch_job(&api, &req);
}

static void reply(uint32_t status, uint32_t bytes) {
    assert(client.pending);
    bus.reply.sequence = client.pending;
    bus.reply.value[0] = status;
    bus.reply.bytes = bytes;
    handle_reply(&api);
}

int main(void) {
    api.base.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &bus;
    binding = 1u;
    req.session = 1u;
    memcpy(req.frame, "FDBG", 4u);
    put16(req.frame + 4, 2u);
    request(FX_Z63_DEBUG_CONFIG_SET, 1u, 42u, 0u);
    assert(get32(response_frame + 12) == FX_Z63_DEBUG_DENIED && !cfg_slots[1]);
    enabled = 1u;
    request(FX_Z63_DEBUG_CONFIG_SET, 1u, 42u, 0u);
    assert(response_bytes == 48u && get32(response_frame + 36) == 42u && get32(response_frame + 40) == 3u);
    log_push(1u, 10u, "one"); log_push(1u, 20u, "two");
    request(FX_Z63_DEBUG_LOGS, 1u, 8u, 0u);
    assert(response_bytes == 112u && get64(response_frame + 32) == 2u && get32(response_frame + 44) == 1u);
    request(FX_Z63_DEBUG_PROBE_WRITE, UINT32_MAX, 1u, 1u);
    assert(get32(response_frame + 12) == FX_Z63_DEBUG_ARGUMENT);
    request(FX_Z63_DEBUG_TRIGGER, FX_Z63_DEBUG_TRIGGER_SELFTEST, 0u, 0u);
    assert(trig_completed == 1u && trig_result == FX_Z63_DEBUG_INTEGRITY);
    preimage_ok = 1u;
    request(FX_Z63_DEBUG_TRIGGER, FX_Z63_DEBUG_TRIGGER_SELFTEST, 0u, 0u);
    assert(trig_completed == 2u && trig_result == FX_Z63_DEBUG_OK);
    request(FX_Z63_DEBUG_TRIGGER, FX_Z63_DEBUG_TRIGGER_UI_REFRESH, 0u, 0u);
    assert(get32(response_frame + 12) == FX_Z63_DEBUG_UNSUPPORTED);
    request(FX_Z63_DEBUG_DIAG_DUMP, 1u, 0u, 0u);
    assert(!client.pending && get32(response_frame + 12) == FX_Z63_DEBUG_ARGUMENT);
    memcpy(req.frame + DBG_HEADER, "../TX", 5u);
    request(FX_Z63_DEBUG_FS_DELETE, 0u, 5u, 5u);
    assert(!client.pending && get32(response_frame + 12) == FX_Z63_DEBUG_DENIED);
    wr_active = 1u; wr_session = 7u; wr_total = 32768u; wr_handle = 1u;
    port_facts.bulk_payload_cap = 32832u; port_facts.negotiated_chunk = 32768u;
    request(FX_Z63_DEBUG_FS_WRITE_CHUNK, 6u, 32768u, 32768u);
    assert(get32(response_frame + 12) == FX_Z63_DEBUG_STALE);
    put64(req.frame + 16, 1u);
    request(FX_Z63_DEBUG_FS_WRITE_CHUNK, 7u, 32768u, 32768u);
    assert(get32(response_frame + 12) == FX_Z63_DEBUG_BOUNDS);
    put64(req.frame + 16, 0u);
    request(FX_Z63_DEBUG_FS_WRITE_CHUNK, 7u, 32768u, 32768u);
    assert(pending == PENDING_BULK_WRITE && op_bulk_len == 32768u);
    reply(FX_Z63_DEBUG_OK, 0u);
    assert(wr_received == 32768u && pending == PENDING_COMMIT);
    reply(FX_Z63_DEBUG_OK, 0u);
    reply(DBG_PTP_EMPTY, sizeof(req));
    ++req.session;
    request(FX_Z63_DEBUG_FS_WRITE_COMMIT, 7u, 0u, 0u);
    assert(!wr_active && pending == PENDING_SESSION_CLOSE);
    reply(FX_Z63_DEBUG_OK, 0u);
    assert(pending == PENDING_COMMIT && get32(response_frame + 12) == FX_Z63_DEBUG_STALE);
    reply(FX_Z63_DEBUG_OK, 0u);
    reply(DBG_PTP_EMPTY, sizeof(req));
    request(FX_Z63_DEBUG_FLAG_CLEAR, FX_Z63_DEBUG_FLAG_CLEAR_BACKUP, 0u, 0u);
    put32(bus.reply.data + 8, 1u); reply(FX_Z63_DEBUG_OK, 16u);
    put32(bus.reply.data + 8, 0u); reply(FX_Z63_DEBUG_OK, 16u);
    assert(op_io_cmd == FX_Z63_DBG_IO_FS_RENAME);
    reply(FX_Z63_DEBUG_NOT_READY, 0u);
    assert(pending == PENDING_COMMIT && get32(response_frame + 12) == FX_Z63_DEBUG_NOT_READY);
    reply(FX_Z63_DEBUG_OK, 0u);
    reply(DBG_PTP_EMPTY, sizeof(req));
    ui_ready = 1u; api.time_ms = 8u;
    assert(!fenestra_module_entry(&api.base) && pending == PENDING_EVENTS);
    return 0;
}
