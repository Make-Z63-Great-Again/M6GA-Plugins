#ifndef FENESTRA_Z63_MENU3_H
#define FENESTRA_Z63_MENU3_H

/* Self-contained declarative Native Menu Abstraction Layer ABI (z63.menu v3).
 * Matches M6GA-Fenestra src/platform/z63_c201/z63_menu3_abi.h byte-for-byte. */

#include <stdint.h>

#define FX_Z63_MENU3_VERSION 3u
#define FX_Z63_MENU3_ID_BYTES 32u
#define FX_Z63_MENU3_TITLE_UTF16 24u
#define FX_Z63_MENU3_HELP_UTF16 32u
#define FX_Z63_MENU3_OPT_UTF16 16u
#define FX_Z63_MENU3_BADGE_BYTES 16u
#define FX_Z63_MENU3_UNIT_UTF16 8u
#define FX_Z63_MENU3_LIST_CHUNK 8u
#define FX_Z63_MENU3_LIST_LABEL_UTF16 20u
#define FX_Z63_MENU3_COND_MAX 4u
#define FX_Z63_MENU3_OPTIONS 4u

enum {
    FX_Z63_MENU3_QUERY_CAPS      = 0u,
    FX_Z63_MENU3_INSERT_ROW      = 1u,
    FX_Z63_MENU3_ATTACH_SUBPAGE  = 2u,
    FX_Z63_MENU3_MUTEX_OPTION    = 3u,
    FX_Z63_MENU3_LIST_EXTEND     = 4u,
    FX_Z63_MENU3_BADGE_BIND      = 5u,
    FX_Z63_MENU3_OVERRIDE_TEXT   = 6u,
    FX_Z63_MENU3_ROW_STATE       = 7u,
    FX_Z63_MENU3_KEY_SHORTCUT    = 8u,
    FX_Z63_MENU3_VALUE_SLIDER    = 9u,
    FX_Z63_MENU3_PAGE_HOOK       = 10u,
    FX_Z63_MENU3_IMENU_BIND      = 11u,
    FX_Z63_MENU3_BATCH_BEGIN     = 12u,
    FX_Z63_MENU3_BATCH_COMMIT    = 13u,
    FX_Z63_MENU3_BATCH_ABORT     = 14u,
    FX_Z63_MENU3_UNREGISTER      = 15u,
    FX_Z63_MENU3_POLL_EVENT      = 16u,
    FX_Z63_MENU3_SET_VALUE       = 17u,
    FX_Z63_MENU3_QUERY_CONDITION = 18u,
    FX_Z63_MENU3_QUERY_TARGET = 19u,
    FX_Z63_MENU3_OP_COUNT
};

#define FX_Z63_M3_CMD(op) (FX_Z63_MENU3_VERSION * 256u + (op))

#define FX_Z63_M3_CAP_INSERT_ROW     (1u << 0)
#define FX_Z63_M3_CAP_ATTACH_SUBPAGE (1u << 1)
#define FX_Z63_M3_CAP_MUTEX_OPTION   (1u << 2)
#define FX_Z63_M3_CAP_LIST_EXTEND    (1u << 3)
#define FX_Z63_M3_CAP_BADGE_BIND     (1u << 4)
#define FX_Z63_M3_CAP_OVERRIDE_TEXT  (1u << 5)
#define FX_Z63_M3_CAP_ROW_STATE      (1u << 6)
#define FX_Z63_M3_CAP_KEY_SHORTCUT   (1u << 7)
#define FX_Z63_M3_CAP_VALUE_SLIDER   (1u << 8)
#define FX_Z63_M3_CAP_PAGE_HOOK      (1u << 9)
#define FX_Z63_M3_CAP_IMENU_BIND     (1u << 10)
#define FX_Z63_M3_CAP_ATOMIC_BATCH   (1u << 11)
#define FX_Z63_M3_CAP_ALL            ((1u << 12) - 1u)

