#ifndef FENESTRA_Z63_DEBUG_CARD_FS_H
#define FENESTRA_Z63_DEBUG_CARD_FS_H

#include "z63_debug_bridge.h"

typedef struct {
    void *ctx;
    int (*stat)(void *ctx, const char *rel, uint64_t *size);
    int (*read_at)(void *ctx, const char *rel, uint64_t offset, uint8_t *out,
                   uint32_t length, uint32_t *actual, uint64_t *total);
    int (*write_begin)(void *ctx, const char *rel, uint64_t total);
    int (*write_chunk)(void *ctx, const uint8_t *data, uint32_t length);
    int (*write_finish)(void *ctx, const char *rel);
    int (*abort_write)(void *ctx, const char *rel);
    int (*rename_path)(void *ctx, const char *from, const char *to);
    int (*remove_path)(void *ctx, const char *rel);
    int (*ensure_dir)(void *ctx, const char *rel);
    int (*list_dir)(void *ctx, const char *dir, uint32_t index, char *name,
                    uint32_t name_capacity, uint64_t *size, uint32_t *is_dir);
    int (*audit_append)(void *ctx, const char *line, uint32_t length);
    uint32_t (*now_ms)(void *ctx);
    uint32_t (*mutation_gate)(void *ctx);
    uint64_t (*total_bytes)(void *ctx);
    /* Preferred over total_bytes: reports the scan result explicitly (for
     * example FX_Z63_DEBUG_TIMEOUT or FX_Z63_DEBUG_BUSY). */
    uint32_t (*total_bytes_ex)(void *ctx, uint64_t *used);
} FxZ63CardFsIo;

uint32_t fx_z63_cardfs_stat(const FxZ63CardFsIo *io, const char *rel,
                            FxZ63DebugFsStat *out);
uint32_t fx_z63_cardfs_read_chunk(const FxZ63CardFsIo *io, const char *rel,
                                  uint64_t offset, uint32_t length, uint8_t *out,
                                  uint32_t *actual, uint64_t *total);
void fx_z63_cardfs_reset(FxZ63CardFs *fs);
uint32_t fx_z63_cardfs_write_begin(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                   const char *rel, uint64_t total);
uint32_t fx_z63_cardfs_write_chunk(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                   const uint8_t *data, uint32_t length);
uint32_t fx_z63_cardfs_write_abort(FxZ63CardFs *fs, const FxZ63CardFsIo *io);
uint32_t fx_z63_cardfs_write_commit(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                    uint32_t expected_crc, uint32_t check_mode,
                                    const uint8_t expected_sha[32],
                                    FxZ63DebugFsStat *out);
uint32_t fx_z63_cardfs_delete(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                              const char *rel, FxZ63DebugFlagResult *out);
uint32_t fx_z63_cardfs_rollback(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                const char *rel, FxZ63DebugFsStat *out);
uint32_t fx_z63_cardfs_list(const FxZ63CardFsIo *io, const char *dir, uint32_t cursor,
                            uint32_t limit, FxZ63DebugFsListEntry *entries,
                            uint32_t *count, uint32_t *total);
uint32_t fx_z63_cardfs_backups(const FxZ63CardFsIo *io, const char *filter,
                               uint32_t cursor, uint32_t limit,
                               FxZ63DebugBackupRecord *entries,
                               uint32_t *count, uint32_t *total);
uint32_t fx_z63_cardfs_audit_read(const FxZ63CardFsIo *io, uint64_t offset,
                                  uint32_t length, uint8_t *out, uint32_t *actual,
                                  uint64_t *total);
uint32_t fx_z63_cardfs_list_entries(const FxZ63CardFsIo *io, const char *dir,
                                    uint32_t max_entries, FxZ63DebugFsListEntry *entries,
                                    uint32_t *count);

#endif
