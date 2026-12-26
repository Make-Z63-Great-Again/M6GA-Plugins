#ifndef FENESTRA_DEBUG_CONTROL_H
#define FENESTRA_DEBUG_CONTROL_H
#include <stdint.h>
#include "fenestra_services.h"
#include "z63_debug_bridge.h"

/* Thin Port-side privileged interface (v2 / ABI 2).
 *
 * Architectural boundary:
 * - Port (EL1) provides ONLY minimal privileged hardware/OS/security interfaces
 *   that EL0 cannot perform directly: PTP op-10 async mailbox & bulk DMA
 *   buffers, EL1 read-only registers & AT-probed DDR read, preimage-verified
 *   remote key & UI navigation, gate policy enforcement (GATE_SET rejects >= 24;
 *   Developer Mode is session-only), and sandboxed raw card syscalls jailed to
 *   <drive>:\FENESTRA\ (mutations require Developer Mode + mounted card + power).
 * - M6GA-Plugins debug_bridge.wlm (EL0) owns ALL business logic: FDBG v2 frame
 *   codec, idempotency cache, card_fs state machine, path/extension policy,
 *   CRC32/SHA-256 verification, temp files, backups/rollback, audit log,
 *   DIAG/FLAG orchestration, log ring, trigger queue, config[8], and probe[256]. */
#define FX_Z63_DEBUG_CONTROL_BINDING "camera.debug.control"
#define FX_Z63_DEBUG_CONTROL_VERSION 2u
#define FX_Z63_DEBUG_CONTROL_ABI 2u

#define FX_Z63_DEBUG_CONTROL_FRAME_MAX 544u
#define FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX 736u
#define FX_Z63_DEBUG_CONTROL_RESPONSE_MAX 768u
#define FX_Z63_DEBUG_CONTROL_FLAG_BULK 1u
#define FX_Z63_DEBUG_RAW_DIR_PAGE 11u
#define FX_Z63_DEBUG_RAW_IO_MAX 512u
#define FX_Z63_DEBUG_FS_HANDLES 2u

enum {
    FX_Z63_FS_MODE_READ   = 0u,
    FX_Z63_FS_MODE_WRITE  = 1u,
    FX_Z63_FS_MODE_CREATE = 2u,
    FX_Z63_FS_MODE_APPEND = 3u,
    FX_Z63_FS_MODE_EXCLUSIVE = 4u,
};

enum {
    FX_Z63_SEEK_SET = 0u,
    FX_Z63_SEEK_CUR = 1u,
    FX_Z63_SEEK_END = 2u,
};

enum {
    /* PTP async mailbox (EL0 cannot access FxPtp). */
    FX_Z63_DBG_IO_PTP_NEXT = 1u,
    FX_Z63_DBG_IO_PTP_COMMIT,
    FX_Z63_DBG_IO_PTP_DROP,
    FX_Z63_DBG_IO_PTP_CAPS,
    FX_Z63_DBG_IO_BULK_WRITE_FD,
    FX_Z63_DBG_IO_BULK_READ_FD_COMMIT,

    /* Live Port facts & privileged read-only probes. */
    FX_Z63_DBG_IO_STATUS,
    FX_Z63_DBG_IO_REGISTERS,
    FX_Z63_DBG_IO_READ_MEMORY,
    FX_Z63_DBG_IO_MENU,
    FX_Z63_DBG_IO_MODULES,

    /* Security-gated control primitives (preimage-checked / fail-closed). */
    FX_Z63_DBG_IO_GATE_GET,
    FX_Z63_DBG_IO_GATE_SET,
    FX_Z63_DBG_IO_REMOTE_KEY,
    FX_Z63_DBG_IO_UI_GOTO,
    FX_Z63_DBG_IO_UI_STATE,
    FX_Z63_DBG_IO_UI_TAP,

