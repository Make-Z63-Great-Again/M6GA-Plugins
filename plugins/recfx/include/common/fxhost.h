/* Portable (EL0) host for our plugins: the same calls the native host offers, on named Fenestra services only.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission
 * (EXCEPTIONS.md). Built on the Fenestra SDK interfaces; see NOTICE.
 *
 * A portable module's entry is called again and again and may submit one request per call. The plugin body is
 * ordinary blocking code: it runs on a stack of its own inside the module image, and every call here that needs
 * a service gives control back to the entry until the reply is there. No firmware address, no pointer into the
 * firmware and no camera model appears in this file.
 *
 * Files use "card.files" (or the read-only "z63.file" where only that exists). What a Port does not offer
 * fails like a file error: fxh_can_write() tells a read-only card service from a full card.
 * Menu rows use "z63.menu" version 2 where a Port has it, else the standard Fenestra page and action controls.
 * A row text "name: value" is shown as a name with a value.
 */
#ifndef FXHOST_H
#define FXHOST_H
#include <stdint.h>
#include "fenestra_sdk.h"
#include "host.h"

#define FXH_ROWS_MAX 6u

enum {
    FXH_PLACE_PHOTO = 1u,
    FXH_PLACE_VIDEO,
    FXH_PLACE_FOCUS,
    FXH_PLACE_SYSTEM,
    FXH_PLACE_NATIVE_SETUP = 6u,
    FXH_PLACE_NATIVE_VIDEO_NRAW,
    FXH_PLACE_NATIVE_VIDEO_EXTRA,
    FXH_PLACE_NATIVE_VIDEO_FILE,
    FXH_PLACE_NATIVE_VIDEO_TONE,
    FXH_PLACE_NATIVE_MONITOR_ASSIST,
    FXH_PLACE_NATIVE_MONITOR_ROW,
    FXH_PLACE_NATIVE_SOUND_ROW,
    FXH_PLACE_NATIVE_PHOTO_IMAGE,
    FXH_PLACE_NATIVE_PHOTO_AREA,
    FXH_PLACE_NATIVE_PHOTO_TONE,
    FXH_PLACE_NATIVE_AF_ROW,
    FXH_PLACE_ASSIST = 18u,
    FXH_PLACE_DEBUG = 19u
};   /* z63.menu v2 places */
/* Generic stock-page place encoding matching z63_ext_abi.h (zero ABI change). */
#define FXH_PLACE_NATIVE_PAGE_FLAG 0x80000000u
#define FXH_PLACE_NATIVE_PAGE(group, page_id) \
    (FXH_PLACE_NATIVE_PAGE_FLAG | (((uint32_t)(group) & 0xFFu) << 16) | ((uint32_t)(page_id) & 0xFFFFu))

typedef struct {
    const char *id;                  /* short name: menu ids and the log file <ID>.LOG */
    void (*body)(void);
    uint32_t rows;                   /* menu rows wanted, 0..FXH_ROWS_MAX */
    uint32_t status_rows;            /* bit n: row n only shows something */
    uint32_t place;                  /* FXH_PLACE_..., used by z63.menu */
    const char *title, *title_en;    /* UTF-8 titles of the module's page */
    const char *help_zh, *help_en;   /* optional parent page ? help (<=30 UTF-16) */
    const char *const *row_help_zh;  /* optional per-row ? help */
    const char *const *row_help_en;
    const char *const *row_titles;   /* optional fixed titles for status rows */
    uint32_t gate_place;             /* optional FXH_PLACE_* toggle in Extensions */
    const char *gate_help_zh, *gate_help_en;
    uint32_t no_menu2_page;
} FxhConfig;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config);   /* the whole of fenestra_module_entry */

int fxh_stopping(void);
void fxh_sleep(uint32_t ms);         /* also moves menu rows and presses along */
uint32_t fxh_ms(void);               /* the Core's clock, as of the last reply or sleep */
int fxh_wait_ui(uint32_t max_ms);
void *fxh_alloc(uint32_t bytes);     /* 16-byte aligned, zeroed, from the module's own memory (FXH_ARENA_BYTES) */
void fxh_free(void *p);

/* any other named service: one blocking call. The reply stays valid until the next call into this file. */
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding);
FxResult fxh_close_service(uint64_t binding);
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data, uint32_t bytes, const FxServiceReply **reply);

int fxh_open(const char *path, int mode);          /* HOST_READ / HOST_WRITE; fd >= 0 or -1 */
int fxh_read(int fd, void *buf, uint32_t len);     /* bytes read, -1 on error */
int fxh_write(int fd, const void *buf, uint32_t len);
int64_t fxh_seek(int fd, int64_t offset);
int64_t fxh_size(int fd);
int fxh_close(int fd);
int fxh_remove(const char *path);                  /* no service deletes files: the file is emptied. 0 on success */
int fxh_rename(const char *from, const char *to);
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
int fxh_can_write(void);

void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
int fxh_gate_enabled(void);

void fxh_log_clear(void);
void fxh_log(const char *text);
void fxh_log_num(const char *text, uint64_t value);
void fxh_log_hex(const char *text, uint64_t value);
void fxh_log_save(void);

void fxh_fill_host(struct host *h);

char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
char *fxh_hex(char *o, uint64_t v, uint32_t digits);
#endif
