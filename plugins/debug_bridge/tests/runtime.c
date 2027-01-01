#include <assert.h>
#include <string.h>
#undef memset
#undef memcpy
#undef memmove
#include "../src/module.c"

typedef struct {
    char name[64];
    uint8_t data[8192];
    uint32_t size;
    int used, is_dir;
} MockFile;

static MockFile g_files[16];
static int g_fd_file[FX_Z63_DEBUG_FS_HANDLES + 1u];
static int g_fd_pos[FX_Z63_DEBUG_FS_HANDLES + 1u];
static int g_fail_bak_write;
static int g_require_parent_dir;
static int g_mkdir_calls;
static int g_unlink_calls;
static uint8_t g_last_commit[DBG_RESPONSE_MAX];
static uint32_t g_last_commit_bytes;

static int mf_find(const char *name) {
    for (int i = 0; i < 16; ++i)
        if (g_files[i].used && ci_eq_str(g_files[i].name, name)) return i;
    return -1;
}
static int mf_alloc(const char *name, int is_dir) {
    int i = mf_find(name);
    if (i >= 0) return i;
    for (i = 0; i < 16; ++i) {
        if (!g_files[i].used) {
            memset(&g_files[i], 0, sizeof(g_files[i]));
            g_files[i].used = 1; g_files[i].is_dir = is_dir;
            tcopy(g_files[i].name, sizeof(g_files[i].name), name);
            return i;
        }
    }
    return -1;
}
static void mf_reset(void) {
    memset(g_files, 0, sizeof(g_files));
    for (uint32_t i = 0u; i <= FX_Z63_DEBUG_FS_HANDLES; ++i) { g_fd_file[i] = -1; g_fd_pos[i] = 0; }
    g_fail_bak_write = 0; g_require_parent_dir = 0; g_mkdir_calls = 0; g_unlink_calls = 0; g_last_commit_bytes = 0u;
    memset(g_last_commit, 0, sizeof(g_last_commit));
}
static void assert_no_open_fds(void) {
    for (uint32_t i = 1u; i <= FX_Z63_DEBUG_FS_HANDLES; ++i) assert(g_fd_file[i] < 0);
}
static void make_fdbg(uint8_t *out, uint16_t op, uint32_t req_id, uint32_t arg0,
                      uint32_t arg1, const void *pl, uint32_t plen) {
    memset(out, 0, DBG_HEADER);
    put32(out + 0u, 0x47424446u);
    put16(out + 4u, (uint16_t)FX_Z63_DEBUG_PROTOCOL_VERSION);
    put16(out + 6u, op);
    put32(out + 8u, req_id);
    put32(out + 12u, arg0);
    put32(out + 24u, arg1);
    if (plen && pl) memcpy(out + DBG_HEADER, pl, plen);
}
static void mock_exec_io(const FxZ63DebugControlCall *c, FxServiceReply *rep) {
    rep->result = FX_OK; rep->bytes = 0u; rep->value[0] = FX_Z63_DEBUG_OK;
    char rel[FX_Z63_DEBUG_FS_PATH_MAX];
    memset(rel, 0, sizeof(rel));
    if (c->bytes < sizeof(rel)) memcpy(rel, c->payload, c->bytes);
    if (c->command == FX_Z63_DBG_IO_FS_STAT) {
        int i = mf_find(rel);
        put64(rep->data + 0u, (i >= 0 && !g_files[i].is_dir) ? g_files[i].size : 0u);
        put32(rep->data + 8u, (i >= 0 && !g_files[i].is_dir) ? 1u : 0u);
        rep->bytes = 16u;
    } else if (c->command == FX_Z63_DBG_IO_FS_DIR) {
        if (rel[0] == '/') {
            if (!strcmp(rel, "/DENY")) { rep->value[0] = FX_Z63_DEBUG_DENIED; return; }
            assert(c->bytes == c->arg1 && c->bytes == slen(rel));
            assert(!strcmp(rel, "/") || !strcmp(rel, "/DCIM"));
            const FxZ63DebugFsListEntry entry = {.name="DCIM", .flags=1u};
            put32(rep->data, c->arg0 ? UINT32_MAX : 270u);
            put32(rep->data + 4u, c->arg0 ? 0u : 1u);
            if (!c->arg0) memcpy(rep->data + 8, &entry, sizeof(entry));
            else assert(c->arg0 == 270u);
            rep->bytes = c->arg0 ? 8u : 72u;
            return;
        }
        int dir = mf_find(rel);
        if (rel[0] && (dir < 0 || !g_files[dir].is_dir)) { rep->value[0] = FX_Z63_DEBUG_NOT_FOUND; return; }
        uint32_t total = 0u, count = 0u, prefix = slen(rel);
        for (int i = 0; i < 16; ++i) {
            if (!g_files[i].used) continue;
            const char *child = prefix ? (ci_eq(g_files[i].name, rel, prefix) && g_files[i].name[prefix] == '/' ? g_files[i].name + prefix + 1u : 0) : g_files[i].name;
            if (!child || !*child) continue;
            int direct = 1;
            for (const char *q = child; *q; ++q) if (*q == '/') direct = 0;
            if (!direct) continue;
            if (total >= c->arg0 && count < DBG_RAW_DIR_PAGE) {
                FxZ63DebugFsListEntry e; memset(&e, 0, sizeof(e));
                tcopy(e.name, sizeof(e.name), child);
                e.size = g_files[i].is_dir ? 0u : g_files[i].size;
                e.flags = g_files[i].is_dir ? 1u : 0u;
                memcpy(rep->data + 8u + count * 64u, &e, sizeof(e));
                ++count;
            }
            ++total;
        }
        put32(rep->data + 0u, total); put32(rep->data + 4u, count);
        rep->bytes = 8u + count * 64u;
    } else if (c->command == FX_Z63_DBG_IO_FS_MKDIR) {
        ++g_mkdir_calls;
        (void)mf_alloc(rel, 1);
    } else if (c->command == FX_Z63_DBG_IO_FS_OPEN) {
        assert(c->arg0 != FX_Z63_FS_MODE_APPEND);
        if (rel[0] == '/') assert(c->arg0 == FX_Z63_FS_MODE_READ);
        if (c->arg0 == FX_Z63_FS_MODE_CREATE && g_require_parent_dir) {
            const char *slash = 0;
            for (const char *q = rel; *q; ++q) if (*q == '/') slash = q;
            if (slash) {
                char parent[FX_Z63_DEBUG_FS_PATH_MAX];
                uint32_t plen = (uint32_t)(slash - rel);
                memcpy(parent, rel, plen); parent[plen] = '\0';
                int pi = mf_find(parent);
                if (pi < 0 || !g_files[pi].is_dir) { rep->value[0] = FX_Z63_DEBUG_NOT_FOUND; return; }
            }
        }
        int i = c->arg0 == FX_Z63_FS_MODE_CREATE ? mf_alloc(rel, 0) : mf_find(rel);
        if (i < 0 || g_files[i].is_dir) { rep->value[0] = FX_Z63_DEBUG_NOT_FOUND; return; }
        if (c->arg0 == FX_Z63_FS_MODE_CREATE) g_files[i].size = 0u;
        uint32_t h = 0u;
        for (uint32_t s = 1u; s <= FX_Z63_DEBUG_FS_HANDLES; ++s)
            if (g_fd_file[s] < 0) { h = s; break; }
        assert(h != 0u);
        g_fd_file[h] = i;
        g_fd_pos[h] = 0;
        put32(rep->data, h); rep->bytes = 4u;
    } else if (c->command == FX_Z63_DBG_IO_FS_SEEK) {
        uint32_t h = c->arg0;
        assert(h && h <= FX_Z63_DEBUG_FS_HANDLES && g_fd_file[h] >= 0);
        g_fd_pos[h] = (int)(c->arg1 == FX_Z63_SEEK_END ? g_files[g_fd_file[h]].size : c->address);
        put64(rep->data, (uint64_t)g_fd_pos[h]); rep->bytes = 8u;
    } else if (c->command == FX_Z63_DBG_IO_FS_READ) {
        uint32_t h = c->arg0; assert(h >= 1u && h <= FX_Z63_DEBUG_FS_HANDLES && g_fd_file[h] >= 0);
        MockFile *f = &g_files[g_fd_file[h]];
        uint32_t rem = (uint32_t)g_fd_pos[h] < f->size ? f->size - (uint32_t)g_fd_pos[h] : 0u;
        uint32_t n = c->arg1 < rem ? c->arg1 : rem;
        if (n) memcpy(rep->data, f->data + g_fd_pos[h], n);
        g_fd_pos[h] += (int)n; rep->bytes = n;
    } else if (c->command == FX_Z63_DBG_IO_FS_WRITE) {
        uint32_t h = c->arg0; assert(h >= 1u && h <= FX_Z63_DEBUG_FS_HANDLES && g_fd_file[h] >= 0);
        MockFile *f = &g_files[g_fd_file[h]];
        if (g_fail_bak_write && ci_eq(f->name, "BACKUP/", 7u) && slen(f->name) == 19u &&
            ci_eq(f->name + 15u, ".BAK", 4u)) {
            rep->value[0] = FX_Z63_DEBUG_NO_SPACE; return;
        }
        assert((uint32_t)g_fd_pos[h] + c->bytes <= sizeof(f->data));
        if (c->bytes) memcpy(f->data + g_fd_pos[h], c->payload, c->bytes);
        g_fd_pos[h] += (int)c->bytes;
        if ((uint32_t)g_fd_pos[h] > f->size) f->size = (uint32_t)g_fd_pos[h];
    } else if (c->command == FX_Z63_DBG_IO_FS_DIGEST_FD) {
        uint32_t h = c->arg0; assert(h >= 1u && h <= FX_Z63_DEBUG_FS_HANDLES && g_fd_file[h] >= 0);
        MockFile *f = &g_files[g_fd_file[h]];
        put64(rep->data, f->size); put32(rep->data + 8u, 0u);
        memset(rep->data + 16u, 0x5a, 32u); rep->bytes = 48u;
    } else if (c->command == FX_Z63_DBG_IO_FS_CLOSE) {
        uint32_t h = c->arg0; assert(h >= 1u && h <= FX_Z63_DEBUG_FS_HANDLES && g_fd_file[h] >= 0);
        g_fd_file[h] = -1; g_fd_pos[h] = 0;
    } else if (c->command == FX_Z63_DBG_IO_FS_UNLINK) {
        ++g_unlink_calls;
        int i = mf_find(rel);
        if (i < 0) rep->value[0] = FX_Z63_DEBUG_NOT_FOUND;
        else g_files[i].used = 0;
    } else if (c->command == FX_Z63_DBG_IO_FS_RENAME) {
        char src[FX_Z63_DEBUG_FS_PATH_MAX], dst[FX_Z63_DEBUG_FS_PATH_MAX];
        assert(c->arg0 > 0u && c->arg0 < c->bytes && c->arg0 < sizeof(src) &&
               c->bytes - c->arg0 < sizeof(dst));
        memcpy(src, c->payload, c->arg0); src[c->arg0] = '\0';
        memcpy(dst, c->payload + c->arg0, c->bytes - c->arg0); dst[c->bytes - c->arg0] = '\0';
        int si = mf_find(src);
        if (si < 0) { rep->value[0] = FX_Z63_DEBUG_NOT_FOUND; return; }
        int di = mf_find(dst);
        if (di >= 0 && di != si) g_files[di].used = 0;
        tcopy(g_files[si].name, sizeof(g_files[si].name), dst);
    } else {
        assert(0 && "unexpected mock IO cmd");
    }
}
static void drive_job(const uint8_t *frame, uint32_t frame_bytes, uint32_t req_id) {
    FxServiceExchange ex;
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .time_ms = 5000u, .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    memset(&ex, 0, sizeof(ex));
    memset(&client, 0, sizeof(client));
    pending = PENDING_NONE; binding = 1u; m2_ext_done = 1u; ui_ready = 0u;
    job_active = job_need_commit = 0u; g_last_commit_bytes = 0u;
    FxZ63DebugControlPtpRequest pr; memset(&pr, 0, sizeof(pr));
    pr.session = 1u; pr.generation = 1u; pr.request_id = req_id; pr.frame_bytes = frame_bytes;
    memcpy(pr.frame, frame, frame_bytes);
    dispatch_job(&api, &pr);
    for (unsigned step = 0u; step < 128u; ++step) {
        if (job_need_commit && !client.pending) {
            assert(fenestra_module_entry(&api.base) == 0);
        }
        if (!client.pending) break;
        FxServiceReply rep; memset(&rep, 0, sizeof(rep));
        rep.sequence = ex.request.sequence;
        uint32_t cmd = (uint32_t)ex.request.arg[2];
        if (cmd == FX_Z63_DBG_IO_PTP_COMMIT) {
            FxZ63DebugControlPtpCommit cm; memcpy(&cm, ex.request.data, sizeof(cm));
            assert(cm.payload_bytes <= sizeof(g_last_commit));
            memcpy(g_last_commit, cm.payload, cm.payload_bytes);
            g_last_commit_bytes = cm.payload_bytes;
            rep.result = FX_OK; rep.value[0] = DBG_PTP_OK;
        } else if (cmd == FX_Z63_DBG_IO_PTP_NEXT) {
            rep.result = FX_OK; rep.value[0] = DBG_PTP_EMPTY;
        } else {
            FxZ63DebugControlCall c; memcpy(&c, ex.request.data, sizeof(c));
            mock_exec_io(&c, &rep);
        }
        ex.reply = rep;
        assert(fenestra_module_entry(&api.base) == 0);
        if (!job_active && g_last_commit_bytes >= DBG_HEADER && pending == PENDING_NEXT) {
            pending = PENDING_NONE; client.pending = 0u;
        }
        if (!job_active && !client.pending) break;
    }
    assert(!job_active && !client.pending && g_last_commit_bytes >= DBG_HEADER);
}
static void reset_module_state(void) {
    no_service = enabled = ui_action = ui_dirty = m2_ext_dirty = 0u;
    manual_off = facts_valid = 0u;
    memset(logs, 0, sizeof(logs));
    log_head = log_count = log_dropped = log_seq = 0u;
    trig_seq = trig_completed = trig_result = 0u;
    reset_transfer();
}
static void test_session_status_recovery(void) {
    reset_module_state();
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .time_ms = 5000u, .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    FxZ63DebugPortFacts f = {.protocol = FX_Z63_DEBUG_PROTOCOL_VERSION,
        .master_on = 1u, .dev_mode = 0u, .ptp_enabled = 1u,
        .attached = 1u, .preimage_ok = 1u};
    memset(&client, 0, sizeof(client));
    binding = enabled = 1u; facts_valid = 1u; wr_active = 1u;
    pending = PENDING_NEXT; client.pending = 1u; ex.reply.sequence = 1u;
    ex.reply.result = FX_STATE;
    handle_reply(&api);
    assert(binding == 1u && !enabled && !facts_valid && !wr_active);
    pending = PENDING_STATUS_FACTS; client.pending = 2u; ex.reply.sequence = 2u;
    ex.reply.result = FX_OK; ex.reply.value[0] = FX_Z63_DEBUG_OK;
    ex.reply.bytes = sizeof(f); memcpy(ex.reply.data, &f, sizeof(f));
    handle_reply(&api);
    assert(enabled && facts_valid && !f.dev_mode);
    manual_off = 1u; refresh_enabled(); assert(!enabled);
    reset_transfer(); facts_valid = 1u; refresh_enabled(); assert(!enabled);
    manual_off = 0u;
    port_facts.master_on = 0u; refresh_enabled(); assert(!enabled);
    port_facts.master_on = 1u; port_facts.ptp_enabled = 0u; refresh_enabled(); assert(!enabled);
    port_facts.ptp_enabled = 1u; port_facts.attached = 0u; refresh_enabled(); assert(!enabled);
    port_facts.attached = 1u; port_facts.preimage_ok = 0u; refresh_enabled(); assert(!enabled);
    port_facts.preimage_ok = 1u; refresh_enabled(); assert(enabled);
    reset_transfer(); refresh_enabled(); assert(!enabled && !facts_valid);
    binding = enabled = facts_valid = wr_active = job_active = 1u;
    pending = PENDING_IO; client.pending = 3u; ex.reply.sequence = 2u;
    handle_reply(&api);
    assert(client.pending == 3u && enabled && wr_active && job_active);
    ex.reply.sequence = 3u; ex.reply.bytes = FX_SERVICE_BYTES + 1u;
    handle_reply(&api);
    assert(!client.pending && !binding && !enabled && !facts_valid && !wr_active && !job_active);
}
static void test_rejects_incompatible_service(void) {
    reset_module_state();
    binding = 0u; no_service = 0u; enabled = 0u; next_open_at = 0u;
    memset(&client, 0, sizeof(client));
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    assert(fenestra_module_entry(&api.base) == 0);
    assert(ex.request.arg[0] == FX_BIND_OPEN && ex.request.arg[1] == 2);
    ex.reply.sequence = ex.request.sequence;
    ex.reply.result = FX_CAPABILITY;
    assert(fenestra_module_entry(&api.base) == 0);
    unsigned controls = 0;
    for (unsigned i = 0; i < 16; ++i) {
        api.time_ms += 500;
        assert(fenestra_module_entry(&api.base) == 0);
        assert(!binding && !enabled);
        if (ex.request.sequence == ex.reply.sequence) continue;
        assert(ex.request.operation == FX_S_UI);
        ++controls;
        ex.reply.sequence = ex.request.sequence;
        ex.reply.result = FX_OK;
    }
    assert(controls == 2);
    api.event = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0 && ex.reply.sequence + 1 == ex.request.sequence);
    assert(ex.request.operation == FX_S_EVENT && !enabled && !job_active && !wr_active);
    ex.reply.sequence = ex.request.sequence;
    ex.reply.result = FX_OK;
    ex.reply.value[0] = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0 && ex.request.operation == FX_S_EVENT);
    assert(ex.reply.sequence + 1 == ex.request.sequence);
}
static void test_logs_qii_header(void) {
    reset_module_state(); mf_reset();
    log_push(1u, 123u, "hello log");
    uint8_t frame[DBG_HEADER];
    make_fdbg(frame, FX_Z63_DEBUG_LOGS, 1u, 0u, 8u, 0, 0u);
    drive_job(frame, DBG_HEADER, 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + 16u) == 16u + 64u);
    const uint8_t *p = g_last_commit + DBG_HEADER;
    assert(get64(p + 0u) == 1u && get32(p + 8u) == 0u && get32(p + 12u) == 1u);
    assert(get32(p + 16u) == 1u && get32(p + 20u) == 123u);
    make_fdbg(frame, FX_Z63_DEBUG_LOGS, 2u, 1u, 8u, 0, 0u);
    drive_job(frame, DBG_HEADER, 2u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + 16u) == 16u);
    p = g_last_commit + DBG_HEADER;
    assert(get64(p + 0u) == 1u && get32(p + 8u) == 0u && get32(p + 12u) == 0u);
}
static void test_delete_missing_file(void) {
    reset_module_state(); mf_reset();
    uint8_t frame[DBG_HEADER + 16];
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 1u, 0u, 8u, "NONE.TXT", 8u);
    drive_job(frame, DBG_HEADER + 8u, 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + 16u) == 16u);
    const uint8_t *p = g_last_commit + DBG_HEADER;
    assert(get32(p) == 0u && get32(p + 4u) == 0u && get32(p + 8u) == 0u && get32(p + 12u) == 0u);
    assert(g_unlink_calls == 0 && mf_find("BACKUP") < 0);
    assert_no_open_fds();
}
static void test_delete_existing_backs_up_and_audits(void) {
    reset_module_state(); mf_reset();
    (void)mf_alloc("BACKUP", 1);
    int b1 = mf_alloc("BACKUP/00000001.BAK", 0); g_files[b1].size = 4u;
    int ti = mf_alloc("DT_TEST.TXT", 0);
    uint8_t expected[700];
    for (uint32_t i = 0u; i < sizeof(expected); ++i) expected[i] = (uint8_t)((i * 29u + 7u) & 0xffu);
    memcpy(g_files[ti].data, expected, sizeof(expected)); g_files[ti].size = sizeof(expected);
    uint8_t frame[DBG_HEADER + 16];
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 1u, 0u, 11u, "DT_TEST.TXT", 11u);
    drive_job(frame, DBG_HEADER + 11u, 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + 16u) == 16u);
    const uint8_t *p = g_last_commit + DBG_HEADER;
    assert(get32(p) == 1u && get32(p + 4u) == 1u && get32(p + 8u) == 1u && get32(p + 12u) == 0u);
    int b2 = mf_find("BACKUP/00000002.BAK"); assert(b2 >= 0);
    assert(g_files[b2].size == sizeof(expected) && memcmp(g_files[b2].data, expected, sizeof(expected)) == 0);
    int t2 = mf_find("BACKUP/00000002.TXT"); assert(t2 >= 0);
    assert(g_files[t2].size == 11u && memcmp(g_files[t2].data, "DT_TEST.TXT", 11u) == 0);
    assert(mf_find("DT_TEST.TXT") < 0);
    int ai = mf_find("AUDIT.LOG"); assert(ai >= 0);
    char audit[128]; memcpy(audit, g_files[ai].data, g_files[ai].size); audit[g_files[ai].size] = '\0';
    assert(strstr(audit, "op=delete path=DT_TEST.TXT result=0\n") != 0);
    assert_no_open_fds();
}
static void test_delete_backup_failure_keeps_target(void) {
    reset_module_state(); mf_reset();
    (void)mf_alloc("BACKUP", 1);
    int ti = mf_alloc("KEEP.TXT", 0);
    memcpy(g_files[ti].data, "keep-me", 7u); g_files[ti].size = 7u;
    g_fail_bak_write = 1;
    uint8_t frame[DBG_HEADER + 16];
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 1u, 0u, 8u, "KEEP.TXT", 8u);
    drive_job(frame, DBG_HEADER + 8u, 1u);
    assert(get32(g_last_commit + 12u) != FX_Z63_DEBUG_OK);
    assert(mf_find("KEEP.TXT") >= 0 && g_files[mf_find("KEEP.TXT")].size == 7u);
    assert(mf_find("BACKUP/00000001.BAK") < 0 && mf_find("BACKUP/00000001.TXT") < 0);
    assert_no_open_fds();
}
static void test_audit_appends_and_trims_without_truncating(void) {
    reset_module_state(); mf_reset();
    const char *prev = "123 op=write_commit path=OLD.TXT result=0\n";
    int ai = mf_alloc("AUDIT.LOG", 0);
    memcpy(g_files[ai].data, prev, slen(prev));
    g_files[ai].size = slen(prev);
    int ti = mf_alloc("NEW.TXT", 0);
    memcpy(g_files[ti].data, "x", 1u); g_files[ti].size = 1u;
    uint8_t frame[DBG_HEADER + 16];
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 1u, 0u, 7u, "NEW.TXT", 7u);
    drive_job(frame, DBG_HEADER + 7u, 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(mf_find("AUDIT.NEW") < 0);
    ai = mf_find("AUDIT.LOG"); assert(ai >= 0);
    char audit[4200];
    assert(g_files[ai].size < sizeof(audit));
    memcpy(audit, g_files[ai].data, g_files[ai].size); audit[g_files[ai].size] = '\0';
    const char *p1 = strstr(audit, prev);
    const char *p2 = strstr(audit, "op=delete path=NEW.TXT result=0\n");
    assert(p1 == audit && p2 != 0 && p2 > p1);
    assert_no_open_fds();

    reset_module_state(); mf_reset();
    ai = mf_alloc("AUDIT.LOG", 0);
    const uint32_t line_len = 40u;
    for (uint32_t i = 0u; i < 102u; ++i) {
        char line[48];
        line[0] = (char)('0' + (i / 100u) % 10u);
        line[1] = (char)('0' + (i / 10u) % 10u);
        line[2] = (char)('0' + i % 10u);
        memcpy(line + 3u, " op=write_commit path=A.TXT result=0\n", 37u);
        memcpy(g_files[ai].data + i * line_len, line, line_len);
    }
    g_files[ai].size = 102u * line_len; /* 4080 B */
    ti = mf_alloc("TRIM.TXT", 0);
    memcpy(g_files[ti].data, "y", 1u); g_files[ti].size = 1u;
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 2u, 0u, 8u, "TRIM.TXT", 8u);
    drive_job(frame, DBG_HEADER + 8u, 2u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(mf_find("AUDIT.NEW") < 0);
    ai = mf_find("AUDIT.LOG"); assert(ai >= 0);
    assert(g_files[ai].size <= sizeof(audit_buf));
    memcpy(audit, g_files[ai].data, g_files[ai].size); audit[g_files[ai].size] = '\0';
    assert(memcmp(audit, "001 op=write_commit path=A.TXT result=0\n", 40u) == 0);
    const char *tail = "op=delete path=TRIM.TXT result=0\n";
    uint32_t tail_len = slen(tail);
    assert(g_files[ai].size > tail_len &&
           memcmp(audit + g_files[ai].size - tail_len, tail, tail_len) == 0);
    assert_no_open_fds();
}
static void test_facts_default_active_and_write_enabled(void) {
    reset_module_state();
    FxServiceExchange ex = {0};
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .time_ms = 5000u, .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    FxZ63DebugPortFacts f = {
        .protocol = FX_Z63_DEBUG_PROTOCOL_VERSION,
        .master_on = 1u, .dev_mode = 0u, .ptp_enabled = 1u,
        .attached = 1u, .preimage_ok = 1u, .menu_attached = 1u,
        .card_mounted = 1u, .power_ok = 1u
    };
    pending = PENDING_FACTS; client.pending = 1u;
    ex.request.sequence = 1u; ex.reply.sequence = 1u;
    ex.reply.result = FX_OK; ex.reply.value[0] = FX_Z63_DEBUG_OK;
    ex.reply.bytes = (uint32_t)sizeof(f); memcpy(ex.reply.data, &f, sizeof(f));
    handle_reply(&api);
    assert(enabled == 1u);
    uint8_t out[56]; fill_status_reply(out);
    assert(get32(out + 8u) == 1u && get32(out + 12u) == 1u);

    port_facts.ptp_enabled = 0u;
    fill_status_reply(out);
    assert(get32(out + 8u) == 0u);
}
static uint32_t g_last_subop, g_fs_calls, g_commit_calls, g_drop_calls;
static void note_req(const FxServiceExchange *ex, int active) {
    if (!active || ex->request.operation != FX_S_PLATFORM) return;
    g_last_subop = (uint32_t)ex->request.arg[2];
    if ((g_last_subop >= FX_Z63_DBG_IO_FS_STAT && g_last_subop <= FX_Z63_DBG_IO_FS_DIGEST_FD) ||
        g_last_subop == FX_Z63_DBG_IO_BULK_READ_FD_COMMIT ||
        g_last_subop == FX_Z63_DBG_IO_BULK_WRITE_FD)
        ++g_fs_calls;
    if (g_last_subop == FX_Z63_DBG_IO_PTP_COMMIT) ++g_commit_calls;
    if (g_last_subop == FX_Z63_DBG_IO_PTP_DROP) ++g_drop_calls;
}
static void scr_req(FxServiceModule *api, FxServiceExchange *ex, uint32_t op, uint32_t req_id,
                    uint32_t arg0, uint32_t arg1, uint64_t addr, uint32_t plen, uint32_t reserved) {
    FxZ63DebugControlPtpRequest pr; memset(&pr, 0, sizeof(pr));
    pr.session = 1u; pr.generation = 1u; pr.request_id = req_id; pr.reserved = reserved;
    pr.frame_bytes = DBG_HEADER + plen;
    make_fdbg(pr.frame, (uint16_t)op, req_id, arg0, arg1, plen ? "x" : 0, plen);
    put64(pr.frame + 16u, addr);
    dispatch_job(api, &pr);
    note_req(ex, client.pending != 0u);
}
static void scr_rep(FxServiceModule *api, FxServiceExchange *ex, FxResult res,
                    uint32_t v0, uint32_t v1, uint32_t bytes) {
    assert(client.pending != 0u);
    ex->reply.sequence = client.pending;
    ex->reply.result = res;
    ex->reply.value[0] = v0;
    ex->reply.value[1] = v1;
    ex->reply.bytes = bytes;
    handle_reply(api);
    note_req(ex, client.pending != 0u);
}
static void scr_drain(FxServiceModule *api, FxServiceExchange *ex) {
    if (!client.pending && job_active && job_need_commit) { send_commit(api); note_req(ex, client.pending != 0u); }
    for (uint32_t i = 0u; client.pending && i < 16u; ++i) {
        uint32_t next = (g_last_subop == FX_Z63_DBG_IO_PTP_NEXT);
        scr_rep(api, ex, FX_OK, next ? DBG_PTP_EMPTY : DBG_PTP_OK, 0u,
                next ? (uint32_t)sizeof(FxZ63DebugControlPtpRequest) : 0u);
    }
    assert(!client.pending);
}
static void test_screenshot_and_ui_state(void) {
    assert(FX_Z63_DEBUG_SCREENSHOT == 38u);
    assert(FX_Z63_DBG_IO_SCREEN_CAPTURE == 64u);
    assert(FX_Z63_DBG_IO_SCREEN_READ_COMMIT == 65u);
    reset_module_state();
    FxServiceExchange ex; memset(&ex, 0, sizeof(ex));
    memset(&client, 0, sizeof(client));
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .time_ms = 5000u, .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    pending = PENDING_NONE; binding = 1u; m2_ext_done = 1u; ui_ready = 1u; enabled = 1u;
    g_fs_calls = g_commit_calls = g_drop_calls = g_last_subop = 0u;
    uint32_t id = 100u;

    /* Argument validation and FLAG_BULK / non-zero reserved rejection. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 0u, 1u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 1u, 0u, 0u, 0u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 1u, 0u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 32769u, 0x11223344u, 0u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 4u, UINT64_C(0x100000001), 0u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 4096u, 0u, 0u, 0u);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 0u, 0u, FX_Z63_DEBUG_CONTROL_FLAG_BULK);
    assert(!client.pending && get32(response_frame + 12u) == FX_Z63_DEBUG_ARGUMENT);
    job_active = job_need_commit = 0u;

    /* Capture envelope and <6I> pass-through. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 0u, 0u, 0u);
    assert(pending == PENDING_IO && g_last_subop == FX_Z63_DBG_IO_SCREEN_CAPTURE);
    FxZ63DebugControlCall cc; memcpy(&cc, ex.request.data, sizeof(cc));
    assert(cc.command == 64u && !cc.arg0 && !cc.arg1 && !cc.address && !cc.bytes);
    const uint32_t six[6] = {0x7abc1234u, 1024u, 682u, 2095104u, 0x7003u, 5u};
    memcpy(ex.reply.data, six, sizeof(six));
    g_commit_calls = 0u;
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 24u);
    assert(g_commit_calls == 1u && response_bytes == DBG_HEADER + 24u);
    assert(get32(response_frame + 12u) == FX_Z63_DEBUG_OK);
    assert(memcmp(response_frame + DBG_HEADER, six, 24u) == 0);
    scr_drain(&api, &ex);

    /* Unexpected capture length and Port error propagation. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 0u, 0u, 0u);
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 20u);
    assert(get32(response_frame + 12u) == FX_Z63_DEBUG_INTEGRITY && get32(response_frame + 16u) == 0u);
    scr_drain(&api, &ex);
    const uint32_t errs[] = {FX_Z63_DEBUG_UNSUPPORTED, FX_Z63_DEBUG_DENIED,
                             FX_Z63_DEBUG_INTEGRITY, FX_Z63_DEBUG_NOT_READY};
    for (uint32_t i = 0u; i < 4u; ++i) {
        scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 0u, 0u, 0u, 0u);
        scr_rep(&api, &ex, FX_OK, errs[i], 0u, 0u);
        assert(get32(response_frame + 12u) == errs[i]);
        scr_drain(&api, &ex);
    }

    /* Chunk read success: Port already committed; WLM must NOT commit twice. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 1024u, 4096u, 0x11223344u, 0u, 0u);
    assert(pending == PENDING_SCREEN_READ && g_last_subop == FX_Z63_DBG_IO_SCREEN_READ_COMMIT);
    FxZ63DebugBulkFd bf; memcpy(&bf, ex.request.data, sizeof(bf));
    assert(bf.handle == 0x11223344u && bf.offset == 1024u && bf.length == 4096u);
    assert(bf.opcode == 65u && bf.status == FX_Z63_DEBUG_SCREENSHOT && bf.flags == 0u);
    g_commit_calls = 0u;
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, DBG_PTP_OK, 0u);
    assert(g_commit_calls == 0u && !job_active && !job_need_commit);
    assert(g_last_subop == FX_Z63_DBG_IO_PTP_NEXT);
    scr_drain(&api, &ex);

    /* Pre-commit Port rejection sends normal WLM error commit. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 32768u, 0x11223344u, 0u, 0u);
    g_commit_calls = 0u;
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_STALE, DBG_PTP_OK, 0u);
    assert(g_commit_calls == 1u && get32(response_frame + 12u) == FX_Z63_DEBUG_STALE);
    scr_drain(&api, &ex);

    /* PTP commit failure issues PTP_DROP and never commits again. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 1024u, 0x11223344u, 0u, 0u);
    g_commit_calls = g_drop_calls = 0u;
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 3u, 0u);
    assert(g_commit_calls == 0u && g_drop_calls == 1u && pending == PENDING_SCREEN_DROP);
    scr_drain(&api, &ex);

    /* Service-level failure sends mapped WLM error without drop. */
    scr_req(&api, &ex, FX_Z63_DEBUG_SCREENSHOT, ++id, 0u, 1024u, 0x11223344u, 0u, 0u);
    g_commit_calls = g_drop_calls = 0u;
    scr_rep(&api, &ex, FX_CAPABILITY, 0u, 0u, 0u);
    assert(g_commit_calls == 1u && g_drop_calls == 0u);
    assert(get32(response_frame + 12u) == FX_Z63_DEBUG_UNSUPPORTED);
    scr_drain(&api, &ex);

    /* UI_STATE preserves full 40 bytes and stays compatible with legacy 32 bytes. */
    uint8_t ui40[40];
    for (uint32_t i = 0u; i < 40u; ++i) ui40[i] = (uint8_t)(i + 1u);
    put32(ui40 + 28u, 0x89abcdefu);
    put64(ui40 + 32u, UINT64_C(0x000000a012345678));
    scr_req(&api, &ex, FX_Z63_DEBUG_UI_STATE, ++id, 0u, 0u, 0u, 0u, 0u);
    memcpy(ex.reply.data, ui40, sizeof(ui40));
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 40u);
    assert(response_bytes == DBG_HEADER + 40u && memcmp(response_frame + DBG_HEADER, ui40, 40u) == 0);
    scr_drain(&api, &ex);

    uint8_t ui32[32]; memset(ui32, 0, sizeof(ui32));
    put32(ui32 + 0u, 0x7000u); put32(ui32 + 24u, 1u);
    scr_req(&api, &ex, FX_Z63_DEBUG_UI_STATE, ++id, 0u, 0u, 0u, 0u, 0u);
    memcpy(ex.reply.data, ui32, sizeof(ui32));
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 32u);
    assert(response_bytes == DBG_HEADER + 32u && memcmp(response_frame + DBG_HEADER, ui32, 32u) == 0);
    scr_drain(&api, &ex);

    assert(g_fs_calls == 0u);
}
static void test_fs_list_subdir_and_dir_stat(void) {
    reset_module_state(); mf_reset();
    (void)mf_alloc("PLUGINS", 1);
    (void)mf_alloc("PLUGINS/CFG", 1);
    (void)mf_alloc("PLUGINS/A", 1);
    (void)mf_alloc("PLUGINS/A/B.WLM", 0);
    (void)mf_alloc("PLUGINS/A.WLM", 0);
    uint8_t frame[DBG_HEADER + FX_Z63_DEBUG_FS_PATH_MAX];

    /* Root stat of missing path returns exists=0; directory stat returns exists=1, flags=1. */
    make_fdbg(frame, FX_Z63_DEBUG_FS_STAT, 1u, 0u, 7u, "PLUGINS", 7u);
    drive_job(frame, DBG_HEADER + 7u, 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    uint8_t *st = g_last_commit + DBG_HEADER;
    assert(get64(st) == 0u && get32(st + 8u) == 1u && get32(st + 12u) == 1u);

    make_fdbg(frame, FX_Z63_DEBUG_FS_STAT, 2u, 0u, 11u, "PLUGINS/CFG", 11u);
    drive_job(frame, DBG_HEADER + 11u, 2u);
    st = g_last_commit + DBG_HEADER;
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK && get32(st + 8u) == 1u && get32(st + 12u) == 1u);

    make_fdbg(frame, FX_Z63_DEBUG_FS_STAT, 3u, 0u, 12u, "PLUGINS/NOPE", 12u);
    drive_job(frame, DBG_HEADER + 12u, 3u);
    st = g_last_commit + DBG_HEADER;
    assert(get32(st + 8u) == 0u);

    /* Subdirectory FS_LIST with 15-char path (previously rejected at >12) and nested child list. */
    const char *sub = "PLUGINS/A";
    make_fdbg(frame, FX_Z63_DEBUG_FS_LIST, 4u, 0u, (uint32_t)slen(sub), sub, (uint32_t)slen(sub));
    drive_job(frame, DBG_HEADER + slen(sub), 4u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + DBG_HEADER) == 1u && get32(g_last_commit + DBG_HEADER + 4u) == 1u);

    /* Parent list returns direct children with relative paths and directory flags. */
    make_fdbg(frame, FX_Z63_DEBUG_FS_LIST, 7u, 0u, (uint32_t)slen("PLUGINS"), "PLUGINS", (uint32_t)slen("PLUGINS"));
    drive_job(frame, DBG_HEADER + (uint32_t)slen("PLUGINS"), 7u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(get32(g_last_commit + DBG_HEADER) == 3u && get32(g_last_commit + DBG_HEADER + 4u) == 3u);
    uint32_t dir_count = 0u;
    for (uint32_t i = 0u; i < 3u; ++i)
        dir_count += get32(g_last_commit + DBG_HEADER + 8u + i * 64u + 56u) & 1u;
    assert(dir_count == 2u);

    /* Traversal subdirectory is denied without overflowing buffers. */
    make_fdbg(frame, FX_Z63_DEBUG_FS_LIST, 5u, 0u, 10u, "../PLUGINS", 10u);
    drive_job(frame, DBG_HEADER + 10u, 5u);
    assert(get32(g_last_commit + 12u) != FX_Z63_DEBUG_OK);
    assert_no_open_fds();
}
static void test_write_creates_missing_parent_dirs(void) {
    reset_module_state(); mf_reset();
    g_require_parent_dir = 1;
    static const char path[] = "MODELS/SUB/A.BIN";
    static const uint8_t body[] = {0x11, 0x22, 0x33, 0x44, 0x55};
    FxZ63DebugFsBegin bg; memset(&bg, 0, sizeof(bg));
    bg.total_bytes = sizeof(body);
    bg.crc32 = ~crc32_upd(0xffffffffu, body, sizeof(body));
    bg.check_mode = FX_Z63_DEBUG_FS_CHECK_CRC32;
    bg.name_len = (uint32_t)(sizeof(path) - 1u);
    memcpy(bg.name, path, bg.name_len);
    uint8_t frame[DBG_HEADER + sizeof(bg)];
    make_fdbg(frame, FX_Z63_DEBUG_FS_WRITE_BEGIN, 1u, 0u, (uint32_t)sizeof(bg), &bg, (uint32_t)sizeof(bg));
    drive_job(frame, DBG_HEADER + (uint32_t)sizeof(bg), 1u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    assert(g_mkdir_calls == 2 && mf_find("MODELS") >= 0 && g_files[mf_find("MODELS")].is_dir);
    assert(mf_find("MODELS/SUB") >= 0 && g_files[mf_find("MODELS/SUB")].is_dir);
    make_fdbg(frame, FX_Z63_DEBUG_FS_WRITE_CHUNK, 2u, 0u, (uint32_t)sizeof(body), body, (uint32_t)sizeof(body));
    drive_job(frame, DBG_HEADER + (uint32_t)sizeof(body), 2u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    make_fdbg(frame, FX_Z63_DEBUG_FS_WRITE_COMMIT, 3u, 0u, 0u, 0, 0u);
    drive_job(frame, DBG_HEADER, 3u);
    assert(get32(g_last_commit + 12u) == FX_Z63_DEBUG_OK);
    int fi = mf_find(path);
    assert(fi >= 0 && !g_files[fi].is_dir && g_files[fi].size == sizeof(body));
    assert(memcmp(g_files[fi].data, body, sizeof(body)) == 0);
    g_require_parent_dir = 0;
    assert_no_open_fds();
}
static void test_media_read_only(void) {
    reset_module_state(); mf_reset(); memset(&port_facts, 0, sizeof(port_facts));
    uint8_t frame[DBG_HEADER + sizeof(FxZ63DebugFsBegin)];
    uint8_t *body = g_last_commit + DBG_HEADER;
    make_fdbg(frame, FX_Z63_DEBUG_MEDIA_LIST, 1u, 0u, 0u, 0, 0u);
    drive_job(frame, DBG_HEADER, 1u);
    assert(get16(g_last_commit+6) == 39u && get32(g_last_commit+12) == 0u);
    assert(get32(body) == 270u && get32(body+4) == 1u && !strcmp((char *)body+8, "DCIM"));
    make_fdbg(frame, FX_Z63_DEBUG_MEDIA_LIST, 2u, 270u, 4u, "DCIM", 4u);
    drive_job(frame, DBG_HEADER + 4u, 2u);
    assert(get32(body) == UINT32_MAX && get32(body+4) == 0u);
    const char *path = "/DCIM/153_JXCZ/DSC_3847.GRAW";
    uint32_t n = slen(path) - 1u;
    for (unsigned i = 0; i < 2; ++i) {
        int file = mf_alloc(path+i, 0);
        memcpy(g_files[file].data, i ? "legacy" : "motion", 6u);
        g_files[file].size = 6u;
    }
    for (unsigned i = 0; i < 3; ++i) {
        uint16_t op = i == 1u ? FX_Z63_DEBUG_FS_READ_CHUNK : FX_Z63_DEBUG_MEDIA_READ_CHUNK;
        make_fdbg(frame, op, 3u+i, 4u, n, path+1, n);
        put64(frame+16, 2u);
        drive_job(frame, DBG_HEADER+n, 3u+i);
        assert(get16(g_last_commit+6) == op && get32(g_last_commit+12) == 0u);
        assert(get32(body) == 2u && get32(body+4) == 4u && get32(body+8) == 6u);
        assert(get32(body+12) == ~crc32_upd(UINT32_MAX, body+16, 4u));
        assert(!memcmp(body+16, i == 1u ? "gacy" : "tion", 4u));
    }
    make_fdbg(frame, FX_Z63_DEBUG_FS_DELETE, 6u, 0u, n+1, path, n+1);
    drive_job(frame, DBG_HEADER+n+1, 6u);
    assert(get32(g_last_commit+12) == FX_Z63_DEBUG_DENIED && !g_unlink_calls);
    assert_no_open_fds();
    FxZ63DebugFsBegin bg = {.name="/DCIM/X", .name_len=7u};
    make_fdbg(frame, FX_Z63_DEBUG_FS_WRITE_BEGIN, 7u, 0u, sizeof(bg), &bg, sizeof(bg));
    drive_job(frame, DBG_HEADER+sizeof(bg), 7u);
    assert(get32(g_last_commit+12) == FX_Z63_DEBUG_DENIED && !g_mkdir_calls);
    const char *bad[] = {"/DCIM","A:/DCIM","DCIM/..","DCIM//X","DCIM/./Y","DCIM\\X",
                         "A/B/C/D/E/F/G/H/I","01234567890123456789/123456789012345678901234567"};
    unsigned id = 8u;
    for (unsigned i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
        for (uint16_t op = 39u; op <= 40u; ++op) {
            uint32_t size = slen(bad[i]);
            make_fdbg(frame, op, ++id, 1u, size, bad[i], size);
            drive_job(frame, DBG_HEADER+size, id);
            assert(get32(g_last_commit+12) == FX_Z63_DEBUG_DENIED);
        }
    }
    make_fdbg(frame, FX_Z63_DEBUG_MEDIA_LIST, ++id, 0u, 4u, "DENY", 4u);
    drive_job(frame, DBG_HEADER+4u, id);
    assert(get32(g_last_commit+12) == FX_Z63_DEBUG_DENIED);
    const char last[] = "01234567890123456789/12345678901234567890123456";
    assert(slen(last) == 47u);
    /* A legacy file alone must never satisfy a card-root request. */
    assert(mf_alloc(last, 0) >= 0);
    make_fdbg(frame, FX_Z63_DEBUG_MEDIA_READ_CHUNK, ++id, 1u, 47u, last, 47u);
    drive_job(frame, DBG_HEADER+47u, id);
    assert(get32(g_last_commit+12) == FX_Z63_DEBUG_NOT_FOUND);
    assert_no_open_fds();
}

static void test_media_bulk(void) {
    reset_module_state(); mf_reset();
    FxServiceExchange ex = {0};
    memset(&client, 0, sizeof(client));
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
        .service_abi = FX_SERVICE_ABI, .exchange = &ex, .event = FX_EVENT_TICK,
        .time_ms = 5000u, .capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING};
    pending = PENDING_NONE; binding = 1u;
    port_facts.bulk_payload_cap = 65536u;
    scr_req(&api, &ex, FX_Z63_DEBUG_MEDIA_READ_CHUNK, 100u, 32768u, 1u, 100u, 1u, 0u);
    FxZ63DebugControlCall c;
    memcpy(&c, ex.request.data, sizeof(c));
    assert(c.command == FX_Z63_DBG_IO_FS_OPEN && c.arg0 == FX_Z63_FS_MODE_READ);
    assert(c.bytes == 2u && !memcmp(c.payload, "/x", 2));
    put32(ex.reply.data, 1u);
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 4u);
    put64(ex.reply.data, 65000u);
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, 0u, 8u);
    FxZ63DebugBulkFd b;
    memcpy(&b, ex.request.data, sizeof(b));
    assert(b.opcode == FX_Z63_DBG_IO_BULK_READ_FD_COMMIT && b.status == 40u);
    assert(b.offset == 100u && b.total_hint == 65000u && b.length == 32768u && b.flags == 1u);
    scr_rep(&api, &ex, FX_OK, FX_Z63_DEBUG_OK, DBG_PTP_OK, 0u);
    scr_drain(&api, &ex);
    rd_cache_size = UINT64_C(1) << 32;
    scr_req(&api, &ex, FX_Z63_DEBUG_MEDIA_READ_CHUNK, 101u, 32768u, 1u, 0u, 1u, 0u);
    assert(job_need_commit && get32(response_frame+12u) == FX_Z63_DEBUG_BOUNDS);
    scr_drain(&api, &ex);
    reset_module_state();
}
int main(void) {
    test_media_read_only();
    test_media_bulk();
    test_rejects_incompatible_service();
    test_logs_qii_header();
    test_delete_missing_file();
    test_delete_existing_backs_up_and_audits();
    test_delete_backup_failure_keeps_target();
    test_audit_appends_and_trims_without_truncating();
    test_facts_default_active_and_write_enabled();
    test_session_status_recovery();
    test_screenshot_and_ui_state();
    test_fs_list_subdir_and_dir_stat();
    test_write_creates_missing_parent_dirs();
    return 0;
}
