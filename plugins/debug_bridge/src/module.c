/* debug_bridge — EL0 FDBG v2 business plugin (Plan A thin-Port architecture).
 *
 * The Port provides ONLY thin privileged interfaces (camera.debug.control v2 /
 * ABI 2): PTP op-10 async mailbox, bulk DMA FD bridge, EL1 read-only regs &
 * DDR read, preimage-verified remote key/UI nav, gate policy enforcement, and
 * sandboxed raw card syscalls jailed to <drive>:\FENESTRA\.
 *
 * This EL0 WLM owns ALL business logic:
 * - FDBG v2 / FDBR frame codec & request-id idempotency cache
 * - Log ring buffer (16 slots), trigger queue, volatile config[8], probe[256]
 * - Path policy (rejects .., BACKUP/, AUDIT.LOG writes, reserved names)
 * - card_fs operations: STAT (CRC32 + SHA-256), READ_CHUNK, WRITE_BEGIN/CHUNK/
 *   COMMIT/ABORT (8.3 temp file + hash check + rename),
 *   LIST, BACKUPS, AUDIT, DIAG_READ, FLAG_CLEAR
 * - 32 KiB bulk fast path (CAPS + zero-copy FD bridge)
 * - Menu UI status & Enable/Disable toggle (default OFF after every boot). */
#include "fenestra_sdk.h"
#include "fenestra_memory.h"
#include "fenestra_debug_control.h"
#include "dbg_sha256.h"

#define DBG_BINDING FX_Z63_DEBUG_CONTROL_BINDING
#define DBG_VERSION FX_Z63_DEBUG_CONTROL_VERSION
#define DBG_HEADER FX_Z63_DEBUG_HEADER
#define DBG_FRAME_MAX FX_Z63_DEBUG_CONTROL_FRAME_MAX
#define DBG_RESPONSE_MAX FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX
#define DBG_RESPONSE_DATA_MAX (DBG_RESPONSE_MAX - DBG_HEADER)
#define DBG_MAX_DATA FX_Z63_DEBUG_MAX_DATA
#define DBG_MAX_NAME FX_Z63_DEBUG_FS_MAX_NAME
#define DBG_FS_BEGIN_BYTES 104u
#define DBG_PROBE_WRITE_MAX 64u
#define DBG_RAW_DIR_PAGE FX_Z63_DEBUG_RAW_DIR_PAGE
#define DBG_BK_MAX 128u
#define CACHE_SLOTS 2u

enum {
    DBG_PTP_OK = 0, DBG_PTP_ARGUMENT = 1, DBG_PTP_CLOSED = 2, DBG_PTP_STALE = 3,
    DBG_PTP_BUSY = 4, DBG_PTP_UNSUPPORTED = 5, DBG_PTP_INTEGRITY = 6, DBG_PTP_EMPTY = 7,
};

enum {
    PENDING_NONE = 0u, PENDING_OPEN, PENDING_FACTS, PENDING_NEXT, PENDING_IO,
    PENDING_COMMIT, PENDING_BULK_OPEN, PENDING_BULK_SEEK, PENDING_BULK_COMMIT,
    PENDING_BULK_CLOSE, PENDING_BULK_WRITE, PENDING_CACHE_CLOSE_REPLAY,
    PENDING_CACHE_CLOSE_IDLE, PENDING_LIST, PENDING_BK_DIR, PENDING_BK_OPEN,
    PENDING_BK_READ, PENDING_BK_CLOSE, PENDING_STAT_OPEN, PENDING_STAT_DIGEST,
    PENDING_STAT_CLOSE, PENDING_READ_OPEN, PENDING_READ_SEEK, PENDING_READ_DATA,
    PENDING_READ_CLOSE, PENDING_WB_OPEN, PENDING_WC_WRITE, PENDING_WC_DIGEST,
    PENDING_WC_CLOSE_TMP, PENDING_INSTALL, PENDING_BACKUP_MKDIR,
    PENDING_SIDE_OPEN, PENDING_SIDE_WRITE, PENDING_SIDE_VERIFY, PENDING_SIDE_CLOSE,
    PENDING_DIAG_FACTS, PENDING_DIAG_OPEN, PENDING_DIAG_WRITE, PENDING_WC_AUDIT_OPEN,
    PENDING_WC_AUDIT_WRITE, PENDING_WC_AUDIT_CLOSE, PENDING_WA_CLOSE,
    PENDING_WA_UNLINK, PENDING_SESSION_CLOSE, PENDING_FC_STAT, PENDING_FC_BACKUP_STAT,
    PENDING_FC_DONE, PENDING_UI, PENDING_EVENTS, PENDING_STATUS_FACTS,
};

enum { UI_PAGE = 1u, UI_STATUS, UI_ENABLE, UI_DISABLE, UI_INFO };

typedef struct {
    uint32_t valid, request_id, request_bytes, response_bytes;
    uint8_t request[DBG_FRAME_MAX];
    uint8_t response[DBG_RESPONSE_MAX];
} FxDbgCacheEntry;

typedef struct { uint32_t seq; uint64_t size; } FxDbgBkItem;

typedef struct {
    uint32_t sequence, time_ms, level, bytes;
    char text[FX_Z63_DEBUG_LOG_BYTES];
} LocalLog;

/* Module state (EL0 BSS, zero Port cost). */
static FxSdkClient client;
static uint64_t binding;
static uint32_t pending;
static uint64_t next_open_at, next_poll_at, next_ui_at, hot_until;
static uint32_t enabled, preimage_ok, menu_ready;
static uint32_t ui_ready, ui_unsupported, ui_dirty, ui_row, ui_action;
static uint32_t ui_revision[UI_INFO + 1u];
static FxZ63DebugPortFacts port_facts;

/* Local EL0 debug state (moved out of Port). */
static LocalLog logs[FX_Z63_DEBUG_LOG_SLOTS];
static uint32_t log_head, log_count, log_dropped, log_seq;
static uint32_t trig_seq, trig_completed, trig_result;
static uint32_t cfg_slots[FX_Z63_DEBUG_CONFIG_SLOTS];
static uint8_t probe_buf[FX_Z63_DEBUG_PROBE_BYTES];

/* Active PTP job state. */
static uint32_t job_active, job_need_commit;
static uint32_t job_generation, job_request_id, job_echoed_id, job_opcode, job_reserved;
static uint64_t job_session;
static uint8_t job_frame[DBG_FRAME_MAX];
static uint32_t job_frame_bytes;
static uint8_t response_frame[DBG_RESPONSE_MAX];
static uint32_t response_bytes;
static FxDbgCacheEntry cache[CACHE_SLOTS];
static uint32_t cache_next;

/* Active card_fs write session (owned in EL0). */
static uint32_t wr_active, wr_session, wr_handle, wr_crc, wr_nonce;
static uint32_t wr_exp_crc, wr_check_mode, wr_bulk_used;
static uint64_t wr_total, wr_received;
static uint8_t wr_exp_sha[32];
static DbgSha256 wr_sha;
static char wr_target[DBG_MAX_NAME];
static char wr_tmp[FX_Z63_DEBUG_FS_PATH_MAX];
static FxZ63DebugFsStat wr_stat_out;
static FxZ63DebugInstall install;
static uint32_t backup_max, restore_seq, side_bytes, side_error;
static uint8_t side_data[DBG_MAX_NAME + 65u];
static char wr_audit_line[96];
static uint32_t wr_audit_len, wr_audit_h;

/* Read-only handle cache (reuses open handle across sequential streaming reads). */
static uint32_t rd_cache_h, rd_cache_size_valid, rd_cache_last_ms;
static uint64_t rd_cache_size;
static char rd_cache_path[FX_Z63_DEBUG_FS_PATH_MAX];

/* Active scratch for multi-step EL0 card ops. */
static uint32_t op_handle, op_crc, op_want, op_actual;
static uint64_t op_offset, op_total;
static uint8_t op_buf[FX_Z63_DEBUG_RAW_IO_MAX];
static char op_path[FX_Z63_DEBUG_FS_PATH_MAX];
static uint8_t op_stat_sha[32];
static uint32_t op_fc_do_bak;
static uint32_t op_bulk_len, op_bulk_flag, op_io_cmd, op_wa_err;

/* EL0 list/backups state. */
static char el0_list_dir[16];
static uint32_t el0_list_dir_len, el0_list_cursor, el0_list_raw_cursor;
static uint32_t el0_list_total, el0_list_count, el0_list_in_backup;
static FxZ63DebugFsListEntry el0_list_entries[FX_Z63_DEBUG_FS_LIST_PAGE];
static FxDbgBkItem el0_bk_items[DBG_BK_MAX];
static char el0_bk_filter[DBG_MAX_NAME];
static uint32_t el0_bk_filter_len, el0_bk_cursor, el0_bk_raw_cursor;
static uint32_t el0_bk_item_count, el0_bk_idx, el0_bk_total, el0_bk_out_count;
static FxZ63DebugBackupRecord el0_bk_out[FX_Z63_DEBUG_FS_LIST_PAGE];