    /* Sandboxed raw card syscalls jailed to <drive>:\FENESTRA\. */
    FX_Z63_DBG_IO_FS_STAT,
    FX_Z63_DBG_IO_FS_OPEN,
    FX_Z63_DBG_IO_FS_SEEK,
    FX_Z63_DBG_IO_FS_READ,
    FX_Z63_DBG_IO_FS_WRITE,
    FX_Z63_DBG_IO_FS_CLOSE,
    FX_Z63_DBG_IO_FS_UNLINK,
    FX_Z63_DBG_IO_FS_RENAME,
    FX_Z63_DBG_IO_FS_MKDIR,
    FX_Z63_DBG_IO_FS_DIR,
    FX_Z63_DBG_IO_TIME_MS,
    FX_Z63_DBG_IO_FS_DIGEST_FD,
    FX_Z63_DBG_IO_REMOTE_TEST,
    FX_Z63_DBG_IO_PLUGIN_RESULTS,
    FX_Z63_DBG_IO_REMOTE_TOGGLE,
    FX_Z63_DBG_IO_FS_INSTALL,
};

/* Checked rename: move the existing target aside before installing a verified
 * source. An empty source requests backup-only. No destination is unlinked. */
typedef struct {
    char target[48], source[64], backup[20];
    uint32_t had_target;
    uint8_t old_sha[32], new_sha[32];
} FxZ63DebugInstall;
_Static_assert(sizeof(FxZ63DebugInstall) == 200u, "checked install ABI");

/* Generic pointer-free syscall envelope (fits FxServiceRequest). */
typedef struct {
    uint32_t command, arg0, arg1, bytes;
    uint64_t address;
    uint8_t payload[FX_Z63_DEBUG_RAW_IO_MAX];
} FxZ63DebugControlCall;
_Static_assert(sizeof(FxZ63DebugControlCall) == 536u, "debug control call ABI");

/* Returned by FX_Z63_DBG_IO_PTP_NEXT. */
typedef struct {
    uint64_t session;
    uint32_t generation, request_id, frame_bytes, result, reserved;
    uint8_t frame[FX_Z63_DEBUG_CONTROL_FRAME_MAX];
} FxZ63DebugControlPtpRequest;
_Static_assert(sizeof(FxZ63DebugControlPtpRequest) <= FX_SERVICE_BYTES,
               "debug control PTP request fits service exchange");

/* Passed to FX_Z63_DBG_IO_PTP_COMMIT. */
typedef struct {
    uint64_t session;
    uint32_t generation, request_id, status, payload_bytes;
    uint8_t payload[FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX];
} FxZ63DebugControlPtpCommit;
_Static_assert(sizeof(FxZ63DebugControlPtpCommit) <= FX_SERVICE_BYTES,
               "debug control PTP commit fits service exchange");

/* Passed to FX_Z63_DBG_IO_PTP_DROP. */
typedef struct {
    uint64_t session;
    uint32_t generation, request_id, reserved;
} FxZ63DebugControlPtpDrop;
_Static_assert(sizeof(FxZ63DebugControlPtpDrop) == 24u, "debug control PTP drop ABI");

/* Zero-copy bulk FD bridge descriptor (no card_fs policy in Port). */
typedef struct {
    uint64_t session;
    uint64_t offset;       /* queued body offset (write) or file offset (read) */
    uint32_t generation, request_id, handle, length;
    uint32_t opcode, echoed_id, status, flags;
    uint64_t total_hint;
} FxZ63DebugBulkFd;
_Static_assert(sizeof(FxZ63DebugBulkFd) == 56u, "debug control bulk fd ABI");

/* Returned by FX_Z63_DBG_IO_STATUS. */
typedef struct {
    uint32_t protocol, master_on, dev_mode, ptp_enabled;
    uint32_t attached, preimage_ok, menu_attached, module_count;
    uint32_t card_mounted, power_ok, active_drive, negotiated_chunk;
    uint32_t bulk_payload_cap, reserved; /* ABI 2 extension: active module count */
} FxZ63DebugPortFacts;
_Static_assert(sizeof(FxZ63DebugPortFacts) == 56u, "debug port facts ABI");

/* Returned by FX_Z63_DBG_IO_FS_DIR. */
typedef struct {
    uint32_t total, count;
    FxZ63DebugFsListEntry entries[FX_Z63_DEBUG_RAW_DIR_PAGE];
} FxZ63DebugRawDirPage;
_Static_assert(sizeof(FxZ63DebugRawDirPage) <= FX_SERVICE_BYTES,
               "debug control raw dir page fits service exchange");

#endif