enum {
    FX_Z63_M3_COND_ALWAYS = 0u,
    FX_Z63_M3_COND_MASTER_ON,
    FX_Z63_M3_COND_FEATURE_GATE_ON,
    FX_Z63_M3_COND_RECORDING_IDLE,
    FX_Z63_M3_COND_RECORDING_ACTIVE,
    FX_Z63_M3_COND_PARENT_ROW_EQ,
    FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ,
    FX_Z63_M3_COND_VIDEO_FILE_TYPE_MASK,
    FX_Z63_M3_COND_VIDEO_TONE_EQ,
    FX_Z63_M3_COND_VIDEO_TONE_MASK,
    FX_Z63_M3_COND_PHOTO_AREA_EQ,
    FX_Z63_M3_COND_PHOTO_AREA_MASK,
    FX_Z63_M3_COND_PHOTO_QUALITY_EQ,
    FX_Z63_M3_COND_AF_MODE_EQ,
    FX_Z63_M3_COND_AF_SUBJECT_EQ,
    FX_Z63_M3_COND_PLAYBACK_MODE,
    FX_Z63_M3_COND_LOCALE_EQ,
    FX_Z63_M3_COND_ROW_VALUE_EQ,
    FX_Z63_M3_COND_KIND_COUNT
};
#define FX_Z63_M3_COND_NOT (1u << 0)
#define FX_Z63_M3_COND_OR  (1u << 1)

enum {
    FX_Z63_M3_POS_APPEND = 0u,
    FX_Z63_M3_POS_BEFORE = 1u,
    FX_Z63_M3_POS_AFTER  = 2u
};

enum {
    FX_Z63_M3_TARGET_OWN_PAGE     = 1u,
    FX_Z63_M3_TARGET_M2_SUBPAGE   = 2u,
    FX_Z63_M3_TARGET_M2_LIST      = 3u,
    FX_Z63_M3_TARGET_MUTEX_CYCLE  = 4u,
    FX_Z63_M3_TARGET_TOGGLE_ROW   = 5u,
    FX_Z63_M3_TARGET_EVENT_ONLY   = 6u
};

enum {
    FX_Z63_M3_LIST_GENERIC       = 0u,
    FX_Z63_M3_LIST_GRID_STILL    = 1u,
    FX_Z63_M3_LIST_GRID_VIDEO    = 2u,
    FX_Z63_M3_LIST_LANGUAGE      = 3u,
    FX_Z63_M3_LIST_SHUTTER_SOUND = 4u,
    FX_Z63_M3_LIST_PICTURE_CTRL  = 5u,
    FX_Z63_M3_LIST_CUSTOM_WB     = 6u,
    FX_Z63_M3_LIST_TARGET_COUNT
};

enum { FX_Z63_M3_CTX_ANY = 0u, FX_Z63_M3_CTX_PHOTO = 1u, FX_Z63_M3_CTX_VIDEO = 2u, FX_Z63_M3_CTX_PLAYBACK = 3u };
enum { FX_Z63_M3_KEY_RIGHT = 1u, FX_Z63_M3_KEY_IMENU = 2u, FX_Z63_M3_KEY_FN1 = 3u,
       FX_Z63_M3_KEY_FN2 = 4u, FX_Z63_M3_KEY_FN3 = 5u, FX_Z63_M3_KEY_DISP = 6u };
enum { FX_Z63_M3_IMENU_PHOTO = 1u, FX_Z63_M3_IMENU_VIDEO = 2u, FX_Z63_M3_IMENU_PLAYBACK = 3u };

#define FX_Z63_M3_HOOK_ENTER (1u << 0)
#define FX_Z63_M3_HOOK_EXIT  (1u << 1)

#define FX_Z63_M3_FLAG_EXCLUSIVE  (1u << 0)
#define FX_Z63_M3_FLAG_KEEP_GATE  (1u << 1)
#define FX_Z63_M3_FLAG_CLEAR      (1u << 2)
#define FX_Z63_M3_FLAG_POS_BEFORE (1u << 3)
#define FX_Z63_M3_FLAG_POS_AFTER  (1u << 4)
#define FX_Z63_M3_FLAG_NO_BACK    (1u << 5)

