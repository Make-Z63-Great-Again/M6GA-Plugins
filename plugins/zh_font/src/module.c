/* ZH_CN.HIF load/restore state machine behind the font plugin callback. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "zh_font_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "zhfont.gate",
    .gate_id = "zh_font",
    .place = FX_Z63_MENU_PLACE_CAT_SYSTEM,
    .order = 20,
    .title_zh = u"中文字体",
    .title_en = u"Chinese font",
    .help_zh = u"加载扩展界面中文显示字体",
    .help_en = u"Load Chinese UI font",
};

#define FONT_FILE_HANDLE 1u
#define FONT_CHUNK 512u

typedef struct {
    FxSdkClient client;
    FxServiceReply reply;
    uint32_t main_line, work_line;
    uint64_t callback_binding, font_binding;
    uint32_t request_sequence, request_kind;
    uint32_t file_open, font_handle, file_size, header_bytes;
    uint32_t offset, chunk, handle_seen, active_seen, cache_seen;
    int32_t ack_result;
    ZhFontHeader header;
    uint8_t hdr[64], cmap[2], loca[10], chunk_buf[FONT_CHUNK];
} FontState;

static FontState g;

static uint32_t r_u32(uint32_t offset)
{
    const uint8_t *p = g.reply.data + offset;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void zero_bytes(void *dst, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

static void copy_reply(uint8_t *dst, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i) dst[i] = g.reply.data[i];
}

#define FONT_TAKE() do { \
    if (g.client.pending) { \
        FxResult _taken = fx_sdk_take(&g.client, api, &g.reply); \
        if (_taken == FX_BUSY) return 0; \
        if (_taken != FX_OK) return -(int)_taken; \
    } \
} while (0)
#define FONT_START(line) switch (line) { case 0: ;
#define FONT_CALL(line, expression) do { \
    (line) = __LINE__; \
    FxResult _submitted = (expression); \
    if (_submitted == FX_BUSY) return 0; \
    if (_submitted != FX_OK) { (line) = 0; return -(int)_submitted; } \
    return 0; \
    case __LINE__: ; \
} while (0)
#define FONT_YIELD(line) do { (line) = __LINE__; return 0; case __LINE__: ; } while (0)
#define FONT_END() }

static int work_step(const FxServiceModule *api)
{
    FONT_TAKE();
    FONT_START(g.work_line)
    g.ack_result = ZHF_OK;
    g.file_open = 0u;
    g.font_handle = 0u;
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_status(&g.client, api, g.font_binding));
    if (g.reply.result != FX_OK || g.reply.bytes < 16u) {
        g.ack_result = ZHF_ERR_INVALID;
        goto finish;
    }
    g.active_seen = r_u32(0u);
    g.cache_seen = r_u32(4u);
    g.handle_seen = r_u32(8u);
    if (g.request_kind == FX_Z63_CB_FONT_RESTORE) {
        if (!g.handle_seen) {
            g.ack_result = ZHF_OK;
            goto finish;
        }
        if (g.handle_seen == UINT32_MAX) {
            g.ack_result = ZHF_ERR_CORRUPT;
            goto finish;
        }
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_restore(&g.client, api, g.font_binding,
                                          g.handle_seen));
        g.ack_result = g.reply.result == FX_OK ? ZHF_OK : ZHF_ERR_CORRUPT;
        goto finish;
    }
    if (g.active_seen && g.handle_seen && g.handle_seen != UINT32_MAX) {
        g.ack_result = ZHF_ALREADY_ACTIVE;
        goto finish;
    }
    if (g.handle_seen == UINT32_MAX) {
        g.ack_result = ZHF_ERR_CORRUPT;
        goto finish;
    }
    if (g.cache_seen >= ZHF_CACHE_SAFE_LIMIT) {
        g.ack_result = ZHF_ERR_CACHE_FULL;
        goto finish;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_open(&g.client, api, g.font_binding));
    if (g.reply.result != FX_OK) {
        g.ack_result = ZHF_ERR_OPEN;
        goto finish;
    }
    g.file_open = 1u;
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_size(&g.client, api, g.font_binding,
                                        FONT_FILE_HANDLE));
    if (g.reply.result != FX_OK) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_file;
    }
    g.file_size = (uint32_t)g.reply.value[0];
    if (g.file_size < ZHF_HIF_MIN_BYTES || g.file_size > ZHF_HIF_MAX_BYTES) {
        g.ack_result = ZHF_ERR_SIZE;
        goto cleanup_file;
    }
    g.header_bytes = g.file_size < 64u ? g.file_size : 64u;
    zero_bytes(g.hdr, (uint32_t)sizeof(g.hdr));
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_read(&g.client, api, g.font_binding,
                                        FONT_FILE_HANDLE, 0u, g.header_bytes));
    if (g.reply.result != FX_OK || g.reply.bytes != g.header_bytes) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_file;
    }
    copy_reply(g.hdr, g.header_bytes);
    if (zh_hif_parse_header(g.hdr, g.file_size, &g.header) != ZHF_OK) {
        g.ack_result = ZHF_ERR_FORMAT;
        goto cleanup_file;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_read(&g.client, api, g.font_binding,
                                        FONT_FILE_HANDLE, g.header.cmap_off, 2u));
    if (g.reply.result != FX_OK || g.reply.bytes != 2u) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_file;
    }
    copy_reply(g.cmap, 2u);
    if (zh_hif_validate_cmap(&g.header, g.cmap, 2u) != ZHF_OK) {
        g.ack_result = ZHF_ERR_FORMAT;
        goto cleanup_file;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_read(&g.client, api, g.font_binding,
                                        FONT_FILE_HANDLE, g.header.loca_off, 10u));
    if (g.reply.result != FX_OK || g.reply.bytes != 10u) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_file;
    }
    copy_reply(g.loca, 10u);
    if (zh_hif_validate_loca(&g.header, g.loca, 10u) != ZHF_OK) {
        g.ack_result = ZHF_ERR_FORMAT;
        goto cleanup_file;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_alloc(&g.client, api, g.font_binding, g.file_size));
    if (g.reply.result != FX_OK || !g.reply.value[0]) {
        g.ack_result = ZHF_ERR_ALLOC;
        goto cleanup_file;
    }
    g.font_handle = (uint32_t)g.reply.value[0];
    for (g.offset = 0u; g.offset < g.file_size; g.offset += FONT_CHUNK) {
        g.chunk = g.file_size - g.offset;
        if (g.chunk > FONT_CHUNK) g.chunk = FONT_CHUNK;
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_file_read(&g.client, api, g.font_binding,
                                            FONT_FILE_HANDLE, g.offset, g.chunk));
        if (g.reply.result != FX_OK || g.reply.bytes != g.chunk) {
            g.ack_result = ZHF_ERR_READ;
            goto cleanup_both;
        }
        copy_reply(g.chunk_buf, g.chunk);
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_write(&g.client, api, g.font_binding,
                                        g.font_handle, g.offset, g.chunk_buf,
                                        g.chunk));
        if (g.reply.result != FX_OK) {
            g.ack_result = ZHF_ERR_READ;
            goto cleanup_both;
        }
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_file_close(&g.client, api, g.font_binding,
                                         FONT_FILE_HANDLE));
    g.file_open = 0u;
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_prepare(&g.client, api, g.font_binding,
                                      g.font_handle, g.file_size));
    if (g.reply.result != FX_OK) {
        g.ack_result = ZHF_ERR_FORMAT;
        goto cleanup_block;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_clean(&g.client, api, g.font_binding, g.font_handle));
    if (g.reply.result != FX_OK) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_block;
    }
    FONT_CALL(g.work_line,
              fx_sdk_z63_font_publish(&g.client, api, g.font_binding, g.font_handle));
    if (g.reply.result != FX_OK) {
        g.ack_result = ZHF_ERR_READ;
        goto cleanup_block;
    }
    g.font_handle = 0u;
    g.ack_result = ZHF_OK;
    goto finish;

cleanup_both:
    if (g.file_open) {
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_file_close(&g.client, api, g.font_binding,
                                             FONT_FILE_HANDLE));
        g.file_open = 0u;
    }
cleanup_block:
    if (g.font_handle) {
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_free(&g.client, api, g.font_binding,
                                       g.font_handle));
        g.font_handle = 0u;
    }
    goto finish;
cleanup_file:
    if (g.file_open) {
        FONT_CALL(g.work_line,
                  fx_sdk_z63_font_file_close(&g.client, api, g.font_binding,
                                             FONT_FILE_HANDLE));
        g.file_open = 0u;
    }
finish:
    FONT_CALL(g.work_line,
              fx_sdk_z63_callback_ack(&g.client, api, g.callback_binding,
                                      FX_Z63_CB_ZH_FONT, g.request_sequence,
                                      g.ack_result));
    g.request_sequence = 0u;
    g.work_line = 0u;
    return 0;
    FONT_END()
    return 0;
}

static int main_step(const FxServiceModule *api)
{
    FONT_TAKE();
    FONT_START(g.main_line)
    FONT_CALL(g.main_line,
              fx_sdk_open(&g.client, api, FX_Z63_CALLBACK_BINDING,
                          FX_Z63_CALLBACK_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 1;
    g.callback_binding = g.reply.value[0];
    FONT_CALL(g.main_line,
              fx_sdk_z63_callback_attach(&g.client, api, g.callback_binding,
                                         FX_Z63_CB_ZH_FONT));
    if (g.reply.result != FX_OK) return 2;
    FONT_CALL(g.main_line,
              fx_sdk_open(&g.client, api, FX_Z63_FONT_BINDING,
                          FX_Z63_FONT_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 3;
    g.font_binding = g.reply.value[0];
    for (;;) {
        FONT_CALL(g.main_line,
                  fx_sdk_z63_callback_poll(&g.client, api, g.callback_binding,
                                           FX_Z63_CB_ZH_FONT));
        if (g.reply.result != FX_OK) return 4;
        if (g.reply.value[0]) {
            g.request_sequence = (uint32_t)g.reply.value[0];
            g.request_kind = (uint32_t)g.reply.value[1];
            g.work_line = 0u;
            return 0;
        }
        FONT_YIELD(g.main_line);
    }
    FONT_END()
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule))
        return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if ((api->capabilities & FX_SDK_BINDING) != FX_SDK_BINDING) return 3;
    if (g.request_sequence) return work_step(api);
    if (!g.client.pending && mm2_step(&m2, api, &k_m2_spec)) return 0;
    return main_step(api);
}