/* --- Helpers --- */
static uint16_t get16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | ((uint64_t)get32(p + 4) << 32); }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xffu); p[1] = (uint8_t)((v >> 8) & 0xffu); }
static void put32(uint8_t *p, uint32_t v) { for (uint32_t i = 0u; i < 4u; ++i) p[i] = (uint8_t)(v >> (8u * i)); }
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t uupper(uint32_t c) { return (c >= 'a' && c <= 'z') ? c - 32u : c; }
static uint32_t slen(const char *s) { uint32_t n = 0u; if (s) while (s[n]) ++n; return n; }
static int ci_eq(const char *a, const char *b, uint32_t n) {
    for (uint32_t i = 0u; i < n; ++i) if (uupper((uint8_t)a[i]) != uupper((uint8_t)b[i])) return 0;
    return 1;
}
static void tcopy(char *dst, uint32_t cap, const char *src) {
    if (!dst || !cap) return;
    uint32_t i = 0u;
    while (src && i + 1u < cap && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = '\0';
}
static uint32_t crc32_upd(uint32_t crc, const uint8_t *p, uint32_t n) {
    static const uint32_t tbl[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
    };
    for (uint32_t i = 0u; i < n; ++i) {
        crc ^= p[i];
        crc = (crc >> 4) ^ tbl[crc & 15u];
        crc = (crc >> 4) ^ tbl[crc & 15u];
    }
    return crc;
}
static int ci_eq_str(const char *a, const char *b) {
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_FS_PATH_MAX; ++i) {
        uint32_t ca = uupper((uint8_t)a[i]), cb = uupper((uint8_t)b[i]);
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 0;
}
static uint32_t active_max_chunk(void) {
    if (port_facts.bulk_payload_cap >= 1024u &&
        port_facts.negotiated_chunk > FX_Z63_DEBUG_RAW_IO_MAX)
        return port_facts.negotiated_chunk <= FX_Z63_DEBUG_FS_BULK_CHUNK_MAX
            ? port_facts.negotiated_chunk : FX_Z63_DEBUG_FS_BULK_CHUNK_MAX;
    return FX_Z63_DEBUG_RAW_IO_MAX;
}
static void log_push(uint32_t level, uint32_t tms, const char *msg) {
    if (log_count == FX_Z63_DEBUG_LOG_SLOTS) {
        log_head = (log_head + 1u) % FX_Z63_DEBUG_LOG_SLOTS;
        --log_count;
        if (log_dropped != UINT32_MAX) ++log_dropped;
    }
    if (log_seq == UINT32_MAX) return;
    LocalLog *e = &logs[(log_head + log_count) % FX_Z63_DEBUG_LOG_SLOTS];
    memset(e, 0, sizeof(*e));
    e->sequence = ++log_seq; e->time_ms = tms; e->level = level;
    tcopy(e->text, sizeof(e->text), msg);
    e->bytes = slen(e->text);
    ++log_count;
}
static int seg_ok(const char *s, uint32_t len, int allow_tilde) {
    if (!len || len > 31u || s[0] == '.' || s[len - 1u] == '.' || s[len - 1u] == ' ') return 0;
    for (uint32_t i = 0u; i < len; ++i) {
        uint8_t c = (uint8_t)s[i];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '.' || c == '_' || c == '-' || c == '+' || (allow_tilde && c == '~');
        if (!ok) return 0;
    }
    uint32_t b = 0u;
    while (b < len && s[b] != '.') ++b;
    if (b == 3u && (ci_eq(s, "CON", 3u) || ci_eq(s, "PRN", 3u) || ci_eq(s, "AUX", 3u) || ci_eq(s, "NUL", 3u)))
        return 0;
    if (b == 4u && (ci_eq(s, "COM", 3u) || ci_eq(s, "LPT", 3u)) && s[3] >= '1' && s[3] <= '9')
        return 0;
    return 1;
}
static int valid_path(const char *p, uint32_t len, int write) {
    if (!p || !len || len >= DBG_MAX_NAME) return 0;
    for (uint32_t i = 0u; i < len; ++i) {
        uint8_t c = (uint8_t)p[i];
        if (c <= 0x20u || c >= 0x7fu || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            return 0;
    }
    uint32_t seg = 0u, parts = 0u, is_bk = 0u;
    for (uint32_t i = 0u; i <= len; ++i) {
        if (i < len && p[i] != '/') continue;
        uint32_t sl = i - seg;
        if (!sl || (sl == 1u && p[seg] == '.') || (sl == 2u && p[seg] == '.' && p[seg + 1u] == '.'))
            return 0;
        if (!parts && sl == 6u && ci_eq(p + seg, "BACKUP", 6u)) is_bk = 1u;
        if (write && is_bk) return 0;
        if (!seg_ok(p + seg, sl, !write && is_bk)) return 0;
        ++parts; seg = i + 1u;
    }
    if (parts > 8u) return 0;
    if (write && ((len == 9u && ci_eq(p, "AUDIT.LOG", 9u)) ||
                  (len == 8u && (ci_eq(p, "GATE.CFG", 8u) || ci_eq(p, "GATE.NEW", 8u))) ||
                  (len >= 9u && ci_eq(p, "S_236BBD.", 9u)) ||
                  (len >= 9u && ci_eq(p, "B_236BBD.", 9u)))) return 0;
    return 1;
}
static void make_tmp_83(const char *rel, uint32_t tms, char out[FX_Z63_DEBUG_FS_PATH_MAX]) {
    static const char hx[] = "0123456789ABCDEF";
    uint32_t n = slen(rel), dir = n;
    while (dir && rel[dir - 1u] != '/') --dir;
    memcpy(out, rel, dir);
    uint32_t tag = tms ^ (++wr_nonce * 2654435761u);
    out[dir + 0u] = 'F'; out[dir + 1u] = 'X';
    for (uint32_t i = 0u; i < 6u; ++i) out[dir + 2u + i] = hx[(tag >> (20u - i * 4u)) & 0xfu];
    out[dir + 8u] = '.'; out[dir + 9u] = 'N'; out[dir + 10u] = 'E'; out[dir + 11u] = 'W'; out[dir + 12u] = '\0';
}
static int parse_bk_name(const char *name, uint32_t len, uint32_t *seq_out) {
    if (len != 12u || (!ci_eq(name + 8u, ".BAK", 4u) && !ci_eq(name + 8u, ".TXT", 4u))) return 0;
    uint32_t seq = 0u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint32_t c = uupper((uint8_t)name[i]);
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'A' && c <= 'F') c = c - 'A' + 10u;
        else return 0;
        seq = (seq << 4u) | c;
    }
    if (!seq) return 0;
    *seq_out = seq;
    return 1;
}
static void encode_bk_txt(uint32_t seq, char out[20]) {
    static const char hx[] = "0123456789ABCDEF";
    memcpy(out, "BACKUP/", 7u);
    for (uint32_t i = 0u; i < 8u; ++i) out[7u + i] = hx[(seq >> (28u - i * 4u)) & 0xfu];
    memcpy(out + 15u, ".TXT", 5u);
}
static void build_audit_line(uint32_t tms, const char *op_name, const char *path, uint32_t rc) {
    uint32_t p = 0u;
    char d[12]; uint32_t dn = 0u, v = tms;
    do { d[dn++] = (char)('0' + (v % 10u)); v /= 10u; } while (v && dn < 12u);
    while (dn && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = d[--dn];
    const char *mid = " op="; while (*mid && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = *mid++;
    while (*op_name && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = *op_name++;
    const char *mid2 = " path="; while (*mid2 && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = *mid2++;
    while (*path && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = *path++;
    const char *mid3 = " result="; while (*mid3 && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = *mid3++;
    dn = 0u; v = rc; do { d[dn++] = (char)('0' + (v % 10u)); v /= 10u; } while (v && dn < 12u);
    while (dn && p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = d[--dn];
    if (p + 1u < sizeof(wr_audit_line)) wr_audit_line[p++] = '\n';
    wr_audit_len = p;
}

static uint32_t make_resp(uint8_t *out, uint32_t op, uint32_t id, uint32_t status,
                          const uint8_t *data, uint32_t n) {
    if (n > DBG_RESPONSE_DATA_MAX) { status = FX_Z63_DEBUG_INTEGRITY; n = 0u; }
    memset(out, 0, DBG_HEADER);
    memcpy(out, "FDBR", 4u);
    put16(out + 4, (uint16_t)FX_Z63_DEBUG_PROTOCOL_VERSION);
    put16(out + 6, (uint16_t)op);
    put32(out + 8, id);
    put32(out + 12, status);
    put32(out + 16, n);
    put32(out + 20, 1u);
    put32(out + 24, trig_completed);
    if (n && data) memcpy(out + DBG_HEADER, data, n);
    return DBG_HEADER + n;
}
static void cache_store(const uint8_t *req, uint32_t req_n, const uint8_t *resp, uint32_t resp_n) {
    if (!req || req_n < DBG_HEADER || req_n > DBG_FRAME_MAX || resp_n > DBG_RESPONSE_MAX) return;
    FxDbgCacheEntry *e = &cache[cache_next++ % CACHE_SLOTS];
    e->valid = 1u; e->request_id = get32(req + 8); e->request_bytes = req_n; e->response_bytes = resp_n;
    memcpy(e->request, req, req_n); memcpy(e->response, resp, resp_n);
}
static const FxDbgCacheEntry *cache_lookup(const uint8_t *req, uint32_t req_n, int *conflict) {
    *conflict = 0;
    if (!req || req_n < DBG_HEADER) return 0;
    uint32_t id = get32(req + 8);
    for (uint32_t i = 0u; i < CACHE_SLOTS; ++i) {
        const FxDbgCacheEntry *e = &cache[i];
        if (!e->valid || e->request_id != id) continue;
        if (e->request_bytes == req_n && memcmp(e->request, req, req_n) == 0) return e;
        *conflict = 1; return 0;
    }
    return 0;
}
static void finish_ok(const uint8_t *data, uint32_t n) {
    response_bytes = make_resp(response_frame, job_opcode, job_echoed_id, FX_Z63_DEBUG_OK, data, n);
    if (job_frame_bytes && !(job_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK))
        cache_store(job_frame, job_frame_bytes, response_frame, response_bytes);
    job_need_commit = 1u;
}
static void finish_err(uint32_t st) {
    if (!st) st = FX_Z63_DEBUG_INTEGRITY;
    response_bytes = make_resp(response_frame, job_opcode, job_echoed_id, st, 0, 0u);
    if (job_frame_bytes && !(job_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK))
        cache_store(job_frame, job_frame_bytes, response_frame, response_bytes);
    job_need_commit = 1u;
}
static uint32_t map_fx(FxResult r) {
    if (r == FX_OK) return FX_Z63_DEBUG_OK;
    if (r == FX_ARGUMENT || r == FX_BOUNDS) return FX_Z63_DEBUG_ARGUMENT;
    if (r == FX_BUSY) return FX_Z63_DEBUG_BUSY;
    if (r == FX_CAPABILITY) return FX_Z63_DEBUG_UNSUPPORTED;
    if (r == FX_INTEGRITY) return FX_Z63_DEBUG_INTEGRITY;
    if (r == FX_EMPTY) return FX_Z63_DEBUG_NOT_FOUND;
    return FX_Z63_DEBUG_NOT_READY;
}

static FxResult call_io(const FxServiceModule *api, uint32_t pend, uint32_t cmd,
                        uint32_t arg0, uint32_t arg1, uint64_t addr,
                        const void *payload, uint32_t pbytes) {
    FxZ63DebugControlCall c;
    memset(&c, 0, sizeof(c));
    c.command = cmd; c.arg0 = arg0; c.arg1 = arg1; c.address = addr; c.bytes = pbytes;
    if (payload && pbytes) memcpy(c.payload, payload, pbytes);
    op_io_cmd = cmd;
    pending = pend;
    FxResult r = fx_sdk_platform(&client, api, FX_BIND_CALL, binding, cmd, 0u, &c, (uint32_t)sizeof(c));
    if (r != FX_OK) {
        pending = PENDING_NONE;
        if (job_active) finish_err(map_fx(r));
    }
    return r;
}
static void start_bulk_read(const FxServiceModule *api, uint32_t handle) {
    FxZ63DebugBulkFd b;
    memset(&b, 0, sizeof(b));
    b.session = job_session; b.generation = job_generation; b.request_id = job_request_id;
    b.handle = handle; b.offset = op_offset; b.length = op_bulk_len;
    b.opcode = FX_Z63_DBG_IO_BULK_READ_FD_COMMIT;
    b.echoed_id = job_echoed_id; b.status = job_opcode; b.flags = op_bulk_flag;
    b.total_hint = rd_cache_size_valid ? rd_cache_size : 0u;
    rd_cache_last_ms = (uint32_t)api->time_ms;
    pending = PENDING_BULK_COMMIT;
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_BULK_READ_FD_COMMIT,
                        0u, &b, (uint32_t)sizeof(b)) != FX_OK) {
        pending = PENDING_NONE;
        finish_err(FX_Z63_DEBUG_BUSY);
    }
}
static void send_next_poll(const FxServiceModule *api) {
    pending = PENDING_NEXT;
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_PTP_NEXT, 0u, 0, 0u) != FX_OK)
        pending = PENDING_NONE;
}
static void rd_cache_clear(void) {
    rd_cache_h = 0u; rd_cache_size = 0u; rd_cache_size_valid = 0u; rd_cache_path[0] = '\0';
}
static void send_commit(const FxServiceModule *api) {
    FxZ63DebugControlPtpCommit cm;
    memset(&cm, 0, sizeof(cm));
    cm.session = job_session; cm.generation = job_generation; cm.request_id = job_request_id;
    cm.status = DBG_PTP_OK; cm.payload_bytes = response_bytes;
    if (response_bytes) memcpy(cm.payload, response_frame, response_bytes);
    pending = PENDING_COMMIT;
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_PTP_COMMIT, 0u,
                        &cm, (uint32_t)sizeof(cm)) != FX_OK)
        pending = PENDING_NONE;
}
static void fill_status_reply(uint8_t out[56]) {
    uint32_t write_ok = (port_facts.attached && enabled && preimage_ok &&
                         port_facts.master_on && port_facts.dev_mode && port_facts.card_mounted && port_facts.power_ok) ? 1u : 0u;
    put32(out + 0, FX_Z63_DEBUG_PROTOCOL_VERSION); put32(out + 4, 0u);
    put32(out + 8, write_ok); put32(out + 12, enabled);
    put32(out + 16, port_facts.attached); put32(out + 20, port_facts.module_count);
    put32(out + 24, port_facts.reserved); put32(out + 28, log_count);
    put32(out + 32, log_dropped); put32(out + 36, trig_seq);
    put32(out + 40, trig_completed); put32(out + 44, trig_result);
    put32(out + 48, menu_ready); put32(out + 52, preimage_ok);
}

static void submit_ui(const FxServiceModule *api) {
    FxUiControl ctl;
    memset(&ctl, 0, sizeof(ctl));
    ctl.abi = FX_PLATFORM_ABI; ctl.bytes = sizeof(ctl);
    ctl.id = ui_row; ctl.parent = ui_row == UI_PAGE ? 0u : UI_PAGE;
    ctl.kind = FX_UI_ACTION; ctl.flags = FX_UI_VISIBLE;
    if (ui_row == UI_PAGE) { ctl.kind = FX_UI_PAGE; tcopy(ctl.label, sizeof(ctl.label), "Debug bridge"); }
    else if (ui_row == UI_STATUS) {
        ctl.kind = FX_UI_DIALOG; ctl.flags |= FX_UI_ENABLED;
        tcopy(ctl.label, sizeof(ctl.label), "USB debug status");
        tcopy(ctl.text, sizeof(ctl.text), enabled ? "Enabled (EL0 WLM)" : "Disabled (default OFF)");
    } else if (ui_row == UI_ENABLE) {
        ctl.flags |= binding && !enabled ? FX_UI_ENABLED : 0u;
        tcopy(ctl.label, sizeof(ctl.label), "Enable USB debug");
    } else if (ui_row == UI_DISABLE) {
        ctl.flags |= binding && enabled ? FX_UI_ENABLED : 0u;
        tcopy(ctl.label, sizeof(ctl.label), "Disable USB debug");
    } else {
        ctl.kind = FX_UI_DIALOG; ctl.flags |= FX_UI_ENABLED;
        tcopy(ctl.label, sizeof(ctl.label), "Debug mode");
        tcopy(ctl.text, sizeof(ctl.text), "EL0 WLM + thin Port v2");
    }
    pending = PENDING_UI;
    (void)fx_sdk_ui(&client, api, &ctl);
}

static void scan_backups(const FxServiceModule *api) {
    backup_max = restore_seq = el0_bk_raw_cursor = el0_bk_item_count = 0u;
    el0_bk_idx = el0_bk_total = el0_bk_out_count = 0u;
    (void)call_io(api, PENDING_BK_DIR, FX_Z63_DBG_IO_FS_DIR, 0u, 6u, 0u, "BACKUP", 6u);
}

static void inspect_target(const FxServiceModule *api) {
    op_actual = 0u;
    (void)call_io(api, PENDING_STAT_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ,
                  0u, 0u, install.target, slen(install.target));
}

static void install_verified(const FxServiceModule *api) {
    (void)call_io(api, PENDING_INSTALL, FX_Z63_DBG_IO_FS_INSTALL, 0u, 0u, 0u, &install, sizeof(install));
}

static void finish_mutation(void) {
    if (job_opcode == FX_Z63_DEBUG_FS_DELETE) {
        FxZ63DebugFlagResult res = {install.had_target, install.had_target, install.had_target, 0u};
        finish_ok((const uint8_t *)&res, sizeof(res));
    } else if (job_opcode == FX_Z63_DEBUG_DIAG_DUMP) {
        FxZ63DebugDiagInfo info = {(uint32_t)wr_stat_out.size, wr_stat_out.crc32, 1u, 0u};
        finish_ok((const uint8_t *)&info, sizeof(info));
    } else finish_ok((const uint8_t *)&wr_stat_out, sizeof(wr_stat_out));
}

static void write_sidecar(const FxServiceModule *api) {
    if (backup_max == UINT32_MAX || el0_bk_raw_cursor > 251u) { finish_err(FX_Z63_DEBUG_NO_SPACE); return; }
    encode_bk_txt(backup_max + 1u, install.backup);
    side_bytes = slen(install.target);
    memcpy(side_data, install.target, side_bytes);
    side_data[side_bytes++] = '\n';
    static const char hex[] = "0123456789abcdef";
    for (uint32_t i = 0; i < 32u; ++i) {
        side_data[side_bytes++] = (uint8_t)hex[install.old_sha[i] >> 4];
        side_data[side_bytes++] = (uint8_t)hex[install.old_sha[i] & 15u];
    }
    (void)call_io(api, PENDING_SIDE_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_EXCLUSIVE,
                  0u, 0u, install.backup, 19u);
}

static uint32_t hex_value(uint8_t digit) {
    uint32_t u = uupper(digit);
    if (u >= '0' && u <= '9') return u - '0';
    return u >= 'A' && u <= 'F' ? u - 'A' + 10u : 16u;
}

static uint32_t diag_field(uint32_t n, const char *name, uint32_t value) {
    char digits[10]; uint32_t count = 0u;
    do { digits[count++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (*name && n < sizeof(op_buf)) op_buf[n++] = (uint8_t)*name++;
    while (count && n < sizeof(op_buf)) op_buf[n++] = (uint8_t)digits[--count];
    if (n < sizeof(op_buf)) op_buf[n++] = '\n';
    return n;
}

/* --- Dispatch FDBG v2 opcodes inside EL0 WLM --- */
static void dispatch_job_inner(const FxServiceModule *api, uint32_t req_reserved, int skip_cache_check) {
    if (job_frame_bytes < DBG_HEADER) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
    job_opcode = get16(job_frame + 6); job_echoed_id = get32(job_frame + 8);
    if (get32(job_frame) != 0x47424446u || get16(job_frame + 4) != FX_Z63_DEBUG_PROTOCOL_VERSION ||
        !job_echoed_id || get32(job_frame + 28) != 0u) {
        finish_err(FX_Z63_DEBUG_INTEGRITY); return;
    }
    if (!enabled && job_opcode != FX_Z63_DEBUG_STATUS) { finish_err(FX_Z63_DEBUG_DENIED); return; }
    hot_until = api->time_ms + 5000u;
    uint32_t arg0 = get32(job_frame + 12), arg1 = get32(job_frame + 24);
    uint64_t addr = get64(job_frame + 16);
    const uint8_t *pl = job_frame + DBG_HEADER;
    uint32_t plen = job_frame_bytes - DBG_HEADER;

    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_CHUNK || job_opcode == FX_Z63_DEBUG_FS_WRITE_COMMIT ||
        job_opcode == FX_Z63_DEBUG_FS_WRITE_ABORT) {
        if (wr_active && arg0 != wr_session) { finish_err(FX_Z63_DEBUG_STALE); return; }
    }
    if (req_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK) {
        if (job_opcode != FX_Z63_DEBUG_FS_WRITE_CHUNK || plen != arg1 || arg1 > active_max_chunk()) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        if (!wr_active) { finish_err(FX_Z63_DEBUG_STALE); return; }
        if (addr != wr_received || arg1 > wr_total - wr_received) { finish_err(FX_Z63_DEBUG_BOUNDS); return; }
        FxZ63DebugBulkFd b;
        memset(&b, 0, sizeof(b));
        b.session = job_session; b.generation = job_generation; b.request_id = job_request_id;
        b.handle = wr_handle; b.offset = DBG_HEADER; b.length = arg1;
        b.opcode = FX_Z63_DBG_IO_BULK_WRITE_FD;
        op_bulk_len = arg1;
        wr_bulk_used = 1u;
        pending = PENDING_BULK_WRITE;
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_BULK_WRITE_FD,
                            0u, &b, (uint32_t)sizeof(b)) != FX_OK) {
            pending = PENDING_NONE; finish_err(FX_Z63_DEBUG_BUSY);
        }
        return;
    }
    {
        int conflict = 0;
        const FxDbgCacheEntry *hit = cache_lookup(job_frame, job_frame_bytes, &conflict);
        if (hit) {
            response_bytes = hit->response_bytes;
            memcpy(response_frame, hit->response, response_bytes);
            job_need_commit = 1u; return;
        }
        if (conflict) { finish_err(FX_Z63_DEBUG_INTEGRITY); return; }
    }

    /* Fast path for reads: use zero-copy BULK_READ_FD_COMMIT whenever bulk buffers
     * are negotiated (even when request frame <= 544 B, which leaves FLAG_BULK = 0!). */
    if (job_opcode == FX_Z63_DEBUG_FS_READ_CHUNK || job_opcode == FX_Z63_DEBUG_FS_AUDIT ||
        job_opcode == FX_Z63_DEBUG_DIAG_READ) {
        uint32_t want = 0u;
        if (job_opcode == FX_Z63_DEBUG_FS_READ_CHUNK) {
            if (!plen || plen != arg1 || plen >= DBG_MAX_NAME || !valid_path((const char *)pl, plen, 0)) {
                finish_err(FX_Z63_DEBUG_DENIED); return;
            }
            memcpy(op_path, pl, plen); op_path[plen] = '\0';
            want = arg0; op_bulk_flag = 1u;
        } else {
            tcopy(op_path, sizeof(op_path), job_opcode == FX_Z63_DEBUG_FS_AUDIT ? "AUDIT.LOG" : "DIAG.TXT");
            want = arg1 ? arg1 : FX_Z63_DEBUG_RAW_IO_MAX; op_bulk_flag = 0u;
        }
        int use_bulk = port_facts.bulk_payload_cap >= 1024u;
        if (use_bulk && want > active_max_chunk()) want = active_max_chunk();
        if (!use_bulk && want > FX_Z63_DEBUG_RAW_IO_MAX) want = FX_Z63_DEBUG_RAW_IO_MAX;
        op_offset = job_opcode == FX_Z63_DEBUG_DIAG_READ ? (uint64_t)arg0 : addr;
        op_bulk_len = want; op_want = want;
        if (!skip_cache_check && rd_cache_h && !ci_eq_str(rd_cache_path, op_path)) {
            uint32_t h = rd_cache_h; rd_cache_clear();
            (void)call_io(api, PENDING_CACHE_CLOSE_REPLAY, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
            return;
        }
        if (use_bulk) {
            if (rd_cache_h && ci_eq_str(rd_cache_path, op_path)) {
                start_bulk_read(api, rd_cache_h);
            } else if (call_io(api, PENDING_BULK_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u,
                               op_path, slen(op_path)) != FX_OK) {
                finish_err(FX_Z63_DEBUG_BUSY);
            }
            return;
        }
        if (rd_cache_h && ci_eq_str(rd_cache_path, op_path)) {
            op_handle = rd_cache_h; op_actual = 0u; rd_cache_last_ms = (uint32_t)api->time_ms;
            if (rd_cache_size_valid) {
                op_total = rd_cache_size;
                (void)call_io(api, PENDING_READ_DATA, FX_Z63_DBG_IO_FS_SEEK, op_handle, FX_Z63_SEEK_SET, op_offset, 0, 0u);
            } else {
                (void)call_io(api, PENDING_READ_SEEK, FX_Z63_DBG_IO_FS_SEEK, op_handle, FX_Z63_SEEK_END, 0u, 0, 0u);
            }
            return;
        }
        (void)call_io(api, PENDING_READ_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u,
                      op_path, slen(op_path));
        return;
    }

    if (wr_active && (job_opcode == FX_Z63_DEBUG_FS_DELETE || job_opcode == FX_Z63_DEBUG_FS_ROLLBACK ||
                      job_opcode == FX_Z63_DEBUG_DIAG_DUMP || job_opcode == FX_Z63_DEBUG_FLAG_CLEAR)) {
        finish_err(FX_Z63_DEBUG_BUSY); return;
    }
    /* Release cached read handle before any other op that opens/mutates card files. */
    if (!skip_cache_check && rd_cache_h &&
        (job_opcode == FX_Z63_DEBUG_FS_STAT || job_opcode == FX_Z63_DEBUG_FS_WRITE_BEGIN ||
         job_opcode == FX_Z63_DEBUG_FLAG_CLEAR || job_opcode == FX_Z63_DEBUG_FS_BACKUPS ||
         job_opcode == FX_Z63_DEBUG_FS_WRITE_COMMIT || job_opcode == FX_Z63_DEBUG_FS_DELETE ||
         job_opcode == FX_Z63_DEBUG_FS_ROLLBACK || job_opcode == FX_Z63_DEBUG_DIAG_DUMP)) {
        uint32_t h = rd_cache_h; rd_cache_clear();
        (void)call_io(api, PENDING_CACHE_CLOSE_REPLAY, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        return;
    }

    /* 100% local EL0 operations (zero Port calls). */
    if (job_opcode == FX_Z63_DEBUG_WRITE_MEMORY) { finish_err(FX_Z63_DEBUG_DENIED); return; }
    if (job_opcode == FX_Z63_DEBUG_LOGS) {
        uint32_t after = arg0, want = arg1 ? arg1 : 8u;
        if (want > FX_Z63_DEBUG_LOG_SLOTS) want = FX_Z63_DEBUG_LOG_SLOTS;
        uint8_t out[16u + 8u * FX_Z63_DEBUG_LOG_RECORD];
        uint32_t pos = 16u, em = 0u, last = after;
        for (uint32_t i = 0u; i < log_count && em < want; ++i) {
            const LocalLog *e = &logs[(log_head + i) % FX_Z63_DEBUG_LOG_SLOTS];
            if (e->sequence <= after || pos + FX_Z63_DEBUG_LOG_RECORD > sizeof(out)) continue;
            put32(out + pos, e->sequence); put32(out + pos + 4u, e->time_ms);
            put32(out + pos + 8u, e->level); put32(out + pos + 12u, e->bytes);
            memcpy(out + pos + 16u, e->text, FX_Z63_DEBUG_LOG_BYTES);
            pos += FX_Z63_DEBUG_LOG_RECORD; last = e->sequence; ++em;
        }
        put64(out, (uint64_t)last); put32(out + 8u, log_dropped); put32(out + 12u, em);
        finish_ok(out, pos); return;
    }
    if (job_opcode == FX_Z63_DEBUG_TRIGGER) {
        if (addr || arg1 || plen || (arg0 != FX_Z63_DEBUG_TRIGGER_SELFTEST && arg0 != FX_Z63_DEBUG_TRIGGER_UI_REFRESH)) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        if (trig_completed != trig_seq) { finish_err(FX_Z63_DEBUG_BUSY); return; }
        if (arg0 == FX_Z63_DEBUG_TRIGGER_UI_REFRESH && !ui_ready) { finish_err(FX_Z63_DEBUG_UNSUPPORTED); return; }
        if (!++trig_seq) ++trig_seq;
        if (arg0 == FX_Z63_DEBUG_TRIGGER_SELFTEST) {
            uint32_t check = ~crc32_upd(UINT32_MAX, (const uint8_t *)"123456789", 9u);
            trig_result = preimage_ok && check == 0xcbf43926u ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_INTEGRITY;
            trig_completed = trig_seq;
        } else {
            ui_row = UI_PAGE; ui_dirty = 1u; next_ui_at = api->time_ms;
        }
        uint8_t out[8]; put32(out, trig_seq); put32(out + 4u, arg0);
        finish_ok(out, 8u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_CONFIG_GET || job_opcode == FX_Z63_DEBUG_CONFIG_SET) {
        if (arg0 >= FX_Z63_DEBUG_CONFIG_SLOTS) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (job_opcode == FX_Z63_DEBUG_CONFIG_SET) cfg_slots[arg0] = arg1;
        uint8_t out[16]; put32(out, arg0); put32(out + 4u, cfg_slots[arg0]);
        put32(out + 8u, 3u); put32(out + 12u, 0u);
        finish_ok(out, 16u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_PROBE_WRITE) {
        if (plen != arg1 || !plen || plen > DBG_PROBE_WRITE_MAX || arg0 > FX_Z63_DEBUG_PROBE_BYTES - plen) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        memcpy(probe_buf + arg0, pl, plen);
        uint8_t out[8]; put32(out, arg0); put32(out + 4u, plen);
        finish_ok(out, 8u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_PROBE_READ) {
        if (arg0 > FX_Z63_DEBUG_PROBE_BYTES || arg1 > FX_Z63_DEBUG_PROBE_BYTES - arg0) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        finish_ok(probe_buf + arg0, arg1); return;
    }
    if (job_opcode == FX_Z63_DEBUG_REMOTE_TOGGLE || job_opcode == FX_Z63_DEBUG_REMOTE_TEST ||
        job_opcode == FX_Z63_DEBUG_PLUGIN_RESULTS) {
        if (plen || addr) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        uint32_t cmd = job_opcode == FX_Z63_DEBUG_REMOTE_TEST ? FX_Z63_DBG_IO_REMOTE_TEST :
                       job_opcode == FX_Z63_DEBUG_REMOTE_TOGGLE ? FX_Z63_DBG_IO_REMOTE_TOGGLE : FX_Z63_DBG_IO_PLUGIN_RESULTS;
        (void)call_io(api, PENDING_IO, cmd, arg0, arg1, 0u, 0, 0u); return;
    }

    /* Direct 1-call pass-throughs to thin Port privileged primitives. */
    if (job_opcode == FX_Z63_DEBUG_STATUS) {
        if (call_io(api, PENDING_STATUS_FACTS, FX_Z63_DBG_IO_STATUS, 0u, 0u, 0u, 0, 0u) != FX_OK)
            finish_err(FX_Z63_DEBUG_BUSY);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_REGISTERS) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_REGISTERS, 0u, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_READ_MEMORY) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_READ_MEMORY, arg0, arg1, addr, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_MODULES) {
        if (addr || plen) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_MODULES, arg0, arg1, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_MENU) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_MENU, 0u, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_GATE_GET) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_GATE_GET, arg0, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_GATE_SET) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_GATE_SET, arg0, arg1, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_REMOTE_KEY) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_REMOTE_KEY, arg0, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_UI_GOTO) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_UI_GOTO, arg0, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_UI_STATE) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_UI_STATE, 0u, 0u, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_UI_TAP) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_UI_TAP, arg0, arg1, 0u, 0, 0u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_CAPS) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_PTP_CAPS, arg0, 0u, 0u, 0, 0u); return;
    }

    /* Multi-step EL0 card_fs operations over thin raw Port syscalls. */
    if (job_opcode == FX_Z63_DEBUG_FS_STAT) {
        if (!plen || plen != arg1 || plen >= DBG_MAX_NAME || !valid_path((const char *)pl, plen, 0)) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        memcpy(op_path, pl, plen); op_path[plen] = '\0';
        op_crc = 0u; op_total = 0u; op_actual = 0u; memset(op_stat_sha, 0, sizeof(op_stat_sha));
        (void)call_io(api, PENDING_STAT_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, op_path, plen);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_BEGIN) {
        if (arg0 || addr || plen != arg1 || plen != DBG_FS_BEGIN_BYTES) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (wr_active) { finish_err(FX_Z63_DEBUG_BUSY); return; }
        FxZ63DebugFsBegin bg;
        memcpy(&bg, pl, sizeof(bg));
        if (!bg.name_len || bg.name_len >= DBG_MAX_NAME || !valid_path(bg.name, bg.name_len, 1)) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        if (bg.reserved || !(bg.check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) || (bg.check_mode & ~(FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256))) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        if (bg.total_bytes > FX_Z63_DEBUG_FS_MAX_FILE_BYTES) { finish_err(FX_Z63_DEBUG_NO_SPACE); return; }
        memcpy(wr_target, bg.name, bg.name_len); wr_target[bg.name_len] = '\0';
        wr_total = bg.total_bytes; wr_received = 0u;
        wr_exp_crc = bg.crc32; wr_check_mode = bg.check_mode; wr_bulk_used = 0u;
        memcpy(wr_exp_sha, bg.sha256, 32u); wr_crc = 0xffffffffu; dbg_sha256_init(&wr_sha);
        make_tmp_83(wr_target, (uint32_t)api->time_ms, wr_tmp);
        (void)call_io(api, PENDING_WB_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_EXCLUSIVE, 0u, 0u, wr_tmp, slen(wr_tmp));
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_CHUNK) {
        if (!wr_active) { finish_err(FX_Z63_DEBUG_STALE); return; }
        if (!plen || plen != arg1 || plen > FX_Z63_DEBUG_RAW_IO_MAX) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (addr != wr_received || plen > wr_total - wr_received) { finish_err(FX_Z63_DEBUG_BOUNDS); return; }
        if (!wr_bulk_used) {
            wr_crc = crc32_upd(wr_crc, pl, plen);
            dbg_sha256_update(&wr_sha, pl, plen);
        }
        op_actual = plen;
        (void)call_io(api, PENDING_WC_WRITE, FX_Z63_DBG_IO_FS_WRITE, wr_handle, 0u, 0u, pl, plen);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_COMMIT) {
        if (!wr_active) { finish_err(FX_Z63_DEBUG_STALE); return; }
        if ((plen != 0u && plen != 32u) || wr_received != wr_total) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); return;
        }
        if (plen && memcmp(pl, wr_exp_sha, 32u)) { finish_err(FX_Z63_DEBUG_INTEGRITY); return; }
        if (wr_bulk_used) {
            (void)call_io(api, PENDING_WC_DIGEST, FX_Z63_DBG_IO_FS_DIGEST_FD, wr_handle, 0u, 0u, 0, 0u);
            return;
        }
        uint8_t digest[32]; dbg_sha256_final(&wr_sha, digest);
        uint32_t fcrc = ~wr_crc;
        if ((wr_check_mode & FX_Z63_DEBUG_FS_CHECK_CRC32) && fcrc != wr_exp_crc) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); return;
        }
        if ((wr_check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) && memcmp(digest, wr_exp_sha, 32u) != 0) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); return;
        }
        memset(&wr_stat_out, 0, sizeof(wr_stat_out));
        wr_stat_out.size = wr_total; wr_stat_out.exists = 1u; wr_stat_out.crc32 = fcrc;
        memcpy(wr_stat_out.sha256, digest, 32u);
        (void)call_io(api, PENDING_WC_CLOSE_TMP, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_ABORT) {
        if (!wr_active) {
            uint8_t out[16] = {0}; put32(out, arg0); put32(out + 4u, active_max_chunk());
            finish_ok(out, 16u); return;
        }
        op_wa_err = 0u;
        (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_DELETE || job_opcode == FX_Z63_DEBUG_FS_ROLLBACK) {
        if (addr || arg0 || !plen || plen != arg1 || !valid_path((const char *)pl, plen, 1)) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        memset(&install, 0, sizeof(install));
        memcpy(install.target, pl, plen);
        if (job_opcode == FX_Z63_DEBUG_FS_DELETE) inspect_target(api);
        else scan_backups(api);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FLAG_CLEAR) {
        if (addr || plen || arg1 || (arg0 & ~FX_Z63_DEBUG_FLAG_CLEAR_BACKUP)) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        op_fc_do_bak = arg0;
        (void)call_io(api, PENDING_FC_STAT, FX_Z63_DBG_IO_FS_STAT, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_DIAG_DUMP) {
        if (arg0 || arg1 || addr || plen) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        (void)call_io(api, PENDING_DIAG_FACTS, FX_Z63_DBG_IO_STATUS, 0u, 0u, 0u, 0, 0u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_LIST) {
        if (plen != arg1 || arg1 > 12u || (plen && !seg_ok((const char *)pl, plen, 0))) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        el0_list_dir_len = plen; memset(el0_list_dir, 0, sizeof(el0_list_dir));
        if (plen) memcpy(el0_list_dir, pl, plen);
        el0_list_cursor = arg0; el0_list_raw_cursor = 0u; el0_list_total = 0u; el0_list_count = 0u;
        el0_list_in_backup = (plen == 6u && ci_eq(el0_list_dir, "BACKUP", 6u)) ? 1u : 0u;
        (void)call_io(api, PENDING_LIST, FX_Z63_DBG_IO_FS_DIR, 0u, plen, 0u, el0_list_dir, plen);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_BACKUPS) {
        if (plen != arg1 || arg1 >= DBG_MAX_NAME) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        el0_bk_filter_len = plen; memset(el0_bk_filter, 0, sizeof(el0_bk_filter));
        if (plen) {
            if (!valid_path((const char *)pl, plen, 1)) { finish_err(FX_Z63_DEBUG_DENIED); return; }
            memcpy(el0_bk_filter, pl, plen);
        }
        el0_bk_cursor = arg0;
        scan_backups(api);
        return;
    }
    finish_err(FX_Z63_DEBUG_UNSUPPORTED);
}

static void dispatch_job(const FxServiceModule *api, const FxZ63DebugControlPtpRequest *req) {
    int changed = job_session != req->session || job_generation != req->generation;
    job_session = req->session; job_generation = req->generation; job_request_id = req->request_id;
    job_reserved = req->reserved;
    job_frame_bytes = req->frame_bytes;
    job_opcode = 0u; job_echoed_id = 0u; job_active = 1u; job_need_commit = 0u;
    /* Use only the inline header for bulk writes. The Port retains the full body. */
    if ((job_frame_bytes > DBG_FRAME_MAX) != !!(job_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK))
        job_frame_bytes = 0u;
    memcpy(job_frame, req->frame, job_frame_bytes > DBG_FRAME_MAX ? DBG_HEADER : job_frame_bytes);
    if (changed) {
        memset(cache, 0, sizeof(cache));
        port_facts.bulk_payload_cap = 0u;
        if (wr_active) {
            wr_active = 0u;
            (void)call_io(api, PENDING_SESSION_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
            return;
        }
        if (rd_cache_h) {
            uint32_t h = rd_cache_h; rd_cache_clear();
            (void)call_io(api, PENDING_CACHE_CLOSE_REPLAY, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
            return;
        }
    }
    dispatch_job_inner(api, job_reserved, 0);
}

static int read_sidecar(const uint8_t *data, uint32_t len) {
    uint32_t n = 0u;
    while (n < len && data[n] != '\n') ++n;
    const char *name = (const char *)data;
    if (!valid_path(name, n, 1) || (len != n && len != n + 65u)) return 0;
    FxDbgBkItem *item = &el0_bk_items[el0_bk_idx];
    if (job_opcode == FX_Z63_DEBUG_FS_ROLLBACK) {
        if (n != slen(install.target) || !ci_eq(name, install.target, n) || item->seq <= restore_seq) return 1;
        if (len == n) { restore_seq = item->seq; side_bytes = 0u; return 1; }
        for (uint32_t i = 0u; i < 32u; ++i) {
            uint32_t hi = hex_value(data[n + 1u + i * 2u]), lo = hex_value(data[n + 2u + i * 2u]);
            if (hi > 15u || lo > 15u) return 0;
            install.new_sha[i] = (uint8_t)((hi << 4u) | lo);
        }
        restore_seq = item->seq; side_bytes = len;
    } else if (!el0_bk_filter_len || (n == el0_bk_filter_len && ci_eq(name, el0_bk_filter, n))) {
        if (el0_bk_total >= el0_bk_cursor && el0_bk_out_count < FX_Z63_DEBUG_FS_LIST_PAGE) {
            FxZ63DebugBackupRecord *r = &el0_bk_out[el0_bk_out_count++];
            memset(r, 0, sizeof(*r)); memcpy(r->target, name, n);
            r->sequence = item->seq; r->size = item->size;
        }
        ++el0_bk_total;
    }
    return 1;
}

static void submit_bk_next(const FxServiceModule *api) {
    if (el0_bk_idx >= el0_bk_item_count) {
        if (job_opcode == FX_Z63_DEBUG_FS_ROLLBACK) {
            if (!restore_seq) { finish_err(FX_Z63_DEBUG_NOT_FOUND); return; }
            if (!side_bytes) { finish_err(FX_Z63_DEBUG_INTEGRITY); return; }
            encode_bk_txt(restore_seq, install.source);
            memcpy(install.source + 15u, ".BAK", 5u);
            inspect_target(api); return;
        }
        uint8_t out[8u + FX_Z63_DEBUG_FS_LIST_PAGE * sizeof(FxZ63DebugBackupRecord)];
        put32(out, el0_bk_total); put32(out + 4u, el0_bk_out_count);
        for (uint32_t i = 0u; i < el0_bk_out_count; ++i)
            memcpy(out + 8u + i * sizeof(FxZ63DebugBackupRecord), &el0_bk_out[i], sizeof(FxZ63DebugBackupRecord));
        finish_ok(out, 8u + el0_bk_out_count * (uint32_t)sizeof(FxZ63DebugBackupRecord));
        return;
    }
    char side[20]; encode_bk_txt(el0_bk_items[el0_bk_idx].seq, side);
    (void)call_io(api, PENDING_BK_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, side, slen(side));
}

static void handle_reply(const FxServiceModule *api) {
    FxServiceReply rep;
    FxResult take = fx_sdk_take(&client, api, &rep);
    if (take == FX_BUSY) return;
    if (take != FX_OK) {
        client.pending = 0u;
        memset(&rep, 0, sizeof(rep)); rep.result = take;
    }
    uint32_t was = pending; pending = PENDING_NONE;
    uint32_t st = rep.result == FX_OK ? (uint32_t)rep.value[0] : map_fx(rep.result);
    if (rep.result == FX_STALE && was != PENDING_OPEN) {
        job_active = job_need_commit = 0u; job_session = 0u;
        binding = 0u; enabled = 0u; wr_active = 0u; rd_cache_clear(); next_open_at = api->time_ms + 500u; return;
    }
    switch (was) {
    case PENDING_OPEN:
        if (rep.result == FX_OK && rep.value[0] && rep.value[1] == FX_BIND_DEVICE && rep.value[2] == FX_CALL_DEVICE) {
            binding = rep.value[0];
            (void)call_io(api, PENDING_FACTS, FX_Z63_DBG_IO_STATUS, 0u, 0u, 0u, 0, 0u);
        } else { binding = 0u; next_open_at = api->time_ms + 1000u; }
        break;
    case PENDING_FACTS:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == sizeof(port_facts)) {
            memcpy(&port_facts, rep.data, sizeof(port_facts));
            preimage_ok = port_facts.preimage_ok; menu_ready = port_facts.menu_attached;
            log_push(1u, (uint32_t)api->time_ms, "debug_bridge WLM ready; default OFF");
            if (!ui_unsupported) { ui_ready = 1u; ui_row = UI_PAGE; ui_dirty = 1u; next_ui_at = api->time_ms; }
        }
        break;
    case PENDING_STATUS_FACTS:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == sizeof(port_facts)) {
            memcpy(&port_facts, rep.data, sizeof(port_facts));
            preimage_ok = port_facts.preimage_ok; menu_ready = port_facts.menu_attached;
            uint8_t out[56]; fill_status_reply(out); finish_ok(out, 56u);
        } else finish_err(st);
        break;
    case PENDING_NEXT:
        if (rep.result == FX_OK && rep.bytes >= sizeof(FxZ63DebugControlPtpRequest)) {
            if ((uint32_t)rep.value[0] == DBG_PTP_EMPTY)
                next_poll_at = api->time_ms + (api->time_ms < hot_until ? 2u : 8u);
            else if ((uint32_t)rep.value[0] == DBG_PTP_OK) {
                FxZ63DebugControlPtpRequest rq; memcpy(&rq, rep.data, sizeof(rq));
                dispatch_job(api, &rq);
            } else next_poll_at = api->time_ms + 10u;
        } else next_poll_at = api->time_ms + 10u;
        break;
    case PENDING_SESSION_CLOSE:
        if (rd_cache_h) {
            uint32_t h = rd_cache_h; rd_cache_clear();
            (void)call_io(api, PENDING_CACHE_CLOSE_REPLAY, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        } else dispatch_job_inner(api, job_reserved, 0);
        break;
    case PENDING_CACHE_CLOSE_REPLAY:
        dispatch_job_inner(api, job_reserved, 1);
        break;
    case PENDING_CACHE_CLOSE_IDLE:
        break;
    case PENDING_IO:
        if (st == FX_Z63_DEBUG_OK) {
            if (op_io_cmd == FX_Z63_DBG_IO_PTP_CAPS && rep.bytes == 16u) {
                port_facts.negotiated_chunk = get32(rep.data);
                port_facts.bulk_payload_cap = get32(rep.data + 4u);
            } else if (op_io_cmd == FX_Z63_DBG_IO_REMOTE_KEY && rep.bytes == 8u) {
                uint8_t out[16];
                put32(out, get32(rep.data)); put32(out + 4u, get32(rep.data + 4u));
                put32(out + 8u, 1u); put32(out + 12u, 0u);
                finish_ok(out, 16u); break;
            } else if (op_io_cmd == FX_Z63_DBG_IO_UI_GOTO && rep.bytes == 12u) {
                uint8_t out[16];
                memcpy(out, rep.data, 12u); put32(out + 12u, 0u);
                finish_ok(out, 16u); break;
            } else if (op_io_cmd == FX_Z63_DBG_IO_UI_STATE && rep.bytes == 40u) {
                uint8_t out[32]; memset(out, 0, sizeof(out));
                memcpy(out, rep.data, 28u);
                finish_ok(out, 32u); break;
            } else if (op_io_cmd == FX_Z63_DBG_IO_MENU && rep.bytes == 24u) {
                uint8_t out[32];
                put32(out, get32(rep.data)); put32(out + 4u, get32(rep.data + 4u));
                put32(out + 8u, get32(rep.data + 8u)); put32(out + 12u, 0u);
                put64(out + 16u, (uint64_t)get32(rep.data + 12u));
                put64(out + 24u, get64(rep.data + 16u));
                finish_ok(out, 32u); break;
            }
            finish_ok(rep.data, rep.bytes);
        } else finish_err(st);
        break;
    case PENDING_COMMIT:
        job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
        next_poll_at = api->time_ms;
        if (binding) {
            hot_until = api->time_ms + 5000u;
            if (!ui_ready || api->time_ms < next_ui_at) send_next_poll(api);
        }
        break;
    case PENDING_BULK_COMMIT:
        if (st == FX_Z63_DEBUG_ARGUMENT || st == FX_Z63_DEBUG_STALE || rep.result != FX_OK) {
            port_facts.bulk_payload_cap = 0u;
            finish_err(st); break;
        }
        if (st == FX_Z63_DEBUG_NOT_READY) {
            if (rd_cache_h) {
                uint32_t h = rd_cache_h; rd_cache_clear();
                job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
                hot_until = api->time_ms + 5000u;
                (void)call_io(api, PENDING_CACHE_CLOSE_IDLE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
                break;
            }
        } else {
            rd_cache_last_ms = (uint32_t)api->time_ms;
        }
        job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
        next_poll_at = api->time_ms;
        if (binding) {
            hot_until = api->time_ms + 5000u;
            if (!ui_ready || api->time_ms < next_ui_at) send_next_poll(api);
        }
        break;
    case PENDING_BULK_WRITE:
        if (st == FX_Z63_DEBUG_OK) {
            wr_received += op_bulk_len;
            uint8_t out[16]; put32(out, wr_session); put32(out + 4u, (uint32_t)wr_received); put64(out + 8u, wr_received);
            finish_ok(out, 16u);
        } else {
            op_wa_err = st;
            (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        }
        break;
    case PENDING_BULK_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            rd_cache_h = get32(rep.data);
            tcopy(rd_cache_path, sizeof(rd_cache_path), op_path);
            rd_cache_size = 0u; rd_cache_size_valid = 0u;
            rd_cache_last_ms = (uint32_t)api->time_ms;
            (void)call_io(api, PENDING_BULK_SEEK, FX_Z63_DBG_IO_FS_SEEK, rd_cache_h, FX_Z63_SEEK_END, 0u, 0, 0u);
        } else finish_err(st);
        break;
    case PENDING_BULK_SEEK:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 8u) {
            rd_cache_size = get64(rep.data);
            rd_cache_size_valid = 1u;
        }
        start_bulk_read(api, rd_cache_h);
        break;
    case PENDING_STAT_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_STAT_DIGEST, FX_Z63_DBG_IO_FS_DIGEST_FD, op_handle, 0u, 0u, 0, 0u);
        } else if (st == FX_Z63_DEBUG_NOT_FOUND) {
            if (job_opcode == FX_Z63_DEBUG_FS_STAT) {
                uint8_t out[56] = {0}; finish_ok(out, 56u);
            } else if (job_opcode == FX_Z63_DEBUG_FS_DELETE) finish_mutation();
            else install_verified(api);
        } else finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY);
        break;
    case PENDING_STAT_DIGEST:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 48u) {
            op_total = get64(rep.data);
            op_crc = get32(rep.data + 8u);
            memcpy(op_stat_sha, rep.data + 16u, 32u);
            op_actual = 1u;
        } else {
            op_actual = 0u;
        }
        (void)call_io(api, PENDING_STAT_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_STAT_CLOSE: {
        if (!op_actual || st) { finish_err(st ? st : FX_Z63_DEBUG_NOT_READY); break; }
        if (job_opcode != FX_Z63_DEBUG_FS_STAT) {
            install.had_target = 1u;
            memcpy(install.old_sha, op_stat_sha, 32u);
            if (job_opcode == FX_Z63_DEBUG_FS_ROLLBACK) write_sidecar(api);
            else (void)call_io(api, PENDING_BACKUP_MKDIR, FX_Z63_DBG_IO_FS_MKDIR, 0u, 0u, 0u, "BACKUP", 6u);
            break;
        }
        FxZ63DebugFsStat fs; memset(&fs, 0, sizeof(fs));
        fs.size = op_total; fs.exists = 1u; fs.crc32 = op_crc;
        memcpy(fs.sha256, op_stat_sha, 32u);
        finish_ok((const uint8_t *)&fs, (uint32_t)sizeof(fs));
        break;
    }
    case PENDING_READ_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            rd_cache_h = get32(rep.data); op_handle = rd_cache_h;
            tcopy(rd_cache_path, sizeof(rd_cache_path), op_path);
            rd_cache_size = 0u; rd_cache_size_valid = 0u;
            rd_cache_last_ms = (uint32_t)api->time_ms;
            (void)call_io(api, PENDING_READ_SEEK, FX_Z63_DBG_IO_FS_SEEK, op_handle, FX_Z63_SEEK_END, 0u, 0, 0u);
        } else finish_err(st);
        break;
    case PENDING_READ_SEEK:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 8u) {
            op_total = get64(rep.data);
            rd_cache_size = op_total; rd_cache_size_valid = 1u; op_actual = 0u;
            (void)call_io(api, PENDING_READ_DATA, FX_Z63_DBG_IO_FS_SEEK, op_handle, FX_Z63_SEEK_SET, op_offset, 0, 0u);
        } else {
            uint32_t h = rd_cache_h; rd_cache_clear();
            (void)call_io(api, PENDING_READ_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        }
        break;
    case PENDING_READ_DATA:
        if (st != FX_Z63_DEBUG_OK || (!op_actual && (rep.bytes != 8u || get64(rep.data) != op_offset)) ||
            (op_actual && rep.bytes > op_want)) {
            finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break;
        }
        if (!op_actual) {
            op_actual = 1u;
            (void)call_io(api, PENDING_READ_DATA, FX_Z63_DBG_IO_FS_READ, op_handle, op_want, 0u, 0, 0u);
        } else {
            op_actual = 0u;
            uint32_t got = st == FX_Z63_DEBUG_OK ? rep.bytes : 0u;
            if (got && got <= FX_Z63_DEBUG_RAW_IO_MAX) memcpy(op_buf, rep.data, got);
            uint8_t out[16u + FX_Z63_DEBUG_RAW_IO_MAX];
            put32(out, (uint32_t)op_offset); put32(out + 4u, got);
            put32(out + 8u, (uint32_t)op_total);
            put32(out + 12u, ~crc32_upd(0xffffffffu, op_buf, got));
            if (got) memcpy(out + 16u, op_buf, got);
            finish_ok(out, 16u + got);
        }
        break;
    case PENDING_READ_CLOSE:
        finish_err(FX_Z63_DEBUG_NOT_READY);
        break;
    case PENDING_WB_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            wr_handle = get32(rep.data); wr_active = 1u; wr_session = wr_nonce ? wr_nonce : 1u;
            uint8_t out[16];
            put32(out, wr_session); put32(out + 4u, active_max_chunk());
            put32(out + 8u, 1u); put32(out + 12u, 0u);
            finish_ok(out, 16u);
        } else finish_err(st);
        break;
    case PENDING_WC_WRITE:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u && get32(rep.data) == op_actual) {
            wr_received += op_actual;
            uint8_t out[16]; put32(out, wr_session); put32(out + 4u, (uint32_t)wr_received); put64(out + 8u, wr_received);
            finish_ok(out, 16u);
        } else {
            op_wa_err = st ? st : FX_Z63_DEBUG_INTEGRITY;
            (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        }
        break;
    case PENDING_WC_DIGEST: {
        if (st != FX_Z63_DEBUG_OK || rep.bytes != 48u) {
            wr_active = 0u; op_wa_err = FX_Z63_DEBUG_NOT_READY;
            (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
            break;
        }
        uint64_t fsz = get64(rep.data);
        uint32_t fcrc = get32(rep.data + 8u);
        const uint8_t *fsha = rep.data + 16u;
        int ok = (fsz == wr_total) &&
                 (!(wr_check_mode & FX_Z63_DEBUG_FS_CHECK_CRC32) || fcrc == wr_exp_crc) &&
                 (!(wr_check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) || memcmp(fsha, wr_exp_sha, 32u) == 0);
        if (!ok) {
            wr_active = 0u; op_wa_err = FX_Z63_DEBUG_INTEGRITY;
            (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
            break;
        }
        memset(&wr_stat_out, 0, sizeof(wr_stat_out));
        wr_stat_out.size = fsz; wr_stat_out.exists = 1u; wr_stat_out.crc32 = fcrc;
        memcpy(wr_stat_out.sha256, fsha, 32u);
        (void)call_io(api, PENDING_WC_CLOSE_TMP, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        break;
    }
    case PENDING_DIAG_FACTS: {
        if (st || rep.bytes != sizeof(port_facts)) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        memcpy(&port_facts, rep.data, sizeof(port_facts));
        uint32_t n = diag_field(0u, "FDBG protocol=", port_facts.protocol);
        n = diag_field(n, "time_ms=", (uint32_t)api->time_ms);
        n = diag_field(n, "master_on=", port_facts.master_on);
        n = diag_field(n, "dev_mode=", port_facts.dev_mode);
        n = diag_field(n, "ptp_enabled=", port_facts.ptp_enabled);
        n = diag_field(n, "preimage_ok=", port_facts.preimage_ok);
        n = diag_field(n, "menu_attached=", port_facts.menu_attached);
        n = diag_field(n, "module_count=", port_facts.module_count);
        n = diag_field(n, "active_modules=", port_facts.reserved);
        n = diag_field(n, "card_mounted=", port_facts.card_mounted);
        n = diag_field(n, "power_ok=", port_facts.power_ok);
        n = diag_field(n, "log_count=", log_count);
        n = diag_field(n, "log_dropped=", log_dropped);
        wr_total = n;
        wr_check_mode = FX_Z63_DEBUG_FS_CHECK_SHA256 | FX_Z63_DEBUG_FS_CHECK_CRC32;
        wr_exp_crc = ~crc32_upd(0xffffffffu, op_buf, n);
        dbg_sha256_init(&wr_sha); dbg_sha256_update(&wr_sha, op_buf, n); dbg_sha256_final(&wr_sha, wr_exp_sha);
        tcopy(wr_target, sizeof(wr_target), "DIAG.TXT");
        make_tmp_83(wr_target, (uint32_t)api->time_ms, wr_tmp);
        (void)call_io(api, PENDING_DIAG_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_EXCLUSIVE, 0u, 0u, wr_tmp, slen(wr_tmp));
        break;
    }
    case PENDING_DIAG_OPEN:
        if (st || rep.bytes != 4u) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        wr_handle = get32(rep.data);
        (void)call_io(api, PENDING_DIAG_WRITE, FX_Z63_DBG_IO_FS_WRITE, wr_handle, 0u, 0u, op_buf, (uint32_t)wr_total);
        break;
    case PENDING_DIAG_WRITE:
        if (st || rep.bytes != 4u || get32(rep.data) != wr_total) {
            op_wa_err = st ? st : FX_Z63_DEBUG_INTEGRITY;
            (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        } else (void)call_io(api, PENDING_WC_DIGEST, FX_Z63_DBG_IO_FS_DIGEST_FD, wr_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_WC_CLOSE_TMP:
        wr_active = 0u;
        if (st) { finish_err(st); break; }
        memset(&install, 0, sizeof(install));
        tcopy(install.target, sizeof(install.target), wr_target);
        tcopy(install.source, sizeof(install.source), wr_tmp);
        memcpy(install.new_sha, wr_stat_out.sha256, 32u);
        inspect_target(api);
        break;
    case PENDING_BACKUP_MKDIR:
        if (st) finish_err(st);
        else scan_backups(api);
        break;
    case PENDING_SIDE_OPEN:
        if (st || rep.bytes != 4u) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        op_handle = get32(rep.data);
        (void)call_io(api, PENDING_SIDE_WRITE, FX_Z63_DBG_IO_FS_WRITE, op_handle, 0u, 0u, side_data, side_bytes);
        break;
    case PENDING_SIDE_WRITE:
        if (!st && rep.bytes == 4u && get32(rep.data) == side_bytes) {
            (void)call_io(api, PENDING_SIDE_VERIFY, FX_Z63_DBG_IO_FS_DIGEST_FD, op_handle, 0u, 0u, 0, 0u);
            break;
        }
        side_error = st ? st : FX_Z63_DEBUG_INTEGRITY;
        (void)call_io(api, PENDING_SIDE_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_SIDE_VERIFY:
        side_error = st;
        if (!st && (rep.bytes != 48u || get64(rep.data) != side_bytes ||
            get32(rep.data + 8u) != ~crc32_upd(0xffffffffu, side_data, side_bytes))) side_error = FX_Z63_DEBUG_INTEGRITY;
        (void)call_io(api, PENDING_SIDE_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_SIDE_CLOSE:
        if (side_error || st) { finish_err(side_error ? side_error : st); break; }
        memcpy(install.backup + 15u, ".BAK", 5u);
        install_verified(api);
        break;
    case PENDING_INSTALL: {
        if (st || rep.bytes != sizeof(wr_stat_out)) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        memcpy(&wr_stat_out, rep.data, sizeof(wr_stat_out));
        const char *op = job_opcode == FX_Z63_DEBUG_FS_DELETE ? "delete" :
                         job_opcode == FX_Z63_DEBUG_FS_ROLLBACK ? "rollback" :
                         job_opcode == FX_Z63_DEBUG_DIAG_DUMP ? "diag_dump" : "write_commit";
        build_audit_line((uint32_t)api->time_ms, op, install.target, st);
        (void)call_io(api, PENDING_WC_AUDIT_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_APPEND, 0u, 0u, "AUDIT.LOG", 9u);
        break;
    }
    case PENDING_WC_AUDIT_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            wr_audit_h = get32(rep.data);
            (void)call_io(api, PENDING_WC_AUDIT_WRITE, FX_Z63_DBG_IO_FS_WRITE, wr_audit_h, 0u, 0u, wr_audit_line, wr_audit_len);
        } else {
            log_push(2u, (uint32_t)api->time_ms, "audit open failed");
            finish_mutation();
        }
        break;
    case PENDING_WC_AUDIT_WRITE:
        if (st || rep.bytes != 4u || get32(rep.data) != wr_audit_len)
            log_push(2u, (uint32_t)api->time_ms, "audit write failed");
        (void)call_io(api, PENDING_WC_AUDIT_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_audit_h, 0u, 0u, 0, 0u);
        break;
    case PENDING_WC_AUDIT_CLOSE:
        if (st) log_push(2u, (uint32_t)api->time_ms, "audit close failed");
        finish_mutation();
        break;
    case PENDING_WA_CLOSE:
        wr_active = 0u;
        (void)call_io(api, PENDING_WA_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, wr_tmp, slen(wr_tmp));
        break;
    case PENDING_WA_UNLINK:
        if (op_wa_err) { uint32_t e = op_wa_err; op_wa_err = 0u; finish_err(e); }
        else if (st != FX_Z63_DEBUG_OK) finish_err(st);
        else {
            uint8_t out[16] = {0}; put32(out, wr_session); put32(out + 4u, active_max_chunk());
            put32(out + 12u, 1u); finish_ok(out, 16u);
        }
        break;
    case PENDING_FC_STAT:
    case PENDING_FC_BACKUP_STAT:
        if (st != FX_Z63_DEBUG_OK || rep.bytes != 16u) {
            finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break;
        }
        if (was == PENDING_FC_BACKUP_STAT) {
            if (get32(rep.data + 8u)) { finish_err(FX_Z63_DEBUG_DENIED); break; }
            /* A failed backup must never fall through to unlink. */
            (void)call_io(api, PENDING_FC_DONE, FX_Z63_DBG_IO_FS_RENAME, 12u, 0u, 0u,
                          "B_236BBD.FLGB_236BBD.BAK", 24u);
        } else if (!get32(rep.data + 8u)) {
            FxZ63DebugFlagResult res = {0}; finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
        } else if (op_fc_do_bak) {
            (void)call_io(api, PENDING_FC_BACKUP_STAT, FX_Z63_DBG_IO_FS_STAT, 0u, 0u, 0u, "B_236BBD.BAK", 12u);
        } else {
            (void)call_io(api, PENDING_FC_DONE, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        }
        break;
    case PENDING_FC_DONE: {
        if (st != FX_Z63_DEBUG_OK) { finish_err(st); break; }
        FxZ63DebugFlagResult res = {1u, op_fc_do_bak, 1u, 0u};
        finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
        break;
    }
    case PENDING_LIST: {
        if (st || rep.bytes < 8u) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        if (rc > DBG_RAW_DIR_PAGE || rt > 256u || el0_list_raw_cursor > rt || rc > rt - el0_list_raw_cursor ||
            (rc < DBG_RAW_DIR_PAGE && el0_list_raw_cursor + rc < rt) ||
            (rep.bytes != sizeof(FxZ63DebugRawDirPage) && rep.bytes != 8u + rc * 64u)) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); break;
        }
        for (uint32_t i = 0u; i < rc; ++i) {
            FxZ63DebugFsListEntry raw; memcpy(&raw, rep.data + 8u + i * 64u, sizeof(raw));
            raw.name[DBG_MAX_NAME - 1u] = '\0';
            uint32_t nl = slen(raw.name); if (!nl) continue;
            char rel[FX_Z63_DEBUG_FS_PATH_MAX];
            if (el0_list_dir_len) {
                if (el0_list_dir_len + 1u + nl >= DBG_MAX_NAME) continue;
                memcpy(rel, el0_list_dir, el0_list_dir_len); rel[el0_list_dir_len] = '/';
                memcpy(rel + el0_list_dir_len + 1u, raw.name, nl + 1u);
            } else memcpy(rel, raw.name, nl + 1u);
            if (!el0_list_in_backup && !el0_list_dir_len && !raw.flags && !valid_path(rel, nl, 0)) continue;
            if (el0_list_total >= el0_list_cursor && el0_list_count < FX_Z63_DEBUG_FS_LIST_PAGE) {
                FxZ63DebugFsListEntry *e = &el0_list_entries[el0_list_count++];
                memset(e, 0, sizeof(*e)); tcopy(e->name, sizeof(e->name), rel);
                e->size = raw.size; e->flags = raw.flags ? 1u : (el0_list_in_backup ? 2u : 0u);
            }
            ++el0_list_total;
        }
        el0_list_raw_cursor += rc;
        if (rc == DBG_RAW_DIR_PAGE && el0_list_raw_cursor < rt)
            (void)call_io(api, PENDING_LIST, FX_Z63_DBG_IO_FS_DIR, el0_list_raw_cursor, el0_list_dir_len, 0u, el0_list_dir, el0_list_dir_len);
        else {
            uint8_t out[8u + FX_Z63_DEBUG_FS_LIST_PAGE * sizeof(FxZ63DebugFsListEntry)];
            put32(out, el0_list_total); put32(out + 4u, el0_list_count);
            for (uint32_t i = 0u; i < el0_list_count; ++i)
                memcpy(out + 8u + i * sizeof(FxZ63DebugFsListEntry), &el0_list_entries[i], sizeof(FxZ63DebugFsListEntry));
            finish_ok(out, 8u + el0_list_count * (uint32_t)sizeof(FxZ63DebugFsListEntry));
        }
        break;
    }
    case PENDING_BK_DIR: {
        if (st == FX_Z63_DEBUG_NOT_FOUND && job_opcode == FX_Z63_DEBUG_FS_BACKUPS && !el0_bk_raw_cursor) {
            submit_bk_next(api); break;
        }
        if (st || rep.bytes < 8u) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        if (rc > DBG_RAW_DIR_PAGE || rt > 256u || el0_bk_raw_cursor > rt || rc > rt - el0_bk_raw_cursor ||
            (rc < DBG_RAW_DIR_PAGE && el0_bk_raw_cursor + rc < rt) ||
            (rep.bytes != sizeof(FxZ63DebugRawDirPage) && rep.bytes != 8u + rc * 64u)) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); break;
        }
        for (uint32_t i = 0u; i < rc; ++i) {
            FxZ63DebugFsListEntry raw; memcpy(&raw, rep.data + 8u + i * 64u, sizeof(raw));
            if (raw.flags) continue;
            raw.name[DBG_MAX_NAME - 1u] = '\0';
            uint32_t seq = 0u;
            if (!parse_bk_name(raw.name, slen(raw.name), &seq)) continue;
            if (seq > backup_max) backup_max = seq;
            if (!ci_eq(raw.name + 8u, ".BAK", 4u)) continue;
            if (el0_bk_item_count == DBG_BK_MAX) { finish_err(FX_Z63_DEBUG_NO_SPACE); break; }
            el0_bk_items[el0_bk_item_count].seq = seq;
            el0_bk_items[el0_bk_item_count++].size = raw.size;
        }
        if (job_need_commit) break;
        el0_bk_raw_cursor += rc;
        if (rc == DBG_RAW_DIR_PAGE && el0_bk_raw_cursor < rt)
            (void)call_io(api, PENDING_BK_DIR, FX_Z63_DBG_IO_FS_DIR, el0_bk_raw_cursor, 6u, 0u, "BACKUP", 6u);
        else if (job_opcode == FX_Z63_DEBUG_FS_BACKUPS || job_opcode == FX_Z63_DEBUG_FS_ROLLBACK) submit_bk_next(api);
        else write_sidecar(api);
        break;
    }
    case PENDING_BK_OPEN:
        if (st || rep.bytes != 4u) { finish_err(st ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        op_handle = get32(rep.data);
        (void)call_io(api, PENDING_BK_READ, FX_Z63_DBG_IO_FS_READ, op_handle, sizeof(side_data) + 1u, 0u, 0, 0u);
        break;
    case PENDING_BK_READ:
        side_error = st;
        if (!st && (rep.bytes >= sizeof(side_data) || !read_sidecar(rep.data, rep.bytes)))
            side_error = FX_Z63_DEBUG_INTEGRITY;
        (void)call_io(api, PENDING_BK_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_BK_CLOSE:
        if (side_error || st) { finish_err(side_error ? side_error : st); break; }
        ++el0_bk_idx; submit_bk_next(api);
        break;
    case PENDING_UI:
        if (rep.result == FX_OK) {
            if (ui_row <= UI_INFO) ui_revision[ui_row] = (uint32_t)rep.value[0];
            if (ui_row >= UI_INFO) { ui_row = UI_PAGE; ui_dirty = 0u; } else ++ui_row;
            next_ui_at = api->time_ms + 10u;
        } else if (rep.result == FX_CAPABILITY || rep.result == FX_EMPTY) {
            ui_ready = 0u; ui_unsupported = 1u; ui_dirty = 0u;
        } else next_ui_at = api->time_ms + 100u;
        if (trig_completed != trig_seq && (!ui_dirty || rep.result != FX_OK)) {
            trig_completed = trig_seq; trig_result = map_fx(rep.result);
        }
        break;
    case PENDING_EVENTS:
        if (rep.result == FX_OK && rep.bytes == sizeof(FxUiEvent)) {
            FxUiEvent ev; memcpy(&ev, rep.data, sizeof(ev));
            if (ev.event == FX_INPUT_ACTIVATE && ev.control <= UI_INFO && ev.reserved == ui_revision[ev.control]) {
                if (ev.control == UI_ENABLE && !enabled) ui_action = 1u;
                else if (ev.control == UI_DISABLE && enabled) ui_action = 2u;
            }
        }
        next_ui_at = api->time_ms + (api->time_ms < hot_until ? 250u : 30u);
        break;
    default: break;
    }
    if (job_active && job_need_commit && pending == PENDING_NONE) send_commit(api);
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    const uint32_t req = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (api->service_abi != FX_SERVICE_ABI || (api->capabilities & req) != req) return 2;
    if (client.pending) { handle_reply(api); return 0; }
    if (!binding) {
        if (api->time_ms < next_open_at) return 0;
        pending = PENDING_OPEN;
        if (fx_sdk_open(&client, api, DBG_BINDING, DBG_VERSION) != FX_OK) pending = PENDING_NONE;
        return 0;
    }
    if (job_active && job_need_commit) { send_commit(api); return 0; }
    if (ui_action) {
        memset(cache, 0, sizeof(cache));
        enabled = ui_action == 1u ? 1u : 0u;
        log_push(1u, (uint32_t)api->time_ms, enabled ? "USB debug enabled (WLM)" : "USB debug disabled (WLM)");
        ui_action = 0u; ui_dirty = 1u; ui_row = UI_PAGE; next_ui_at = api->time_ms;
        if (!enabled && wr_active) {
            wr_active = 0u;
            (void)call_io(api, PENDING_CACHE_CLOSE_IDLE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        }
        return 0;
    }
    if (!job_active && rd_cache_h && (!enabled || (uint32_t)api->time_ms - rd_cache_last_ms >= 2000u)) {
        uint32_t h = rd_cache_h; rd_cache_clear();
        (void)call_io(api, PENDING_CACHE_CLOSE_IDLE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        return 0;
    }
    if (ui_ready && !job_active && api->time_ms >= next_ui_at) {
        if (ui_dirty) { submit_ui(api); return 0; }
        pending = PENDING_EVENTS;
        if (fx_sdk_events(&client, api) != FX_OK) pending = PENDING_NONE;
    } else if (api->time_ms >= next_poll_at) send_next_poll(api);
    return 0;
}