/* Verified Z6III C2.01 native video page/row IDs shared with video_native_pages. */
#define FX_Z63_M3_PAGE_VIDEO_ROOT   0x10au
#define FX_Z63_M3_PAGE_VIDEO_FILE   0x116u
#define FX_Z63_M3_PAGE_VIDEO_TONE   0x117u
#define FX_Z63_M3_PAGE_VIDEO_FRAME  0x118u
#define FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY 0x119u
#define FX_Z63_M3_ROW_NRAW_QUALITY  0x31b5u
#define FX_Z63_M3_ROW_NRAW_A        0x3184u
#define FX_Z63_M3_ROW_NRAW_B        0x3185u
#define FX_Z63_M3_ROW_NRAW_HIGH     0x31b6u
#define FX_Z63_M3_ROW_NRAW_NORMAL   0x31b7u
#define FX_Z63_M3_ROW_PRORES_HQ     0x31b9u
#define FX_Z63_M3_ROW_H265_10       0x31bau
#define FX_Z63_M3_ROW_H265_8        0x31bbu
#define FX_Z63_M3_RATE_BASE         0x7200u
#define FX_Z63_M3_RATE_GROUP        3u
#define FX_Z63_M3_NATIVE_ROW        2u
#define FX_Z63_M3_EVIDENCE_FIXED    (1u << 0)
typedef struct {
    uint32_t size, version, scope, group, page_id, row_or_slot;
} FxZ63Menu3TargetQuery;
typedef struct {
    uint32_t size, version, evidence, ops_mask;
} FxZ63Menu3TargetInfo;
#define FX_Z63_M3_ROW_PRORES_NLOG   0x30fcu
#define FX_Z63_M3_ROW_H265_NLOG     0x30ffu
#define FX_Z63_M3_ROW_NRAW_A_NLOG   0x3187u
#define FX_Z63_M3_ROW_NRAW_B_NLOG   0x3189u
#define FX_Z63_M3_FILE_GRADE_BASE   11821u
#define FX_Z63_M3_FILE_SINGLE_ID    0x31e1u
#define FX_Z63_M3_ROW_NRAW_FINE     0x31e2u
#define FX_Z63_M3_ROW_NRAW_BASIC    0x31e3u
#define FX_Z63_M3_TONE_PR_SLOG3     11824u
#define FX_Z63_M3_TONE_PR_LOG3G10   11825u
#define FX_Z63_M3_TONE_HV_SLOG3     11826u
#define FX_Z63_M3_TONE_HV_LOG3G10   11828u

/* Verified Z6III C2.01 native photo page/row IDs (semantic IDs only). */
#define FX_Z63_M3_PAGE_PHOTO_AREA_ROOT    0x002bu
#define FX_Z63_M3_PAGE_PHOTO_AREA         0x002cu
#define FX_Z63_M3_PAGE_PHOTO_TONE         0x002du
#define FX_Z63_M3_PAGE_PHOTO_PICTURE_CTRL 0x0056u
#define FX_Z63_M3_ROW_PHOTO_AREA_ENTRY    0x2a27u
#define FX_Z63_M3_ROW_PHOTO_AREA_169      0x2ccfu
#define FX_Z63_M3_ROW_PHOTO_AREA_239      0x7f70u
#define FX_Z63_M3_ROW_PHOTO_AREA_6524     0x7f71u

enum {
    FX_Z63_M3_EV_NONE = 0u,
    FX_Z63_M3_EV_ROW_CLICK,
    FX_Z63_M3_EV_TOGGLE,
    FX_Z63_M3_EV_CHOICE,
    FX_Z63_M3_EV_MUTEX_SELECT,
    FX_Z63_M3_EV_STOCK_SELECT,
    FX_Z63_M3_EV_LIST_PICK,
    FX_Z63_M3_EV_SUBPAGE_ENTER,
    FX_Z63_M3_EV_SUBPAGE_EXIT,
    FX_Z63_M3_EV_SLIDER_CHANGE,
    FX_Z63_M3_EV_KEY_SHORTCUT,
    FX_Z63_M3_EV_PAGE_ENTER,
    FX_Z63_M3_EV_PAGE_EXIT,
    FX_Z63_M3_EV_CONFLICT_REVOKED
};

