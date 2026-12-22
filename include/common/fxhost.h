/* Shared Fenestra native-module host for the Z6III C2.01 plugins.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission
 * (EXCEPTIONS.md). Built on the Fenestra SDK and Z6III Port interfaces; see NOTICE.
 *
 * Each plugin is its own native resident module (.wlm v4). Its entry calls
 * fxh_start() with the plugin body; fxh_start() resolves the Port services,
 * starts one task and returns 0 at once (a failing entry would mark the boot
 * abnormal and keep every module off at the next power-on). The body runs on
 * that task and should return soon after fxh_stopping() turns 1.
 *
 * Files: a path starting with "A:\" or "B:\" is used as given, any other path
 * is under A:\FENESTRA\ ('/' may be used for '\'). The Port only lets modules
 * write A:\FENESTRA\<name> or A:\FENESTRA\<folder>\<name> (no .BIN/.WLM, no
 * PORTS/PLUGINS/FONTS/MODELS/NVM). Code words go through "z63.code.patch":
 * application text is written back by the Port when the module stops or
 * faults; cave pages (0x416f6000..0x41800000) are kept.
 */
#ifndef FXHOST_H
#define FXHOST_H
#include <stdint.h>
#include "fenestra_native_sdk.h"
#include "fenestra_z63_module.h"
#include "host.h"

#define FXH_EXTRA_MAX 12u

typedef struct {
    const char *id;                  /* short name, used for the log file <ID>.LOG */
    void (*body)(void);
    uint32_t stack_bytes;            /* 0: 32 KiB */
    uint32_t priority;               /* 0: 33 */
    uint32_t rows;                   /* menu rows wanted, 0..4 */
    const char *title;               /* UTF-8 title of the module's page (Fenestra > External modules) */
    /* extra firmware functions or Port services to resolve (FX_CALL_U64_8 functions); a name written
       "?name" may be missing: its address is then 0, any other missing name keeps the module off */
    const char *extra_names[FXH_EXTRA_MAX];
    uintptr_t *extra_out[FXH_EXTRA_MAX];
} FxhConfig;

int fxh_start(const FxNativeBootstrap *api, FxNativeExports *exports, const FxhConfig *config);

uint32_t fxh_owner(void);            /* this module's owner number, for Port services */
int fxh_stopping(void);
void fxh_sleep(uint32_t ms);
/* Wait until the camera UI is up; 0 when stopping or after `max_ms`. */
int fxh_wait_ui(uint32_t max_ms);
void *fxh_alloc(uint32_t bytes);     /* 16-byte aligned, never freed; 0 when out of memory */

int fxh_open(const char *path, int mode);          /* HOST_READ / HOST_WRITE; fd >= 0 or -1 */
int fxh_read(int fd, void *buf, uint32_t len);     /* bytes read, -1 on error */
int fxh_write(int fd, const void *buf, uint32_t len);
int64_t fxh_seek(int fd, int64_t offset);          /* absolute; new position or -1 */
int64_t fxh_size(int fd);                          /* file length (position kept), -1 on error */
int fxh_close(int fd);
int fxh_remove(const char *path);                  /* 0 on success, else the firmware code (or -1 refused) */
int fxh_rename(const char *from, const char *to);
/* Whole small file into buf (at most cap bytes); bytes read or -1. */
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);

/* code words; KEEP is chosen from the address. 0 on success, else the Port's FxResult. */
int64_t fxh_patch(uint64_t address, const uint32_t *words, uint32_t count, const uint32_t *expected);
int64_t fxh_patch_release(void);

/* menu rows: text is UTF-8; shown the next time the System page is opened. */
void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);   /* a followed by b */
int fxh_rows_show(void);                                      /* register the rows; 1 on success */
uint32_t fxh_presses(uint32_t row);

/* log kept in memory and written to A:\FENESTRA\<ID>.LOG by fxh_log_save() */
void fxh_log_clear(void);
void fxh_log(const char *text);
void fxh_log_num(const char *text, uint64_t value);   /* "text<decimal>\r\n" */
void fxh_log_hex(const char *text, uint64_t value);   /* "text0x<hex>\r\n" */
void fxh_log_save(void);

/* struct host (common/host.h) on the functions above, for the loader-agnostic cores */
void fxh_fill_host(struct host *h);

/* small text helpers */
char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
char *fxh_hex(char *o, uint64_t v, uint32_t digits);
int fxh_words_equal(uint64_t address, const uint32_t *words, uint32_t count);
#endif
