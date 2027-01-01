/* debug_bridge — EL0 FDBG v2 business plugin (Plan A thin-Port architecture).
 *
 * The Port provides ONLY thin privileged interfaces (camera.debug.control v2 /
 * ABI 2): PTP op-10 async mailbox, bulk DMA FD bridge, EL1 read-only regs &
 * DDR read, preimage-verified remote key/UI nav, gate policy enforcement, and
 * card I/O with writes jailed to <drive>:\FENESTRA\.
 *
 * This EL0 WLM owns ALL business logic:
 * - FDBG v2 / FDBR frame codec & request-id idempotency cache
 * - Log ring buffer (16 slots), trigger queue, volatile config[8], probe[256]
 * - Path policy (rejects .., BACKUP/, AUDIT.LOG writes, reserved names)
 * - card_fs operations: STAT (CRC32 + SHA-256), READ_CHUNK, WRITE_BEGIN/CHUNK/
 *   COMMIT/ABORT (8.3 temp file + hash check + atomic replace), DELETE,
 *   LIST, BACKUPS, AUDIT, DIAG_READ/DUMP, FLAG_CLEAR
 * - 32 KiB bulk fast path (CAPS + zero-copy FD bridge)
 * - Menu UI status & Enable/Disable toggle (default OFF after every boot). */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_memory.h"
/* Resolve the plugin's self-contained ABI contract first; Port's build_sdk_module.py
 * places <sdk>/include before -I plugin/include, which otherwise shadows this header. */
#include "../include/fenestra_debug_control.h"
#include "dbg_sha256.h"

#define DBG_BINDING FX_Z63_DEBUG_CONTROL_BINDING
#define DBG_VERSION FX_Z63_DEBUG_CONTROL_VERSION
#define DBG_HEADER FX_Z63_DEBUG_HEADER
#define DBG_FRAME_MAX FX_Z63_DEBUG_CONTROL_FRAME_MAX
#define DBG_RESPONSE_MAX FX_Z63_DEBUG_CONTROL_RESPONSE_MAX
#define DBG_RESPONSE_DATA_MAX (DBG_RESPONSE_MAX - DBG_HEADER)
#define DBG_MAX_DATA FX_Z63_DEBUG_MAX_DATA
#define DBG_MAX_NAME FX_Z63_DEBUG_FS_MAX_NAME
#define DBG_FS_BEGIN_BYTES 104u
#define DBG_PROBE_WRITE_MAX 64u
#define DBG_RAW_DIR_PAGE FX_Z63_DEBUG_RAW_DIR_PAGE
#define DBG_BK_MAX 32u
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
    PENDING_READ_CLOSE, PENDING_WB_MKDIR, PENDING_WB_OPEN, PENDING_WC_WRITE, PENDING_WC_DIGEST,
    PENDING_WC_CLOSE_TMP, PENDING_WC_RENAME, PENDING_AUD_RD_OPEN,
    PENDING_AUD_RD_READ, PENDING_AUD_RD_CLOSE, PENDING_AUD_WR_OPEN,
    PENDING_AUD_WR_WRITE, PENDING_AUD_WR_CLOSE, PENDING_AUD_RENAME,
    PENDING_WA_CLOSE, PENDING_WA_UNLINK, PENDING_DEL_STAT, PENDING_DEL_BK_DIR,
    PENDING_DEL_MKDIR, PENDING_DEL_SRC_OPEN, PENDING_DEL_BAK_OPEN,
    PENDING_DEL_COPY_READ, PENDING_DEL_COPY_WRITE, PENDING_DEL_SRC_CLOSE,
    PENDING_DEL_BAK_CLOSE, PENDING_DEL_TXT_OPEN, PENDING_DEL_TXT_WRITE,
    PENDING_DEL_TXT_CLOSE, PENDING_DEL_UNLINK, PENDING_DEL_FAIL_CLOSE_DST,
    PENDING_DEL_FAIL_CLOSE_SRC, PENDING_DEL_FAIL_UNLINK_TXT,
    PENDING_DEL_FAIL_UNLINK_BAK, PENDING_DD_OPEN, PENDING_DD_WRITE,
    PENDING_DD_CLOSE, PENDING_DD_RENAME, PENDING_FC_STAT, PENDING_FC_OPEN,
    PENDING_FC_READ, PENDING_FC_CLOSE, PENDING_FC_BAK_OPEN, PENDING_FC_BAK_WRITE,
    PENDING_FC_BAK_CLOSE, PENDING_FC_UNLINK, PENDING_UI, PENDING_EVENTS,
    PENDING_ACTION, PENDING_STATUS_FACTS, PENDING_STAT_DIR, PENDING_STAT_RAW,
    PENDING_M2_OPEN, PENDING_M2_REG, PENDING_M2_UPD, PENDING_M2_POLL,
    PENDING_SCREEN_READ, PENDING_SCREEN_DROP,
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
static uint32_t enabled, preimage_ok, menu_ready, no_service, manual_off, facts_valid;
static uint32_t ui_ready, ui_unsupported, ui_dirty, ui_row, ui_action;
static uint32_t ui_revision[UI_INFO + 1u];
static uint64_t m2_binding;
static uint32_t m2_ext_handle, m2_ext_done, m2_ext_dirty, m2_ext_poll_turn;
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
static uint32_t wr_active, wr_session, wr_handle, wr_crc, wr_nonce, wr_mkdir_pos;
static uint32_t wr_exp_crc, wr_check_mode, wr_bulk_used;
static uint64_t wr_total, wr_received;
static uint8_t wr_exp_sha[32];
static uint8_t wr_commit_sha[32];
static DbgSha256 wr_sha;
static char wr_target[DBG_MAX_NAME];
static char wr_tmp[FX_Z63_DEBUG_FS_PATH_MAX];
static FxZ63DebugFsStat wr_stat_out;
static char wr_audit_line[96];
static uint32_t wr_audit_len, wr_audit_h;
static uint8_t audit_buf[4096];
static uint32_t audit_len, audit_pos, audit_kind;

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
static uint32_t op_fc_existed, op_fc_backed, op_fc_do_bak, op_fc_bytes;
static uint32_t op_bulk_len, op_bulk_flag, op_io_cmd, op_wa_err;
static uint32_t del_src_h, del_dst_h, del_seq, del_max_seq, del_err;
static uint32_t del_bak_created, del_txt_created;