typedef struct { uint16_t kind, flags; uint32_t target, value; } FxZ63Menu3Cond;
typedef struct {
    uint32_t version, size, ops_mask, cond_mask, list_targets_mask;
    uint32_t max_bindings, max_list_items, max_events, max_batch, reserved[3];
} FxZ63Menu3Caps;
typedef struct {
    uint32_t size, version, group, page_id, stock_row_id, target_kind, target_handle, reserved;
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3Subpage;
typedef struct {
    uint32_t size, version, group, page_id, group_key, option_id, right_subpage_handle, flags;
    int32_t order;
    char id[FX_Z63_MENU3_ID_BYTES], badge[FX_Z63_MENU3_BADGE_BYTES];
    uint16_t title_zh[FX_Z63_MENU3_TITLE_UTF16], title_en[FX_Z63_MENU3_TITLE_UTF16];
    uint16_t help_zh[FX_Z63_MENU3_HELP_UTF16], help_en[FX_Z63_MENU3_HELP_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
    uint32_t anchor_row_id;
} FxZ63Menu3Mutex;
typedef struct {
    uint32_t size, version, group, page_id, anchor_row_id, position, control;
    int32_t order;
    uint32_t option_count, value, flags, reserved;
    char id[FX_Z63_MENU3_ID_BYTES];
    uint16_t title_zh[FX_Z63_MENU3_TITLE_UTF16], title_en[FX_Z63_MENU3_TITLE_UTF16];
    uint16_t help_zh[FX_Z63_MENU3_HELP_UTF16], help_en[FX_Z63_MENU3_HELP_UTF16];
    uint16_t options[FX_Z63_MENU3_OPTIONS][FX_Z63_MENU3_OPT_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3Insert;
typedef struct {
    uint32_t size, version, target_kind, group, page_id, stock_row_id, total, offset;
    uint32_t count, selected, flags, reserved;
    uint16_t labels[FX_Z63_MENU3_LIST_CHUNK][FX_Z63_MENU3_LIST_LABEL_UTF16];
    uint32_t values[FX_Z63_MENU3_LIST_CHUNK];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3ListExtend;
typedef struct {
    uint32_t size, version, group, page_id, row_id, handle, flags, reserved;
    uint16_t label[FX_Z63_MENU3_LIST_LABEL_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3Badge;
typedef struct {
    uint32_t size, version, group, page_id, stock_row_id, flags, reserved[2];
    uint16_t title_zh[FX_Z63_MENU3_TITLE_UTF16], title_en[FX_Z63_MENU3_TITLE_UTF16];
    uint16_t help_zh[FX_Z63_MENU3_HELP_UTF16], help_en[FX_Z63_MENU3_HELP_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3TextOverride;
typedef struct {
    uint32_t size, version, group, page_id, stock_row_id, visible, enabled, flags;
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3RowState;
typedef struct {
    uint32_t size, version, context, key_role, target_kind, target_handle, flags, reserved;
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3Shortcut;
typedef struct {
    uint32_t size, version, group, page_id, anchor_row_id, position;
    int32_t order;
    uint32_t flags;
    int32_t min_val, max_val, step, value;
    char id[FX_Z63_MENU3_ID_BYTES];
    uint16_t unit[FX_Z63_MENU3_UNIT_UTF16];
    uint16_t title_zh[FX_Z63_MENU3_TITLE_UTF16], title_en[FX_Z63_MENU3_TITLE_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3Slider;
typedef struct {
    uint32_t size, version, group, page_id, event_mask, flags, reserved[2];
} FxZ63Menu3PageHook;
typedef struct {
    uint32_t size, version, imenu_page, slot_index, target_kind, target_handle, flags, reserved;
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} FxZ63Menu3ImenuBind;
typedef struct {
    uint32_t handle, kind, group, page_id, row_or_option, value, flags, reserved;
} FxZ63Menu3Event;
typedef struct { uint32_t handle; int32_t value; } FxZ63Menu3SetValue;

_Static_assert(sizeof(FxZ63Menu3Cond) == 12u, "menu3 cond ABI");
_Static_assert(sizeof(FxZ63Menu3Caps) == 48u, "menu3 caps ABI");
_Static_assert(sizeof(FxZ63Menu3Subpage) == 80u, "menu3 subpage ABI");
_Static_assert(sizeof(FxZ63Menu3Mutex) == 360u, "menu3 mutex ABI");
_Static_assert(sizeof(FxZ63Menu3Insert) == 480u, "menu3 insert ABI");
_Static_assert(sizeof(FxZ63Menu3ListExtend) == 448u, "menu3 list extend ABI");
_Static_assert(sizeof(FxZ63Menu3Badge) == 120u, "menu3 badge ABI");
_Static_assert(sizeof(FxZ63Menu3TextOverride) == 304u, "menu3 text override ABI");
_Static_assert(sizeof(FxZ63Menu3RowState) == 80u, "menu3 row state ABI");
_Static_assert(sizeof(FxZ63Menu3Shortcut) == 80u, "menu3 shortcut ABI");
_Static_assert(sizeof(FxZ63Menu3Slider) == 240u, "menu3 slider ABI");
_Static_assert(sizeof(FxZ63Menu3PageHook) == 32u, "menu3 page hook ABI");
_Static_assert(sizeof(FxZ63Menu3ImenuBind) == 80u, "menu3 imenu bind ABI");
_Static_assert(sizeof(FxZ63Menu3Event) == 32u, "menu3 event ABI");
_Static_assert(sizeof(FxZ63Menu3SetValue) == 8u, "menu3 set value ABI");

#endif /* FENESTRA_Z63_MENU3_H */
