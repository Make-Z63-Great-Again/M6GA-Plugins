/* ZH_CN.HIF loader/restorer over card.files + camera.assets.font v1.
 * Avoids camera.plugin.callback (not dispatched on v0.4.0-alpha.3) and avoids
 * PORT_FONT_FILE_SIZE/FILE_READ (FILE_SIZE returns 0 and FILE_READ ignores offset
 * in z63_font_runtime.c). Uses fxhost card.files random-access reads instead.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxhost.h"
#include "port_assets_font.h"
#include "zh_font_policy.h"

static uint64_t font_service;
static uint32_t published_handle;

static FxResult font_open_svc(void)
{
    if (font_service) return FX_OK;
    FxResult r = fxh_open_service(PORT_FONT_SERVICE, PORT_FONT_VERSION, &font_service);
    if (r != FX_OK) font_service = 0u;
    return r;
}

static FxResult font_call(uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply)
{
    if (font_open_svc() != FX_OK) return FX_CAPABILITY;
    for (uint32_t t = 0u;; ++t) {
        if (op == PORT_FONT_PUBLISH && fxh_stopping()) return FX_INTERRUPTED;
        FxResult r = fxh_call(font_service, op, data, bytes, reply);
        if (r != FX_BUSY || t >= 20u || fxh_stopping()) return r;
        fxh_sleep(50u);
    }
}

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_exact(int fd, uint8_t *dst, uint32_t bytes)
{
    uint32_t got = 0u;
    while (got < bytes) {
        if (fxh_stopping()) return 0;
        int n = fxh_read(fd, dst + got, bytes - got);
        if (n <= 0) return 0;
        got += (uint32_t)n;
    }
    return 1;
}

int32_t zh_font_query(ZhFontInfo *info)
{
    const FxServiceReply *r = 0;
    *info = (ZhFontInfo){0};
    if (font_open_svc() != FX_OK) return ZHF_ERR_NO_SERVICE;
    FxResult e = font_call(PORT_FONT_STATUS, 0, 0u, &r);
    if (e != FX_OK || !r || r->bytes < sizeof(PortFontStatus)) return ZHF_ERR_INVALID;
    info->available = 1u;
    info->active = rd_u32_le(r->data + 0u);
    info->cache_count = rd_u32_le(r->data + 4u);
    info->handle = rd_u32_le(r->data + 8u);
    info->active_size = rd_u32_le(r->data + 12u);
    return ZHF_OK;
}

/* FREE can refuse a cached font. Reuse only a block matching the entire file. */
static int32_t reuse_font(int fd, uint32_t file_size)
{
    const FxServiceReply *r = 0;
    struct { PortFontMatch hdr; uint8_t data[PORT_FONT_CHUNK_MAX]; } pkt;
    uint32_t matches = UINT32_MAX;
    if (fxh_seek(fd, 0) != 0) return ZHF_ERR_READ;
    for (uint32_t off = 0u; off < file_size; off += PORT_FONT_CHUNK_MAX) {
        uint32_t n = file_size - off;
        if (n > PORT_FONT_CHUNK_MAX) n = PORT_FONT_CHUNK_MAX;
        if (!read_exact(fd, pkt.data, n)) return ZHF_ERR_READ;
        pkt.hdr = (PortFontMatch){file_size, off};
        FxResult e = font_call(PORT_FONT_MATCH, &pkt, (uint32_t)sizeof pkt.hdr + n, &r);
        if (e == FX_ARGUMENT || e == FX_CAPABILITY) return ZHF_OK; /* Older Port. */
        if (e != FX_OK || !r) return ZHF_ERR_INVALID;
        matches &= (uint32_t)r->value[0];
        if (!matches) return ZHF_OK;
    }
    PortFontHandle req = {.handle = 1u + (uint32_t)__builtin_ctz(matches)};
    return font_call(PORT_FONT_PUBLISH, &req, sizeof req, &r) == FX_OK ? ZHF_REUSED_CACHE : ZHF_ERR_INVALID;
}

