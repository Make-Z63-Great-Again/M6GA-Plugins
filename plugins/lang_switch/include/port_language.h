/* camera.system.language v1: RAM-only language switcher and 36-language menu unlock.
 * Never writes SNOR/Flash/NVM; restoring or stopping returns the original RAM locale. */
#ifndef FENESTRA_PORT_LANGUAGE_H
#define FENESTRA_PORT_LANGUAGE_H
#include <stdint.h>

#define LANGUAGE_NAME    "camera.system.language"
#define LANGUAGE_VERSION 1u

enum { LANG_STATUS = 1u, LANG_SET = 2u, LANG_RESTORE = 3u, LANG_SET_CUSTOM = 4u };
enum { LANG_READY = 0u, LANG_TAKEN = 1u, LANG_FAILED = 2u };
enum {
    LANG_PRESET_AUTO_ZHCN = 0u,
    LANG_PRESET_ZHCN = 1u,
    LANG_PRESET_ZHTW = 2u,
    LANG_PRESET_EN = 3u,
    LANG_PRESET_JA = 4u,
    LANG_PRESET_UNLOCK_ONLY = 5u,
    LANG_PRESET_CUSTOM = 6u,
    LANG_PRESET_OFF = 0xffu
};

typedef struct {
    uint32_t preset;
    uint32_t reserved;
} LanguageSet;

typedef struct {
    uint32_t prop;
    uint32_t locale;
} LanguageCustom;

typedef struct {
    uint32_t preset;
    uint32_t unlocked;
    uint32_t reason;
    uint32_t prop;
    uint32_t locale;
    uint32_t reserved;
} LanguageStatus;

#endif