/* EL0 list/backups state. */
static char el0_list_dir[FX_Z63_DEBUG_FS_PATH_MAX];
static uint32_t el0_list_dir_len, el0_list_cursor, el0_list_raw_cursor;
static uint32_t stat_dir_cursor, stat_dir_total, stat_dir_found;
static char stat_dir_name[DBG_MAX_NAME];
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
    if (write && len == 9u && ci_eq(p, "AUDIT.LOG", 9u)) return 0;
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
    if (len != 12u || !ci_eq(name + 8u, ".BAK", 4u)) return 0;
    uint32_t seq = 0u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (name[i] < '0' || name[i] > '9') return 0;
        seq = seq * 10u + (uint32_t)(name[i] - '0');
    }
    if (!seq) return 0;
    *seq_out = seq;
    return 1;
}
static int protected_write_path(const char *p, uint32_t len) {
    if (len == 8u && (ci_eq(p, "GATE.CFG", 8u) || ci_eq(p, "GATE.NEW", 8u))) return 1;
    if (len >= 9u && ci_eq(p, "S_236BBD.", 9u)) return 1;
    return 0;
}
static void encode_bk_path(uint32_t seq, const char *ext, char out[20]) {
    memcpy(out, "BACKUP/", 7u);
    for (int i = 7; i >= 0; --i) { out[7u + (uint32_t)i] = (char)('0' + (seq % 10u)); seq /= 10u; }
    memcpy(out + 15u, ext, 5u);
}
static void encode_bk_txt(uint32_t seq, char out[20]) {
    encode_bk_path(seq, ".TXT", out);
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
    cache_store(job_frame, job_frame_bytes, response_frame, response_bytes);
    job_need_commit = 1u;
}
static void finish_err(uint32_t st) {
    response_bytes = make_resp(response_frame, job_opcode, job_echoed_id, st, 0, 0u);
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
    if (r != FX_OK) pending = PENDING_NONE;
    return r;
}
static void start_bulk_read(const FxServiceModule *api, uint32_t handle) {
    /* The v2 chunk response has a 32-bit total. Never report a wrapped length. */
    if (job_opcode == FX_Z63_DEBUG_MEDIA_READ_CHUNK && (!rd_cache_size_valid || rd_cache_size > UINT32_MAX)) {
        finish_err(rd_cache_size_valid ? FX_Z63_DEBUG_BOUNDS : FX_Z63_DEBUG_NOT_READY);
        return;
    }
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
static void start_screen_read(const FxServiceModule *api, uint32_t offset,
                              uint32_t length, uint32_t token) {
    FxZ63DebugBulkFd b;
    memset(&b, 0, sizeof(b));
    b.session = job_session; b.generation = job_generation; b.request_id = job_request_id;
    b.handle = token; b.offset = (uint64_t)offset; b.length = length;
    b.opcode = FX_Z63_DBG_IO_SCREEN_READ_COMMIT;
    b.echoed_id = job_echoed_id; b.status = job_opcode;
    pending = PENDING_SCREEN_READ;
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_SCREEN_READ_COMMIT,
                        0u, &b, (uint32_t)sizeof(b)) != FX_OK) {
        pending = PENDING_NONE;
        finish_err(FX_Z63_DEBUG_BUSY);
    }
}
static void drop_screen_request(const FxServiceModule *api) {
    FxZ63DebugControlPtpDrop dr;
    memset(&dr, 0, sizeof(dr));
    dr.session = job_session; dr.generation = job_generation; dr.request_id = job_request_id;
    pending = PENDING_SCREEN_DROP;
    if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, FX_Z63_DBG_IO_PTP_DROP,
                        0u, &dr, (uint32_t)sizeof(dr)) != FX_OK) {
        pending = PENDING_NONE;
        job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
        next_poll_at = api->time_ms;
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
static void refresh_enabled(void) {
    uint32_t next = facts_valid && !manual_off && port_facts.attached && port_facts.master_on &&
                    port_facts.ptp_enabled && port_facts.preimage_ok;
    if (enabled != next) m2_ext_dirty = ui_dirty = 1u;
    enabled = next;
}
static void fill_status_reply(uint8_t out[56]) {
    uint32_t write_ok = (port_facts.attached && port_facts.master_on &&
                         port_facts.ptp_enabled && port_facts.card_mounted &&
                         port_facts.power_ok) ? 1u : 0u;
    put32(out + 0, FX_Z63_DEBUG_PROTOCOL_VERSION); put32(out + 4, 0u);
    put32(out + 8, write_ok); put32(out + 12, enabled);
    put32(out + 16, port_facts.attached); put32(out + 20, port_facts.module_count);
    put32(out + 24, port_facts.module_count); put32(out + 28, log_count);
    put32(out + 32, log_dropped); put32(out + 36, trig_seq);
    put32(out + 40, trig_completed); put32(out + 44, trig_result);
    put32(out + 48, menu_ready); put32(out + 52, preimage_ok);
}

static void copy_u16_dbg(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}
static void submit_m2_reg(const FxServiceModule *api) {
    static FxZ63Menu2Row row;
    memset(&row, 0, sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    tcopy(row.id, FX_Z63_MENU2_ID_BYTES, "dbgbridge.gate");
    row.place = FX_Z63_MENU_PLACE_CAT_DEBUG;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = 10;
    copy_u16_dbg(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, u"调试桥");
    copy_u16_dbg(row.title_en, FX_Z63_MENU2_TEXT_UTF16, u"Debug bridge");
    copy_u16_dbg(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"通过 USB 连接电脑读写扩展文件与日志。");
    copy_u16_dbg(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"USB debug & card file bridge.");
    row.value = enabled ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    pending = PENDING_M2_REG;
    if (fx_sdk_z63_menu2_register(&client, api, m2_binding, &row) != FX_OK) {
        pending = PENDING_NONE;
        m2_ext_done = 1u;
    }
}
static void submit_m2_upd(const FxServiceModule *api) {
    static FxZ63Menu2Update upd;
    memset(&upd, 0, sizeof(upd));
    upd.handle = m2_ext_handle;
    upd.value = enabled ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = 1u;
    pending = PENDING_M2_UPD;
    if (fx_sdk_z63_menu2_update(&client, api, m2_binding, &upd) != FX_OK) {
        pending = PENDING_NONE;
        m2_ext_dirty = 0u;
    }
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
        tcopy(ctl.text, sizeof(ctl.text), no_service ? "Needs Port debug service v2" :
              enabled ? "Enabled (EL0 WLM)" : "Disabled (default OFF)");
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

static int wb_next_mkdir(const FxServiceModule *api) {
    for (uint32_t i = wr_mkdir_pos; wr_target[i]; ++i) {
        if (wr_target[i] == '/') {
            wr_mkdir_pos = i + 1u;
            (void)call_io(api, PENDING_WB_MKDIR, FX_Z63_DBG_IO_FS_MKDIR,
                          0u, 0u, 0u, wr_target, i);
            return 1;
        }
    }
    return 0;
}

/* --- Dispatch FDBG v2 opcodes inside EL0 WLM --- */
static void dispatch_job_inner(const FxServiceModule *api, uint32_t req_reserved, int skip_cache_check) {
    if (job_frame_bytes < DBG_HEADER) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
    job_opcode = get16(job_frame + 6); job_echoed_id = get32(job_frame + 8);
    if (get32(job_frame) != 0x47424446u || get16(job_frame + 4) != FX_Z63_DEBUG_PROTOCOL_VERSION ||
        !job_echoed_id || get32(job_frame + 28) != 0u) {
        finish_err(FX_Z63_DEBUG_INTEGRITY); return;
    }
    hot_until = api->time_ms + 5000u;
    uint32_t arg0 = get32(job_frame + 12), arg1 = get32(job_frame + 24);
    uint64_t addr = get64(job_frame + 16);
    const uint8_t *pl = job_frame + DBG_HEADER;
    uint32_t plen = job_frame_bytes - DBG_HEADER;

    /* Bulk write path (request frame > 544 B sets FLAG_BULK). */
    if (job_opcode == FX_Z63_DEBUG_SCREENSHOT && req_reserved) {
        finish_err(FX_Z63_DEBUG_ARGUMENT); return;
    }
    if ((req_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK) && job_opcode == FX_Z63_DEBUG_FS_WRITE_CHUNK) {
        if (!wr_active || !arg1 || arg1 > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) {
            finish_err(wr_active ? FX_Z63_DEBUG_ARGUMENT : FX_Z63_DEBUG_STALE); return;
        }
        if (wr_received + arg1 > wr_total) { finish_err(FX_Z63_DEBUG_BOUNDS); return; }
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
    if ((req_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK) &&
        job_opcode != FX_Z63_DEBUG_FS_READ_CHUNK && job_opcode != FX_Z63_DEBUG_MEDIA_READ_CHUNK &&
        job_opcode != FX_Z63_DEBUG_FS_AUDIT &&
        job_opcode != FX_Z63_DEBUG_DIAG_READ) {
        finish_err(FX_Z63_DEBUG_UNSUPPORTED); return;
    }

    if (!(req_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK)) {
        int conflict = 0;
        const FxDbgCacheEntry *hit = cache_lookup(job_frame, job_frame_bytes, &conflict);
        if (hit) {
            response_bytes = hit->response_bytes;
            memcpy(response_frame, hit->response, response_bytes);
            job_need_commit = 1u; return;
        }
        if (conflict) { finish_err(FX_Z63_DEBUG_INTEGRITY); return; }
    }

    /* The leading slash exists only on the private Port interface. */
    if (job_opcode == FX_Z63_DEBUG_MEDIA_LIST) {
        if (addr || arg0 == UINT32_MAX || plen != arg1 || (plen && !valid_path((const char *)pl, plen, 0))) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        op_path[0] = '/';
        if (plen) memcpy(op_path + 1, pl, plen);
        if (call_io(api, PENDING_IO, FX_Z63_DBG_IO_FS_DIR, arg0, plen + 1u, 0u,
                    op_path, plen + 1u) != FX_OK) finish_err(FX_Z63_DEBUG_BUSY);
        return;
    }

    /* Fast path for reads: use zero-copy BULK_READ_FD_COMMIT whenever bulk buffers
     * are negotiated (even when request frame <= 544 B, which leaves FLAG_BULK = 0!). */
    uint32_t media = job_opcode == FX_Z63_DEBUG_MEDIA_READ_CHUNK;
    if (media || job_opcode == FX_Z63_DEBUG_FS_READ_CHUNK || job_opcode == FX_Z63_DEBUG_FS_AUDIT ||
        job_opcode == FX_Z63_DEBUG_DIAG_READ) {
        uint32_t want = 0u;
        if (media || job_opcode == FX_Z63_DEBUG_FS_READ_CHUNK) {
            if (!plen || plen != arg1 || plen >= DBG_MAX_NAME || !valid_path((const char *)pl, plen, 0)) {
                finish_err(FX_Z63_DEBUG_DENIED); return;
            }
            if (media && (!arg0 || arg0 > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX || addr > UINT32_MAX)) {
                finish_err(FX_Z63_DEBUG_BOUNDS); return;
            }
            if (media) op_path[0] = '/';
            memcpy(op_path + media, pl, plen); op_path[plen + media] = '\0';
            want = arg0; op_bulk_flag = 1u;
        } else {
            tcopy(op_path, sizeof(op_path), job_opcode == FX_Z63_DEBUG_FS_AUDIT ? "AUDIT.LOG" : "DIAG.TXT");
            want = arg1 ? arg1 : FX_Z63_DEBUG_RAW_IO_MAX; op_bulk_flag = 0u;
        }
        int use_bulk = (req_reserved & FX_Z63_DEBUG_CONTROL_FLAG_BULK) ||
                       (port_facts.bulk_payload_cap >= 1024u && want <= FX_Z63_DEBUG_FS_BULK_CHUNK_MAX);
        if (use_bulk && want > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) want = FX_Z63_DEBUG_FS_BULK_CHUNK_MAX;
        if (!use_bulk && want > FX_Z63_DEBUG_RAW_IO_MAX) want = FX_Z63_DEBUG_RAW_IO_MAX;
        op_offset = addr; op_bulk_len = want; op_want = want;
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

    /* Release cached read handle before any other op that opens/mutates card files. */
    if (!skip_cache_check && rd_cache_h &&
        (job_opcode == FX_Z63_DEBUG_FS_STAT || job_opcode == FX_Z63_DEBUG_FS_WRITE_BEGIN ||
         job_opcode == FX_Z63_DEBUG_FS_DELETE || job_opcode == FX_Z63_DEBUG_DIAG_DUMP ||
         job_opcode == FX_Z63_DEBUG_FLAG_CLEAR || job_opcode == FX_Z63_DEBUG_FS_BACKUPS)) {
        uint32_t h = rd_cache_h; rd_cache_clear();
        (void)call_io(api, PENDING_CACHE_CLOSE_REPLAY, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        return;
    }

    /* 100% local EL0 operations (zero Port calls). */
    if (job_opcode == FX_Z63_DEBUG_WRITE_MEMORY) { finish_err(FX_Z63_DEBUG_DENIED); return; }
    if (job_opcode == FX_Z63_DEBUG_LOGS) {
        uint32_t after = arg0, want = arg1 ? arg1 : 8u;
        if (want > 8u) want = 8u;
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
        if (arg0 != FX_Z63_DEBUG_TRIGGER_SELFTEST && arg0 != FX_Z63_DEBUG_TRIGGER_UI_REFRESH) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        if (!enabled) { finish_err(FX_Z63_DEBUG_NOT_READY); return; }
        trig_seq = trig_seq + 1u ? trig_seq + 1u : 1u;
        trig_completed = trig_seq; trig_result = 0u;
        uint8_t out[8]; put32(out, trig_seq); put32(out + 4u, arg0);
        finish_ok(out, 8u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_CONFIG_GET || job_opcode == FX_Z63_DEBUG_CONFIG_SET) {
        if (arg0 >= FX_Z63_DEBUG_CONFIG_SLOTS) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (job_opcode == FX_Z63_DEBUG_CONFIG_SET) cfg_slots[arg0] = arg1;
        uint8_t out[8]; put32(out, arg0); put32(out + 4u, cfg_slots[arg0]);
        finish_ok(out, 8u); return;
    }
    if (job_opcode == FX_Z63_DEBUG_PROBE_WRITE) {
        if (plen != arg1 || !plen || plen > DBG_PROBE_WRITE_MAX || arg0 + plen > FX_Z63_DEBUG_PROBE_BYTES) {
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
    if (job_opcode == FX_Z63_DEBUG_REMOTE_TOGGLE) { finish_err(FX_Z63_DEBUG_UNSUPPORTED); return; }

    /* Direct 1-call pass-throughs to thin Port privileged primitives. */
    if (job_opcode == FX_Z63_DEBUG_STATUS || job_opcode == FX_Z63_DEBUG_REMOTE_TEST) {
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
    if (job_opcode == FX_Z63_DEBUG_SCREENSHOT) {
        if (plen) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (!arg0 && !arg1 && !addr) {
            (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0u, 0u, 0u, 0, 0u);
            return;
        }
        if (!arg1 || arg1 > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX || !addr || (addr >> 32)) {
            finish_err(FX_Z63_DEBUG_ARGUMENT); return;
        }
        start_screen_read(api, arg0, arg1, (uint32_t)addr);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_UI_TAP) {
        (void)call_io(api, PENDING_IO, FX_Z63_DBG_IO_UI_TAP, arg0, arg1, addr, 0, 0u); return;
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
        (void)call_io(api, PENDING_STAT_RAW, FX_Z63_DBG_IO_FS_STAT, 0u, 0u, 0u, op_path, plen);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_BEGIN) {
        if (plen != arg1 || plen != DBG_FS_BEGIN_BYTES) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (wr_active) { finish_err(FX_Z63_DEBUG_BUSY); return; }
        FxZ63DebugFsBegin bg;
        memcpy(&bg, pl, sizeof(bg));
        if (!bg.name_len || bg.name_len >= DBG_MAX_NAME || !valid_path(bg.name, bg.name_len, 1)) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        if (bg.total_bytes > FX_Z63_DEBUG_FS_MAX_FILE_BYTES) { finish_err(FX_Z63_DEBUG_NO_SPACE); return; }
        memcpy(wr_target, bg.name, bg.name_len); wr_target[bg.name_len] = '\0';
        wr_total = bg.total_bytes; wr_received = 0u;
        wr_exp_crc = bg.crc32; wr_check_mode = bg.check_mode; wr_bulk_used = 0u;
        memcpy(wr_exp_sha, bg.sha256, 32u); wr_crc = 0xffffffffu; dbg_sha256_init(&wr_sha);
        make_tmp_83(wr_target, (uint32_t)api->time_ms, wr_tmp);
        wr_mkdir_pos = 0u;
        if (!wb_next_mkdir(api))
            (void)call_io(api, PENDING_WB_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, wr_tmp, slen(wr_tmp));
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_CHUNK) {
        if (!wr_active) { finish_err(FX_Z63_DEBUG_STALE); return; }
        if (!plen || plen != arg1 || plen > FX_Z63_DEBUG_RAW_IO_MAX) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (wr_received + plen > wr_total) { finish_err(FX_Z63_DEBUG_BOUNDS); return; }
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
        memcpy(wr_commit_sha, plen == 32u ? pl : wr_exp_sha, 32u);
        if (wr_bulk_used) {
            (void)call_io(api, PENDING_WC_DIGEST, FX_Z63_DBG_IO_FS_DIGEST_FD, wr_handle, 0u, 0u, 0, 0u);
            return;
        }
        uint8_t digest[32]; dbg_sha256_final(&wr_sha, digest);
        uint32_t fcrc = ~wr_crc;
        if ((wr_check_mode & FX_Z63_DEBUG_FS_CHECK_CRC32) && fcrc != wr_exp_crc) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); return;
        }
        if ((wr_check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) && memcmp(digest, wr_commit_sha, 32u) != 0) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); return;
        }
        memset(&wr_stat_out, 0, sizeof(wr_stat_out));
        wr_stat_out.size = wr_total; wr_stat_out.exists = 1u; wr_stat_out.crc32 = fcrc;
        memcpy(wr_stat_out.sha256, digest, 32u);
        (void)call_io(api, PENDING_WC_CLOSE_TMP, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_WRITE_ABORT) {
        if (!wr_active) { finish_ok(0, 0u); return; }
        op_wa_err = 0u;
        (void)call_io(api, PENDING_WA_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, wr_handle, 0u, 0u, 0, 0u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_DELETE) {
        if (!plen || plen != arg1 || plen >= DBG_MAX_NAME || !valid_path((const char *)pl, plen, 1) ||
            protected_write_path((const char *)pl, plen)) {
            finish_err(FX_Z63_DEBUG_DENIED); return;
        }
        if (wr_active) { finish_err(FX_Z63_DEBUG_BUSY); return; }
        memcpy(op_path, pl, plen); op_path[plen] = '\0';
        del_src_h = del_dst_h = del_seq = del_max_seq = del_err = 0u;
        del_bak_created = del_txt_created = 0u;
        el0_bk_raw_cursor = 0u;
        (void)call_io(api, PENDING_DEL_STAT, FX_Z63_DBG_IO_FS_STAT, 0u, 0u, 0u, op_path, plen);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_DIAG_DUMP) {
        static const char msg[] = "FENESTRA_DIAG v2 (WLM)\n";
        op_fc_bytes = (uint32_t)(sizeof(msg) - 1u);
        memcpy(op_buf, msg, op_fc_bytes);
        (void)call_io(api, PENDING_DD_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, "DIAG.NEW", 8u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FLAG_CLEAR) {
        op_fc_existed = 0u; op_fc_backed = 0u; op_fc_do_bak = (arg0 & FX_Z63_DEBUG_FLAG_CLEAR_BACKUP) ? 1u : 0u;
        op_fc_bytes = 0u;
        (void)call_io(api, PENDING_FC_STAT, FX_Z63_DBG_IO_FS_STAT, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        return;
    }
    if (job_opcode == FX_Z63_DEBUG_FS_LIST) {
        if (plen != arg1 || arg1 >= DBG_MAX_NAME) { finish_err(FX_Z63_DEBUG_ARGUMENT); return; }
        if (plen && !valid_path((const char *)pl, plen, 0)) { finish_err(FX_Z63_DEBUG_DENIED); return; }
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
        el0_bk_cursor = arg0; el0_bk_raw_cursor = 0u; el0_bk_item_count = 0u;
        el0_bk_idx = 0u; el0_bk_total = 0u; el0_bk_out_count = 0u;
        (void)call_io(api, PENDING_BK_DIR, FX_Z63_DBG_IO_FS_DIR, 0u, 6u, 0u, "BACKUP", 6u);
        return;
    }
    finish_err(FX_Z63_DEBUG_UNSUPPORTED);
}

static void del_fail_step(const FxServiceModule *api) {
    char p[20];
    if (del_dst_h) {
        uint32_t h = del_dst_h; del_dst_h = 0u;
        (void)call_io(api, PENDING_DEL_FAIL_CLOSE_DST, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
    } else if (del_src_h) {
        uint32_t h = del_src_h; del_src_h = 0u;
        (void)call_io(api, PENDING_DEL_FAIL_CLOSE_SRC, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
    } else if (del_txt_created) {
        del_txt_created = 0u; encode_bk_path(del_seq, ".TXT", p);
        (void)call_io(api, PENDING_DEL_FAIL_UNLINK_TXT, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, p, 19u);
    } else if (del_bak_created) {
        del_bak_created = 0u; encode_bk_path(del_seq, ".BAK", p);
        (void)call_io(api, PENDING_DEL_FAIL_UNLINK_BAK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, p, 19u);
    } else {
        uint32_t e = del_err ? del_err : FX_Z63_DEBUG_NOT_READY;
        del_err = 0u;
        finish_err(e);
    }
}

static void del_fail(const FxServiceModule *api, uint32_t err) {
    del_err = err ? err : FX_Z63_DEBUG_NOT_READY;
    del_fail_step(api);
}

static void reset_transfer(void) {
    facts_valid = 0u;
    if (enabled) m2_ext_dirty = ui_dirty = 1u;
    enabled = 0u;
    wr_active = wr_handle = wr_mkdir_pos = job_active = job_need_commit = response_bytes = 0u;
    del_src_h = del_dst_h = del_seq = del_max_seq = del_err = 0u;
    del_bak_created = del_txt_created = 0u;
    audit_len = audit_pos = audit_kind = wr_audit_h = 0u;
    rd_cache_clear();
    memset(cache, 0, sizeof(cache));
}

/* Atomic read-append-write-rename avoids relying on Z6III DBG_OPEN_WRITE append flags. */
static void audit_finish(void) {
    uint32_t kind = audit_kind;
    audit_kind = audit_len = audit_pos = wr_audit_h = 0u;
    if (kind == 1u) {
        finish_ok((const uint8_t *)&wr_stat_out, (uint32_t)sizeof(wr_stat_out));
    } else if (kind == 2u) {
        FxZ63DebugFlagResult res = {1u, 1u, 1u, 0u};
        finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
    }
}

static void audit_begin_write(const FxServiceModule *api) {
    uint32_t skip = 0u;
    if (audit_pos) {
        while (skip < audit_len && audit_buf[skip] != '\n') ++skip;
        skip = skip < audit_len ? skip + 1u : audit_len;
    }
    if (skip) {
        audit_len -= skip;
        if (audit_len) memmove(audit_buf, audit_buf + skip, audit_len);
    }
    if (audit_len + wr_audit_len > sizeof(audit_buf)) { audit_finish(); return; }
    memcpy(audit_buf + audit_len, wr_audit_line, wr_audit_len);
    audit_len += wr_audit_len;
    audit_pos = 0u;
    if (call_io(api, PENDING_AUD_WR_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u,
                "AUDIT.NEW", 9u) != FX_OK)
        audit_finish();
}

static void audit_write_next(const FxServiceModule *api) {
    if (audit_pos >= audit_len) {
        uint32_t h = wr_audit_h; wr_audit_h = 0u;
        if (call_io(api, PENDING_AUD_WR_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
            audit_finish();
        return;
    }
    uint32_t rem = audit_len - audit_pos;
    uint32_t n = rem > FX_Z63_DEBUG_RAW_IO_MAX ? FX_Z63_DEBUG_RAW_IO_MAX : rem;
    op_actual = n;
    if (call_io(api, PENDING_AUD_WR_WRITE, FX_Z63_DBG_IO_FS_WRITE, wr_audit_h, 0u, 0u,
                audit_buf + audit_pos, n) != FX_OK) {
        uint32_t h = wr_audit_h; wr_audit_h = 0u;
        audit_pos = UINT32_MAX;
        if (call_io(api, PENDING_AUD_WR_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
            audit_finish();
    }
}

static void audit_start(const FxServiceModule *api, uint32_t kind) {
    audit_kind = kind; audit_len = 0u; audit_pos = 0u; wr_audit_h = 0u;
    if (!wr_audit_len || wr_audit_len > sizeof(audit_buf)) { audit_finish(); return; }
    if (call_io(api, PENDING_AUD_RD_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u,
                "AUDIT.LOG", 9u) != FX_OK)
        audit_finish();
}

static void dispatch_job(const FxServiceModule *api, const FxZ63DebugControlPtpRequest *req) {
    if (job_session != req->session)
        reset_transfer();
    job_session = req->session; job_generation = req->generation; job_request_id = req->request_id;
    job_reserved = req->reserved;
    job_frame_bytes = req->frame_bytes <= DBG_FRAME_MAX ? req->frame_bytes : 0u;
    job_opcode = 0u; job_echoed_id = 0u; job_active = 1u; job_need_commit = 0u;
    if (job_frame_bytes) memcpy(job_frame, req->frame, job_frame_bytes);
    dispatch_job_inner(api, job_reserved, 0);
}

static void submit_bk_next(const FxServiceModule *api) {
    if (el0_bk_idx >= el0_bk_item_count) {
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
    FxResult taken = fx_sdk_take(&client, api, &rep);
    if (taken == FX_BUSY) return;
    if (taken != FX_OK) {
        client.pending = pending = 0u;
        reset_transfer();
        binding = enabled = ui_action = 0u;
        next_open_at = api->time_ms + 1000u;
        return;
    }
    uint32_t was = pending; pending = PENDING_NONE;
    uint32_t st = rep.result == FX_OK ? (uint32_t)rep.value[0] : map_fx(rep.result);
    if (rep.result == FX_STATE && (was == PENDING_NEXT || job_active)) {
        reset_transfer();
        if (enabled) m2_ext_dirty = ui_dirty = 1u;
        enabled = ui_action = 0u;
        next_poll_at = api->time_ms + 500u;
        return;
    }
    if (rep.result == FX_STALE && was != PENDING_OPEN) {
        reset_transfer(); binding = enabled = ui_action = 0u; next_open_at = api->time_ms + 500u; return;
    }
    switch (was) {
    case PENDING_OPEN:
        if (rep.result == FX_OK && rep.value[0] && rep.value[1] == FX_BIND_DEVICE && rep.value[2] == FX_CALL_DEVICE) {
            binding = rep.value[0];
            (void)call_io(api, PENDING_FACTS, FX_Z63_DBG_IO_STATUS, 0u, 0u, 0u, 0, 0u);
        } else if (rep.result == FX_CAPABILITY) {
            /* The Port's binding version is fixed for this session. */
            no_service = 1u;
            ui_row = UI_PAGE;
            ui_dirty = 1u;
        } else { binding = 0u; next_open_at = api->time_ms + 1000u; }
        break;
    case PENDING_FACTS:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == sizeof(port_facts)) {
            memcpy(&port_facts, rep.data, sizeof(port_facts));
            facts_valid = 1u;
            preimage_ok = port_facts.preimage_ok; menu_ready = port_facts.menu_attached;
            refresh_enabled();
            log_push(1u, (uint32_t)api->time_ms,
                     enabled ? "debug_bridge WLM ready; USB active" : "debug_bridge WLM ready; standby");
            if (!ui_unsupported) { ui_ready = 1u; ui_row = UI_PAGE; ui_dirty = 1u; next_ui_at = api->time_ms; }
        }
        break;
    case PENDING_STATUS_FACTS:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == sizeof(port_facts)) {
            memcpy(&port_facts, rep.data, sizeof(port_facts));
            facts_valid = 1u;
            preimage_ok = port_facts.preimage_ok; menu_ready = port_facts.menu_attached;
            refresh_enabled();
            if (job_opcode == FX_Z63_DEBUG_REMOTE_TEST) {
                uint8_t out[8]; put32(out, port_facts.module_count); put32(out + 4u, preimage_ok);
                finish_ok(out, 8u);
            } else { uint8_t out[56]; fill_status_reply(out); finish_ok(out, 56u); }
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
    case PENDING_CACHE_CLOSE_REPLAY:
        dispatch_job_inner(api, job_reserved, 1);
        break;
    case PENDING_CACHE_CLOSE_IDLE:
        break;
    case PENDING_IO:
        if (st == FX_Z63_DEBUG_OK) {
            if (job_opcode == FX_Z63_DEBUG_MEDIA_LIST) {
                if (rep.bytes < 8u) { finish_err(FX_Z63_DEBUG_INTEGRITY); break; }
                uint32_t next = get32(rep.data), count = get32(rep.data + 4u);
                if (count > FX_Z63_DEBUG_FS_LIST_PAGE || rep.bytes != 8u + 64u * count ||
                    next <= get32(job_frame + 12)) {
                    finish_err(FX_Z63_DEBUG_INTEGRITY); break;
                }
            } else if (op_io_cmd == FX_Z63_DBG_IO_PTP_CAPS && rep.bytes == 16u) {
                port_facts.negotiated_chunk = get32(rep.data);
                port_facts.bulk_payload_cap = get32(rep.data + 4u);
            } else if (op_io_cmd == FX_Z63_DBG_IO_UI_STATE && rep.bytes == 40u) {
                finish_ok(rep.data, 40u); break;
            } else if (op_io_cmd == FX_Z63_DBG_IO_SCREEN_CAPTURE) {
                if (rep.bytes == 24u) finish_ok(rep.data, 24u);
                else finish_err(FX_Z63_DEBUG_INTEGRITY);
                break;
            }
            finish_ok(rep.data, rep.bytes);
        } else finish_err(st);
        break;
    case PENDING_SCREEN_READ:
        if (rep.result == FX_OK && (uint32_t)rep.value[1] == (uint32_t)DBG_PTP_OK) {
            if (st == FX_Z63_DEBUG_OK) {
                /* Port already committed FDBR bulk success; never commit twice. */
                job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
                next_poll_at = api->time_ms;
                if (binding) {
                    hot_until = api->time_ms + 5000u;
                    send_next_poll(api);
                }
            } else {
                /* Port rejected before PTP commit; send a normal WLM error reply. */
                finish_err(st);
            }
        } else if (rep.result == FX_OK) {
            /* Port attempted PTP commit and failed (value[1] != FX_PTP_OK): drop safely. */
            drop_screen_request(api);
        } else {
            /* Service call failed before Port dispatch (no PTP commit ran). */
            finish_err(st);
        }
        break;
    case PENDING_SCREEN_DROP:
        job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
        next_poll_at = api->time_ms;
        if (binding) {
            hot_until = api->time_ms + 5000u;
            send_next_poll(api);
        }
        break;
    case PENDING_COMMIT:
        job_active = 0u; job_need_commit = 0u; response_bytes = 0u;
        next_poll_at = api->time_ms;
        if (binding) {
            hot_until = api->time_ms + 5000u;
            send_next_poll(api);
        }
        break;
    case PENDING_BULK_COMMIT:
        if (st == FX_Z63_DEBUG_STALE || st == FX_Z63_DEBUG_NOT_READY) {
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
            send_next_poll(api);
        }
        break;
    case PENDING_BULK_WRITE:
        if (st == FX_Z63_DEBUG_OK) {
            wr_received += op_bulk_len;
            uint8_t out[16]; put32(out, wr_session); put32(out + 4u, (uint32_t)wr_received); put64(out + 8u, wr_received);
            finish_ok(out, 16u);
        } else finish_err(st);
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
    case PENDING_STAT_RAW: {
        if (st != FX_Z63_DEBUG_OK || rep.bytes != 16u) { finish_err(st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_NOT_READY); break; }
        if (get32(rep.data + 8u)) {
            op_total = get64(rep.data);
            (void)call_io(api, PENDING_STAT_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, op_path, slen(op_path));
            break;
        }
        const char *slash = 0;
        for (const char *q = op_path; *q; ++q) if (*q == '/') slash = q;
        memset(stat_dir_name, 0, sizeof(stat_dir_name));
        if (slash) {
            uint32_t plen_p = (uint32_t)(slash - op_path);
            memcpy(stat_dir_name, slash + 1, slen(slash + 1) + 1u);
            op_path[plen_p] = '\0';
        } else {
            tcopy(stat_dir_name, sizeof(stat_dir_name), op_path);
            op_path[0] = '\0';
        }
        stat_dir_cursor = stat_dir_total = stat_dir_found = 0u;
        (void)call_io(api, PENDING_STAT_DIR, FX_Z63_DBG_IO_FS_DIR, 0u, slen(op_path), 0u, op_path, slen(op_path));
        break;
    }
    case PENDING_STAT_DIR: {
        if (st != FX_Z63_DEBUG_OK || rep.bytes < 8u) {
            uint8_t out[56]; memset(out, 0, sizeof(out)); finish_ok(out, 56u); break;
        }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        if (rc > DBG_RAW_DIR_PAGE || rep.bytes != 8u + rc * 64u || stat_dir_cursor + rc > rt) {
            finish_err(FX_Z63_DEBUG_INTEGRITY); break;
        }
        for (uint32_t i = 0u; i < rc && !stat_dir_found; ++i) {
            FxZ63DebugFsListEntry e; memcpy(&e, rep.data + 8u + i * 64u, sizeof(e));
            e.name[DBG_MAX_NAME - 1u] = '\0';
            if (e.flags & 1u) {
                uint32_t nl = slen(e.name);
                int match = (nl == slen(stat_dir_name) && ci_eq(e.name, stat_dir_name, nl));
                const char *last_slash = 0;
                for (const char *q = e.name; *q; ++q) if (*q == '/') last_slash = q;
                if (!match && last_slash && ci_eq(last_slash + 1, stat_dir_name, slen(stat_dir_name)) &&
                    (uint32_t)(last_slash + 1 - e.name) + slen(stat_dir_name) == nl) match = 1;
                if (match) stat_dir_found = 1u;
            }
        }
        stat_dir_cursor += rc;
        if (!stat_dir_found && rc == DBG_RAW_DIR_PAGE && stat_dir_cursor < rt) {
            (void)call_io(api, PENDING_STAT_DIR, FX_Z63_DBG_IO_FS_DIR, stat_dir_cursor, slen(op_path), 0u, op_path, slen(op_path));
        } else {
            uint8_t out[56]; memset(out, 0, sizeof(out));
            if (stat_dir_found) { put32(out + 8u, 1u); put32(out + 12u, 1u); }
            finish_ok(out, 56u);
        }
        break;
    }
    case PENDING_STAT_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_STAT_DIGEST, FX_Z63_DBG_IO_FS_DIGEST_FD, op_handle, 0u, 0u, 0, 0u);
        } else {
            uint8_t out[56]; memset(out, 0, sizeof(out));
            put64(out, op_total); finish_ok(out, 56u);
        }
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
        if (!op_actual) { finish_err(FX_Z63_DEBUG_NOT_READY); break; }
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
            if (job_opcode == FX_Z63_DEBUG_MEDIA_READ_CHUNK && op_total > UINT32_MAX) {
                finish_err(FX_Z63_DEBUG_BOUNDS); break;
            }
            rd_cache_size = op_total; rd_cache_size_valid = 1u; op_actual = 0u;
            (void)call_io(api, PENDING_READ_DATA, FX_Z63_DBG_IO_FS_SEEK, op_handle, FX_Z63_SEEK_SET, op_offset, 0, 0u);
        } else {
            uint32_t h = rd_cache_h; rd_cache_clear();
            (void)call_io(api, PENDING_READ_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        }
        break;
    case PENDING_READ_DATA:
        if (st != FX_Z63_DEBUG_OK) { finish_err(st); break; }
        if (!op_actual && rep.bytes != 8u) { finish_err(FX_Z63_DEBUG_INTEGRITY); break; }
        if (!op_actual) {
            op_actual = 1u;
            (void)call_io(api, PENDING_READ_DATA, FX_Z63_DBG_IO_FS_READ, op_handle, op_want, 0u, 0, 0u);
        } else {
            op_actual = 0u;
            uint32_t got = rep.bytes;
            if (got > op_want || got > FX_Z63_DEBUG_RAW_IO_MAX) { finish_err(FX_Z63_DEBUG_INTEGRITY); break; }
            if (got) memcpy(op_buf, rep.data, got);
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
    case PENDING_WB_MKDIR:
        if (st != FX_Z63_DEBUG_OK) { finish_err(st); break; }
        if (!wb_next_mkdir(api))
            (void)call_io(api, PENDING_WB_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, wr_tmp, slen(wr_tmp));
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
        if (st == FX_Z63_DEBUG_OK) {
            wr_received += op_actual;
            uint8_t out[16]; put32(out, wr_session); put32(out + 4u, (uint32_t)wr_received); put64(out + 8u, wr_received);
            finish_ok(out, 16u);
        } else finish_err(st);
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
                 (!(wr_check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) || memcmp(fsha, wr_commit_sha, 32u) == 0);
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
    case PENDING_WC_CLOSE_TMP: {
        wr_active = 0u;
        uint8_t pair[FX_Z63_DEBUG_FS_PATH_MAX * 2u];
        uint32_t l1 = slen(wr_tmp), l2 = slen(wr_target);
        memcpy(pair, wr_tmp, l1); memcpy(pair + l1, wr_target, l2);
        (void)call_io(api, PENDING_WC_RENAME, FX_Z63_DBG_IO_FS_RENAME, l1, 0u, 0u, pair, l1 + l2);
        break;
    }
    case PENDING_WC_RENAME:
        build_audit_line((uint32_t)api->time_ms, "write_commit", wr_target, st);
        if (st == FX_Z63_DEBUG_OK) audit_start(api, 1u);
        else finish_err(st);
        break;
    case PENDING_AUD_RD_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            wr_audit_h = get32(rep.data);
            if (call_io(api, PENDING_AUD_RD_READ, FX_Z63_DBG_IO_FS_READ, wr_audit_h,
                        FX_Z63_DEBUG_RAW_IO_MAX, 0u, 0, 0u) != FX_OK) {
                uint32_t h = wr_audit_h; wr_audit_h = 0u; audit_pos = 2u;
                if (call_io(api, PENDING_AUD_RD_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
                    audit_finish();
            }
        } else if (st == FX_Z63_DEBUG_NOT_FOUND) {
            audit_begin_write(api);
        } else {
            audit_finish();
        }
        break;
    case PENDING_AUD_RD_READ:
        if (st != FX_Z63_DEBUG_OK || rep.bytes > FX_Z63_DEBUG_RAW_IO_MAX) {
            uint32_t h = wr_audit_h; wr_audit_h = 0u; audit_pos = 2u;
            if (call_io(api, PENDING_AUD_RD_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
                audit_finish();
        } else if (!rep.bytes) {
            uint32_t h = wr_audit_h; wr_audit_h = 0u;
            if (call_io(api, PENDING_AUD_RD_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
                audit_finish();
        } else {
            uint32_t keep_max = (uint32_t)sizeof(audit_buf) - wr_audit_len;
            if (audit_len + rep.bytes > keep_max) {
                uint32_t drop = audit_len + rep.bytes - keep_max;
                if (drop >= audit_len) {
                    uint32_t take = rep.bytes > keep_max ? keep_max : rep.bytes;
                    memcpy(audit_buf, rep.data + (rep.bytes - take), take);
                    audit_len = take;
                } else {
                    audit_len -= drop;
                    memmove(audit_buf, audit_buf + drop, audit_len);
                    memcpy(audit_buf + audit_len, rep.data, rep.bytes);
                    audit_len += rep.bytes;
                }
                audit_pos = 1u;
            } else {
                memcpy(audit_buf + audit_len, rep.data, rep.bytes);
                audit_len += rep.bytes;
            }
            if (call_io(api, PENDING_AUD_RD_READ, FX_Z63_DBG_IO_FS_READ, wr_audit_h,
                        FX_Z63_DEBUG_RAW_IO_MAX, 0u, 0, 0u) != FX_OK) {
                uint32_t h = wr_audit_h; wr_audit_h = 0u; audit_pos = 2u;
                if (call_io(api, PENDING_AUD_RD_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
                    audit_finish();
            }
        }
        break;
    case PENDING_AUD_RD_CLOSE:
        if (st != FX_Z63_DEBUG_OK || audit_pos == 2u) audit_finish();
        else audit_begin_write(api);
        break;
    case PENDING_AUD_WR_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            wr_audit_h = get32(rep.data);
            audit_write_next(api);
        } else audit_finish();
        break;
    case PENDING_AUD_WR_WRITE:
        if (st != FX_Z63_DEBUG_OK) {
            uint32_t h = wr_audit_h; wr_audit_h = 0u;
            audit_pos = UINT32_MAX;
            if (call_io(api, PENDING_AUD_WR_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u) != FX_OK)
                audit_finish();
        } else {
            audit_pos += op_actual;
            audit_write_next(api);
        }
        break;
    case PENDING_AUD_WR_CLOSE:
        if (st == FX_Z63_DEBUG_OK && audit_pos != UINT32_MAX) {
            if (call_io(api, PENDING_AUD_RENAME, FX_Z63_DBG_IO_FS_RENAME, 9u, 0u, 0u,
                        "AUDIT.NEWAUDIT.LOG", 18u) != FX_OK)
                audit_finish();
        } else if (call_io(api, PENDING_AUD_RENAME, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u,
                           "AUDIT.NEW", 9u) != FX_OK) {
            audit_finish();
        }
        break;
    case PENDING_AUD_RENAME:
        audit_finish();
        break;
    case PENDING_WA_CLOSE:
        wr_active = 0u;
        (void)call_io(api, PENDING_WA_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, wr_tmp, slen(wr_tmp));
        break;
    case PENDING_WA_UNLINK:
        if (op_wa_err) { uint32_t e = op_wa_err; op_wa_err = 0u; finish_err(e); }
        else finish_ok(0, 0u);
        break;
    case PENDING_DEL_STAT: {
        if (st != FX_Z63_DEBUG_OK || rep.bytes != 16u) { finish_err(st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_NOT_READY); break; }
        if (!get32(rep.data + 8u)) {
            FxZ63DebugFlagResult res; memset(&res, 0, sizeof(res));
            finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
            break;
        }
        if (get64(rep.data) > FX_Z63_DEBUG_FS_MAX_FILE_BYTES) { finish_err(FX_Z63_DEBUG_NO_SPACE); break; }
        hot_until = api->time_ms + 5000u;
        el0_bk_raw_cursor = 0u; del_max_seq = 0u;
        (void)call_io(api, PENDING_DEL_BK_DIR, FX_Z63_DBG_IO_FS_DIR, 0u, 6u, 0u, "BACKUP", 6u);
        break;
    }
    case PENDING_DEL_BK_DIR: {
        if (st == FX_Z63_DEBUG_NOT_FOUND && el0_bk_raw_cursor == 0u) {
            (void)call_io(api, PENDING_DEL_MKDIR, FX_Z63_DBG_IO_FS_MKDIR, 0u, 0u, 0u, "BACKUP", 6u);
            break;
        }
        if (st != FX_Z63_DEBUG_OK || rep.bytes < 8u) { finish_err(st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_INTEGRITY); break; }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        if (rc > DBG_RAW_DIR_PAGE || rep.bytes != 8u + rc * 64u) { finish_err(FX_Z63_DEBUG_INTEGRITY); break; }
        for (uint32_t i = 0u; i < rc; ++i) {
            FxZ63DebugFsListEntry raw; memcpy(&raw, rep.data + 8u + i * 64u, sizeof(raw));
            if (raw.flags) continue;
            raw.name[DBG_MAX_NAME - 1u] = '\0';
            uint32_t seq = 0u;
            if (parse_bk_name(raw.name, slen(raw.name), &seq) && seq > del_max_seq) del_max_seq = seq;
        }
        el0_bk_raw_cursor += rc;
        if (rc == DBG_RAW_DIR_PAGE && el0_bk_raw_cursor < rt)
            (void)call_io(api, PENDING_DEL_BK_DIR, FX_Z63_DBG_IO_FS_DIR, el0_bk_raw_cursor, 6u, 0u, "BACKUP", 6u);
        else if (del_max_seq >= 99999999u) finish_err(FX_Z63_DEBUG_NO_SPACE);
        else {
            del_seq = del_max_seq + 1u;
            (void)call_io(api, PENDING_DEL_SRC_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, op_path, slen(op_path));
        }
        break;
    }
    case PENDING_DEL_MKDIR:
        if (st != FX_Z63_DEBUG_OK) { finish_err(st); break; }
        del_seq = 1u;
        (void)call_io(api, PENDING_DEL_SRC_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, op_path, slen(op_path));
        break;
    case PENDING_DEL_SRC_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            char bp[20]; del_src_h = get32(rep.data); encode_bk_path(del_seq, ".BAK", bp);
            (void)call_io(api, PENDING_DEL_BAK_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, bp, 19u);
        } else finish_err(st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_NOT_READY);
        break;
    case PENDING_DEL_BAK_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            del_dst_h = get32(rep.data); del_bak_created = 1u;
            (void)call_io(api, PENDING_DEL_COPY_READ, FX_Z63_DBG_IO_FS_READ, del_src_h, FX_Z63_DEBUG_RAW_IO_MAX, 0u, 0, 0u);
        } else del_fail(api, st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_NOT_READY);
        break;
    case PENDING_DEL_COPY_READ:
        if (st != FX_Z63_DEBUG_OK || rep.bytes > FX_Z63_DEBUG_RAW_IO_MAX) {
            del_fail(api, st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_INTEGRITY);
        } else if (!rep.bytes) {
            uint32_t h = del_src_h; del_src_h = 0u;
            (void)call_io(api, PENDING_DEL_SRC_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        } else {
            op_actual = rep.bytes; memcpy(op_buf, rep.data, op_actual);
            (void)call_io(api, PENDING_DEL_COPY_WRITE, FX_Z63_DBG_IO_FS_WRITE, del_dst_h, 0u, 0u, op_buf, op_actual);
        }
        break;
    case PENDING_DEL_COPY_WRITE:
        if (st != FX_Z63_DEBUG_OK) del_fail(api, st);
        else (void)call_io(api, PENDING_DEL_COPY_READ, FX_Z63_DBG_IO_FS_READ, del_src_h, FX_Z63_DEBUG_RAW_IO_MAX, 0u, 0, 0u);
        break;
    case PENDING_DEL_SRC_CLOSE: {
        uint32_t h = del_dst_h; del_dst_h = 0u;
        if (st != FX_Z63_DEBUG_OK) del_fail(api, st);
        else (void)call_io(api, PENDING_DEL_BAK_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        break;
    }
    case PENDING_DEL_BAK_CLOSE:
        if (st != FX_Z63_DEBUG_OK) del_fail(api, st);
        else {
            char tp[20]; encode_bk_path(del_seq, ".TXT", tp);
            (void)call_io(api, PENDING_DEL_TXT_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, tp, 19u);
        }
        break;
    case PENDING_DEL_TXT_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            del_dst_h = get32(rep.data); del_txt_created = 1u;
            (void)call_io(api, PENDING_DEL_TXT_WRITE, FX_Z63_DBG_IO_FS_WRITE, del_dst_h, 0u, 0u, op_path, slen(op_path));
        } else del_fail(api, st != FX_Z63_DEBUG_OK ? st : FX_Z63_DEBUG_NOT_READY);
        break;
    case PENDING_DEL_TXT_WRITE:
        if (st != FX_Z63_DEBUG_OK) del_fail(api, st);
        else {
            uint32_t h = del_dst_h; del_dst_h = 0u;
            (void)call_io(api, PENDING_DEL_TXT_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        }
        break;
    case PENDING_DEL_TXT_CLOSE:
        if (st != FX_Z63_DEBUG_OK) del_fail(api, st);
        else (void)call_io(api, PENDING_DEL_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, op_path, slen(op_path));
        break;
    case PENDING_DEL_UNLINK:
        if (st == FX_Z63_DEBUG_OK) {
            del_bak_created = del_txt_created = 0u;
            build_audit_line((uint32_t)api->time_ms, "delete", op_path, FX_Z63_DEBUG_OK);
            audit_start(api, 2u);
        } else del_fail(api, st);
        break;
    case PENDING_DEL_FAIL_CLOSE_DST:
    case PENDING_DEL_FAIL_CLOSE_SRC:
    case PENDING_DEL_FAIL_UNLINK_TXT:
    case PENDING_DEL_FAIL_UNLINK_BAK:
        del_fail_step(api);
        break;
    case PENDING_DD_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_DD_WRITE, FX_Z63_DBG_IO_FS_WRITE, op_handle, 0u, 0u, op_buf, op_fc_bytes);
        } else finish_err(st);
        break;
    case PENDING_DD_WRITE:
        (void)call_io(api, PENDING_DD_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_DD_CLOSE:
        (void)call_io(api, PENDING_DD_RENAME, FX_Z63_DBG_IO_FS_RENAME, 8u, 0u, 0u, "DIAG.NEWDIAG.TXT", 16u);
        break;
    case PENDING_DD_RENAME:
        if (st == FX_Z63_DEBUG_OK) {
            uint8_t out[16]; put32(out, op_fc_bytes); put32(out + 4u, ~crc32_upd(0xffffffffu, op_buf, op_fc_bytes));
            put32(out + 8u, 1u); put32(out + 12u, 0u); finish_ok(out, 16u);
        } else finish_err(st);
        break;
    case PENDING_FC_STAT:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 16u && get32(rep.data + 8u)) {
            op_fc_existed = 1u;
            if (op_fc_do_bak)
                (void)call_io(api, PENDING_FC_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0u, 0u, "B_236BBD.FLG", 12u);
            else (void)call_io(api, PENDING_FC_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        } else {
            FxZ63DebugFlagResult res; memset(&res, 0, sizeof(res)); finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
        }
        break;
    case PENDING_FC_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_FC_READ, FX_Z63_DBG_IO_FS_READ, op_handle, 256u, 0u, 0, 0u);
        } else (void)call_io(api, PENDING_FC_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        break;
    case PENDING_FC_READ:
        op_fc_bytes = st == FX_Z63_DEBUG_OK ? rep.bytes : 0u;
        if (op_fc_bytes && op_fc_bytes <= 256u) memcpy(op_buf, rep.data, op_fc_bytes);
        (void)call_io(api, PENDING_FC_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_FC_CLOSE:
        (void)call_io(api, PENDING_FC_BAK_OPEN, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0u, 0u, "B_236BBD.BAK", 12u);
        break;
    case PENDING_FC_BAK_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u && op_fc_bytes) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_FC_BAK_WRITE, FX_Z63_DBG_IO_FS_WRITE, op_handle, 0u, 0u, op_buf, op_fc_bytes);
        } else (void)call_io(api, PENDING_FC_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        break;
    case PENDING_FC_BAK_WRITE:
        if (st == FX_Z63_DEBUG_OK) op_fc_backed = 1u;
        (void)call_io(api, PENDING_FC_BAK_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_FC_BAK_CLOSE:
        (void)call_io(api, PENDING_FC_UNLINK, FX_Z63_DBG_IO_FS_UNLINK, 0u, 0u, 0u, "B_236BBD.FLG", 12u);
        break;
    case PENDING_FC_UNLINK: {
        FxZ63DebugFlagResult res; memset(&res, 0, sizeof(res));
        res.existed = op_fc_existed; res.backed_up = op_fc_backed; res.cleared = (st == FX_Z63_DEBUG_OK) ? 1u : 0u;
        finish_ok((const uint8_t *)&res, (uint32_t)sizeof(res));
        break;
    }
    case PENDING_LIST: {
        if (st != FX_Z63_DEBUG_OK || rep.bytes < 8u) { finish_err(st); break; }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        if (rc > DBG_RAW_DIR_PAGE || rep.bytes != 8u + rc * 64u) { finish_err(FX_Z63_DEBUG_INTEGRITY); break; }
        for (uint32_t i = 0u; i < rc; ++i) {
            FxZ63DebugFsListEntry raw; memcpy(&raw, rep.data + 8u + i * 64u, sizeof(raw));
            raw.name[DBG_MAX_NAME - 1u] = '\0';
            uint32_t nl = slen(raw.name); if (!nl) continue;
            char rel[FX_Z63_DEBUG_FS_PATH_MAX];
            uint32_t rlen = el0_list_dir_len ? el0_list_dir_len + 1u + nl : nl;
            if (rlen >= sizeof(rel) || rlen >= DBG_MAX_NAME) continue;
            if (el0_list_dir_len) {
                memcpy(rel, el0_list_dir, el0_list_dir_len); rel[el0_list_dir_len] = '/';
                memcpy(rel + el0_list_dir_len + 1u, raw.name, nl + 1u);
            } else memcpy(rel, raw.name, nl + 1u);
            rel[rlen] = '\0';
            if (!el0_list_in_backup && (raw.flags || !el0_list_dir_len) && !valid_path(rel, rlen, 0)) continue;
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
        if (st != FX_Z63_DEBUG_OK || rep.bytes < 8u) { finish_err(st); break; }
        uint32_t rt = get32(rep.data), rc = get32(rep.data + 4u);
        for (uint32_t i = 0u; i < rc && i < DBG_RAW_DIR_PAGE; ++i) {
            FxZ63DebugFsListEntry raw; memcpy(&raw, rep.data + 8u + i * 64u, sizeof(raw));
            if (raw.flags) continue;
            raw.name[DBG_MAX_NAME - 1u] = '\0';
            uint32_t seq = 0u;
            if (parse_bk_name(raw.name, slen(raw.name), &seq) && el0_bk_item_count < DBG_BK_MAX) {
                el0_bk_items[el0_bk_item_count].seq = seq; el0_bk_items[el0_bk_item_count].size = raw.size; ++el0_bk_item_count;
            }
        }
        el0_bk_raw_cursor += rc;
        if (rc == DBG_RAW_DIR_PAGE && el0_bk_raw_cursor < rt)
            (void)call_io(api, PENDING_BK_DIR, FX_Z63_DBG_IO_FS_DIR, el0_bk_raw_cursor, 6u, 0u, "BACKUP", 6u);
        else { el0_bk_idx = 0u; submit_bk_next(api); }
        break;
    }
    case PENDING_BK_OPEN:
        if (st == FX_Z63_DEBUG_OK && rep.bytes == 4u) {
            op_handle = get32(rep.data);
            (void)call_io(api, PENDING_BK_READ, FX_Z63_DBG_IO_FS_READ, op_handle, DBG_MAX_NAME - 1u, 0u, 0, 0u);
        } else { ++el0_bk_idx; submit_bk_next(api); }
        break;
    case PENDING_BK_READ:
        if (st == FX_Z63_DEBUG_OK && rep.bytes && rep.bytes < DBG_MAX_NAME) {
            char tgt[DBG_MAX_NAME]; memcpy(tgt, rep.data, rep.bytes); tgt[rep.bytes] = '\0';
            if (valid_path(tgt, rep.bytes, 1) &&
                (!el0_bk_filter_len || (rep.bytes == el0_bk_filter_len && ci_eq(tgt, el0_bk_filter, el0_bk_filter_len)))) {
                if (el0_bk_total >= el0_bk_cursor && el0_bk_out_count < FX_Z63_DEBUG_FS_LIST_PAGE) {
                    FxZ63DebugBackupRecord *r = &el0_bk_out[el0_bk_out_count++];
                    memset(r, 0, sizeof(*r)); tcopy(r->target, sizeof(r->target), tgt);
                    r->sequence = el0_bk_items[el0_bk_idx].seq; r->size = el0_bk_items[el0_bk_idx].size;
                }
                ++el0_bk_total;
            }
        }
        (void)call_io(api, PENDING_BK_CLOSE, FX_Z63_DBG_IO_FS_CLOSE, op_handle, 0u, 0u, 0, 0u);
        break;
    case PENDING_BK_CLOSE:
        ++el0_bk_idx; submit_bk_next(api);
        break;
    case PENDING_ACTION:
        manual_off = ui_action != 1u;
        refresh_enabled();
        log_push(1u, (uint32_t)api->time_ms, enabled ? "USB debug enabled (WLM)" : "USB debug disabled (WLM)");
        ui_action = 0u; ui_dirty = 1u; m2_ext_dirty = 1u; ui_row = UI_PAGE; next_ui_at = api->time_ms;
        break;
    case PENDING_M2_OPEN:
        if (rep.result == FX_OK && rep.value[0]) {
            m2_binding = rep.value[0];
            submit_m2_reg(api);
        } else {
            m2_ext_done = 1u;
        }
        break;
    case PENDING_M2_REG:
        if (rep.result == FX_OK && rep.value[0] && rep.value[0] <= UINT32_MAX) {
            m2_ext_handle = (uint32_t)rep.value[0];
            m2_ext_dirty = 0u;
        }
        m2_ext_done = 1u;
        break;
    case PENDING_M2_UPD:
        m2_ext_dirty = 0u;
        if (rep.result == FX_STALE || rep.result == FX_CAPABILITY) m2_ext_handle = 0u;
        break;
    case PENDING_M2_POLL: {
        FxZ63Menu2Event mev;
        FxResult tr = fx_sdk_z63_menu2_take_event(&rep, &mev);
        if (tr == FX_OK && mev.handle == m2_ext_handle && !mev.reserved &&
            (mev.event == 1u || mev.event == FX_Z63_MENU2_CONTROL_TOGGLE) &&
            mev.value <= 1u) {
            manual_off = !mev.value;
            ui_action = mev.value ? 1u : 2u;
        } else if (tr == FX_STALE || tr == FX_CAPABILITY) {
            m2_ext_handle = 0u;
        }
        next_ui_at = api->time_ms + 30u;
        break;
    }
    case PENDING_UI:
        if (rep.result == FX_OK) {
            if (ui_row <= UI_INFO) ui_revision[ui_row] = (uint32_t)rep.value[0];
            if (ui_row >= (no_service ? UI_STATUS : UI_INFO)) { ui_row = UI_PAGE; ui_dirty = 0u; } else ++ui_row;
            next_ui_at = api->time_ms + 10u;
        } else if (rep.result == FX_CAPABILITY || rep.result == FX_EMPTY) {
            ui_ready = 0u; ui_unsupported = 1u; ui_dirty = 0u;
        } else next_ui_at = api->time_ms + 100u;
        break;
    case PENDING_EVENTS:
        if (rep.result == FX_OK && rep.bytes == sizeof(FxUiEvent)) {
            FxUiEvent ev; memcpy(&ev, rep.data, sizeof(ev));
            if (ev.event == FX_INPUT_ACTIVATE && ev.control <= UI_INFO && ev.reserved == ui_revision[ev.control]) {
                if (ev.control == UI_ENABLE && !enabled) { manual_off = 0u; ui_action = 1u; }
                else if (ev.control == UI_DISABLE && enabled) { manual_off = 1u; ui_action = 2u; }
            }
        }
        next_ui_at = api->time_ms + 30u;
        break;
    default: break;
    }
    if (job_active && job_need_commit && pending == PENDING_NONE) send_commit(api);
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI || base->bytes < sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    const uint32_t req = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange || (api->capabilities & req) != req) return 2;
    if (api->event == FX_EVENT_STOP) {
        reset_transfer(); enabled = ui_action = 0u;
        FxServiceReply reply;
        if (!client.pending || fx_sdk_take(&client, api, &reply) == FX_OK)
            (void)fx_sdk_submit(&client, api, FX_S_EVENT, 0, 0, 0u);
        return 0;
    }
    if (client.pending) { handle_reply(api); return 0; }
    if (no_service) {
        if (ui_dirty && api->time_ms >= next_ui_at) submit_ui(api);
        return 0;
    }
    if (!binding) {
        if (api->time_ms < next_open_at) return 0;
        pending = PENDING_OPEN;
        if (fx_sdk_open(&client, api, DBG_BINDING, DBG_VERSION) != FX_OK) pending = PENDING_NONE;
        return 0;
    }
    if (job_active && job_need_commit) { send_commit(api); return 0; }
    if (ui_action) {
        manual_off = ui_action != 1u;
        refresh_enabled();
        log_push(1u, (uint32_t)api->time_ms, enabled ? "USB debug enabled (WLM)" : "USB debug disabled (WLM)");
        ui_action = 0u; ui_dirty = 1u; m2_ext_dirty = 1u; ui_row = UI_PAGE; next_ui_at = api->time_ms;
        return 0;
    }
    if (!m2_ext_done && !job_active) {
        pending = PENDING_M2_OPEN;
        if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION) != FX_OK) {
            pending = PENDING_NONE;
            m2_ext_done = 1u;
        }
        return 0;
    }
    if (m2_ext_handle && m2_ext_dirty && !job_active) {
        submit_m2_upd(api);
        return 0;
    }
    if (api->time_ms >= next_poll_at) {
        send_next_poll(api);
        return 0;
    }
    if (!job_active && rd_cache_h && ((uint32_t)api->time_ms - rd_cache_last_ms) >= 2000u) {
        uint32_t h = rd_cache_h; rd_cache_clear();
        (void)call_io(api, PENDING_CACHE_CLOSE_IDLE, FX_Z63_DBG_IO_FS_CLOSE, h, 0u, 0u, 0, 0u);
        return 0;
    }
    if (ui_ready && !job_active && api->time_ms >= hot_until && api->time_ms >= next_ui_at) {
        if (ui_dirty) { submit_ui(api); return 0; }
        if (m2_ext_handle && ((++m2_ext_poll_turn & 3u) == 0u)) {
            pending = PENDING_M2_POLL;
            if (fx_sdk_z63_menu2_event(&client, api, m2_binding, m2_ext_handle) != FX_OK)
                pending = PENDING_NONE;
            return 0;
        }
        pending = PENDING_EVENTS;
        if (fx_sdk_events(&client, api) != FX_OK) pending = PENDING_NONE;
    }
    return 0;
}