int32_t zh_font_apply(const char *path)
{
    ZhFontInfo info;
    int32_t q = zh_font_query(&info);
    if (q != ZHF_OK) return q;
    if (info.handle == UINT32_MAX) return ZHF_ERR_OTHER;
    if (info.active && info.handle) return ZHF_ALREADY_ACTIVE;
    if (info.cache_count >= ZHF_CACHE_SAFE_LIMIT) return ZHF_ERR_CACHE_FULL;

    int fd = fxh_open(path ? path : ZH_FONT_REL_PATH, HOST_READ);
    if (fd < 0) return ZHF_ERR_OPEN;

    int32_t err = ZHF_OK;
    uint32_t handle = 0u;
    int64_t sz64 = fxh_size(fd);
    if (sz64 < (int64_t)ZHF_HIF_MIN_BYTES || sz64 > (int64_t)ZHF_HIF_MAX_BYTES) {
        err = ZHF_ERR_SIZE;
        goto out;
    }
    uint32_t file_size = (uint32_t)sz64;
    uint32_t hdr_len = file_size < 64u ? file_size : 64u;
    uint8_t hdr[64] = {0};
    if (fxh_seek(fd, 0) != 0 || !read_exact(fd, hdr, hdr_len)) {
        err = ZHF_ERR_READ;
        goto out;
    }
    ZhFontHeader h;
    if (zh_hif_parse_header(hdr, file_size, &h) != ZHF_OK) {
        err = ZHF_ERR_FORMAT;
        goto out;
    }
    uint8_t cmap[2];
    if (fxh_seek(fd, (int64_t)h.cmap_off) != (int64_t)h.cmap_off || !read_exact(fd, cmap, 2u)) {
        err = ZHF_ERR_READ;
        goto out;
    }
    if (zh_hif_validate_cmap(&h, cmap, 2u) != ZHF_OK) {
        err = ZHF_ERR_FORMAT;
        goto out;
    }
    uint8_t loca[10];
    if (fxh_seek(fd, (int64_t)h.loca_off) != (int64_t)h.loca_off || !read_exact(fd, loca, 10u)) {
        err = ZHF_ERR_READ;
        goto out;
    }
    if (zh_hif_validate_loca(&h, loca, 10u) != ZHF_OK) {
        err = ZHF_ERR_FORMAT;
        goto out;
    }

    if (info.cache_count) {
        err = reuse_font(fd, file_size);
        if (err != ZHF_OK) goto out;
    }
    const FxServiceReply *r = 0;
    PortFontAlloc alloc_req = {.bytes = file_size, .reserved = 0u};
    FxResult e = font_call(PORT_FONT_ALLOC, &alloc_req, (uint32_t)sizeof alloc_req, &r);
    if (e != FX_OK || !r || !r->value[0]) {
        err = e == FX_BUDGET ? ZHF_ERR_ALLOC : ZHF_ERR_INVALID;
        goto out;
    }
    handle = (uint32_t)r->value[0];

    if (fxh_seek(fd, 0) != 0) {
        err = ZHF_ERR_READ;
        goto out;
    }
    struct {
        PortFontChunk hdr;
        uint8_t data[PORT_FONT_CHUNK_MAX];
    } pkt;
    for (uint32_t off = 0u; off < file_size; off += PORT_FONT_CHUNK_MAX) {
        uint32_t chunk = file_size - off;
        if (chunk > PORT_FONT_CHUNK_MAX) chunk = PORT_FONT_CHUNK_MAX;
        if (!read_exact(fd, pkt.data, chunk)) {
            err = ZHF_ERR_READ;
            goto out;
        }
        pkt.hdr = (PortFontChunk){.handle = handle, .offset = off, .size = chunk, .reserved = 0u};
        e = font_call(PORT_FONT_WRITE, &pkt, (uint32_t)sizeof pkt.hdr + chunk, &r);
        if (e != FX_OK) {
            err = ZHF_ERR_READ;
            goto out;
        }
    }
    (void)fxh_close(fd);
    fd = -1;

    PortFontPrepare prep = {.handle = handle, .hif_size = file_size, .reserved = 0u, .reserved2 = 0u};
    if (font_call(PORT_FONT_PREPARE, &prep, (uint32_t)sizeof prep, &r) != FX_OK) {
        err = ZHF_ERR_FORMAT;
        goto out;
    }
    PortFontHandle hreq = {.handle = handle, .reserved = 0u};
    if (font_call(PORT_FONT_CLEAN, &hreq, (uint32_t)sizeof hreq, &r) != FX_OK) {
        err = ZHF_ERR_READ;
        goto out;
    }
    if (font_call(PORT_FONT_PUBLISH, &hreq, (uint32_t)sizeof hreq, &r) != FX_OK) {
        err = ZHF_ERR_READ;
        goto out;
    }
    published_handle = handle;
    handle = 0u;

out:
    if (fd >= 0) (void)fxh_close(fd);
    if (handle) {
        PortFontHandle free_req = {.handle = handle, .reserved = 0u};
        (void)fxh_call(font_service, PORT_FONT_FREE, &free_req, (uint32_t)sizeof free_req, &r);
    }
    return err;
}

int32_t zh_font_restore(void)
{
    ZhFontInfo info;
    int32_t q = zh_font_query(&info);
    if (q != ZHF_OK) return q;
    if (info.handle == UINT32_MAX) return ZHF_ERR_OTHER;
    if (!info.handle) return ZHF_OK;
    /* RESTORE v1 affects the active table, even if another publisher replaced ours. */
    if (fxh_stopping() && info.handle != published_handle) return ZHF_ERR_OTHER;
    const FxServiceReply *r = 0;
    PortFontHandle hreq = {.handle = info.handle, .reserved = 0u};
    FxResult e = font_call(PORT_FONT_RESTORE, &hreq, (uint32_t)sizeof hreq, &r);
    if (e != FX_OK) return ZHF_ERR_CORRUPT;
    published_handle = 0u;
    /* Safe to try freeing once; Port returns FX_BUSY immediately when firmware font cache pins the block. */
    (void)fxh_call(font_service, PORT_FONT_FREE, &hreq, (uint32_t)sizeof hreq, &r);
    return ZHF_OK;
}
