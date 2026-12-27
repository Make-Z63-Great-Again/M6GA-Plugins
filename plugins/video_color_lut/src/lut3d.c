#include "vcl_lut3d.h"

#include <stddef.h>

#define LUT_READ_BUF 1024u

static size_t text_len(const char *s)
{
    size_t n = 0u;
    while (s && s[n])
        n++;
    return n;
}

static int text_starts(const char *s, const char *prefix, size_t n)
{
    for (size_t i = 0u; i < n; i++)
        if (!s[i] || s[i] != prefix[i])
            return 0;
    return 1;
}

static void clear_bytes(void *dst, size_t bytes)
{
    uint8_t *out = dst;
    for (size_t i = 0u; i < bytes; i++)
        out[i] = 0u;
}

static int ascii_ieq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb + 32);
        if (ca != cb)
            return 0;
    }
    return *a == '\0' && *b == '\0';
}

static int word_is(const char *line, const char *word)
{
    while (*line == ' ' || *line == '\t')
        line++;
    while (*word) {
        char ca = *line++;
        char cb = *word++;
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb + 32);
        if (ca != cb)
            return 0;
    }
    return *line == '\0' || *line == ' ' || *line == '\t';
}

/* Strict non-negative decimal in [0,1] as num/den.
 * Allows tiny negative exponents (e.g. 1.5259e-05 in RED cubes); rejects
 * NaN/Inf/overflow. */
static int parse_decimal(const char *tok, uint64_t *out_num, uint64_t *out_den)
{
    if (!tok || !*tok || !out_num || !out_den)
        return -1;
    const char *p = tok;
    int neg = 0;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    uint64_t ip = 0u;
    uint32_t ip_digits = 0u;
    while (*p >= '0' && *p <= '9') {
        ip = ip * 10u + (uint64_t)(*p - '0');
        if (++ip_digits > 3u || ip > 999u)
            return -1;
        p++;
    }
    uint64_t fp = 0u;
    uint64_t den = 1u;
    uint32_t fd = 0u;
    if (*p == '.') {
        p++;
        while (*p >= '0' && *p <= '9') {
            if (++fd > 9u)
                return -1;
            fp = fp * 10u + (uint64_t)(*p - '0');
            den *= 10u;
            p++;
        }
        if (fd == 0u)
            return -1;
    } else if (ip_digits == 0u) {
        return -1;
    }
    int32_t exp = 0;
    if (*p == 'e' || *p == 'E') {
        p++;
        int eneg = 0;
        if (*p == '-') {
            eneg = 1;
            p++;
        } else if (*p == '+') {
            p++;
        }
        uint32_t ed = 0u;
        uint32_t eval = 0u;
        while (*p >= '0' && *p <= '9') {
            if (++ed > 2u)
                return -1;
            eval = eval * 10u + (uint32_t)(*p - '0');
            p++;
        }
        if (ed == 0u || (!eneg && eval != 0u) || eval > 12u)
            return -1;
        exp = eneg ? -(int32_t)eval : (int32_t)eval;
    }
    if (*p != '\0')
        return -1;
    uint64_t num = ip * den + fp;
    if (exp == 0) {
        if (num > den)
            return -1;
    } else {
        uint32_t rem = (uint32_t)(-exp);
        while (rem > 0u) {
            if (den <= UINT64_C(1000000000000)) {
                den *= 10u;
            } else {
                num = (num + 5u) / 10u;
            }
            rem--;
        }
        if (num > den)
            return -1;
    }
    if (neg && num != 0u)
        return -1;
    *out_num = num;
    *out_den = den;
    return 0;
}

static void to_q16(uint64_t num, uint64_t den, uint16_t *out)
{
    uint64_t q = (num * UINT64_C(65535) + den / 2u) / den;
    if (q > UINT64_C(65535))
        q = UINT64_C(65535);
    *out = (uint16_t)q;
}

static int parse_small_int(const char *tok, uint32_t *out)
{
    if (!tok || !*tok || !out)
        return -1;
    uint32_t v = 0u;
    for (const char *p = tok; *p; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        v = v * 10u + (uint32_t)(*p - '0');
        if (v > 1000u)
            return -1;
    }
    *out = v;
    return 0;
}

void vcl_lut3d_init(vcl_lut3d_state *st)
{
    if (!st)
        return;
    clear_bytes(st, sizeof(*st));
    st->active = VCL_LUT3D_INACTIVE;
}

void vcl_lut3d_clear(vcl_lut3d_state *st)
{
    if (!st)
        return;
    if (st->active != VCL_LUT3D_INACTIVE) {
        st->active = VCL_LUT3D_INACTIVE;
        st->generation++;
    }
}

int vcl_lut3d_active(const vcl_lut3d_state *st)
{
    return st && st->active == 0u;
}

uint32_t vcl_lut3d_size(const vcl_lut3d_state *st)
{
    return vcl_lut3d_active(st) ? st->size : 0u;
}

uint64_t vcl_lut3d_generation(const vcl_lut3d_state *st)
{
    return st ? st->generation : 0u;
}

static int parse_line(vcl_lut3d_parser *parser)
{
    char *line = parser->line;
    uint32_t n = parser->line_len;
    line[n] = '\0';
    if (n >= 3u && (uint8_t)line[0] == 0xefu && (uint8_t)line[1] == 0xbbu &&
        (uint8_t)line[2] == 0xbfu) {
        for (uint32_t i = 3u; i <= n; i++)
            line[i - 3u] = line[i];
    }
    char *p = line;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || *p == '#')
        return 0;
    if (word_is(p, "TITLE")) {
        if (parser->started || parser->seen_title || p[5] == '\0' ||
            (p[5] != ' ' && p[5] != '\t'))
            goto bad;
        parser->seen_title = 1;
        return 0;
    }
    char *tok[5] = {0};
    uint32_t nt = 0u;
    while (*p && nt < 5u) {
        tok[nt++] = p;
        while (*p && *p != ' ' && *p != '\t')
            p++;
        if (*p)
            *p++ = '\0';
        while (*p == ' ' || *p == '\t')
            p++;
    }
    if (*p != '\0')
        goto bad;
    if (ascii_ieq(tok[0], "LUT_3D_SIZE")) {
        if (parser->started || parser->seen_size || nt != 2u ||
            parse_small_int(tok[1], &parser->size) != 0)
            goto bad;
        if (parser->size != 17u && parser->size != 33u &&
            parser->size != 65u) {
            parser->error = VCL_LUT3D_ERR_RANGE;
            goto bad;
        }
        parser->total = parser->size * parser->size * parser->size;
        parser->target_grid = parser->size == 17u ? 17u : VCL_LUT3D_MAX_SIZE;
        parser->seen_size = 1;
        return 0;
    }
    if (ascii_ieq(tok[0], "DOMAIN_MIN") || ascii_ieq(tok[0], "DOMAIN_MAX")) {
        int is_max = ascii_ieq(tok[0], "DOMAIN_MAX");
        int *seen = is_max ? &parser->seen_dmax : &parser->seen_dmin;
        if (parser->started || parser->seen_range || *seen || nt != 4u)
            goto bad;
        for (uint32_t i = 1u; i < 4u; i++) {
            uint64_t num, den;
            if (parse_decimal(tok[i], &num, &den) != 0 ||
                num != (is_max ? den : 0u)) {
                parser->error = VCL_LUT3D_ERR_RANGE;
                goto bad;
            }
        }
        *seen = 1;
        return 0;
    }
    if (ascii_ieq(tok[0], "LUT_3D_INPUT_RANGE")) {
        uint64_t lo_n, lo_d, hi_n, hi_d;
        if (parser->started || parser->seen_range ||
            parser->seen_dmin || parser->seen_dmax || nt != 3u ||
            parse_decimal(tok[1], &lo_n, &lo_d) != 0 ||
            parse_decimal(tok[2], &hi_n, &hi_d) != 0 ||
            lo_n != 0u || hi_n != hi_d) {
            parser->error = VCL_LUT3D_ERR_RANGE;
            goto bad;
        }
        parser->seen_range = 1;
        return 0;
    }
    if (!parser->seen_size || nt != 3u)
        goto bad;
    parser->started = 1;
    if (parser->entries >= parser->total)
        goto bad;
    uint32_t entry = parser->entries;
    uint32_t red = entry % parser->size;
    uint32_t green = (entry / parser->size) % parser->size;
    uint32_t blue = entry / (parser->size * parser->size);
    uint32_t step = parser->size == 65u ? 2u : 1u;
    int keep = ((red % step) == 0u && (green % step) == 0u &&
                (blue % step) == 0u);
    uint16_t rgb[3] = {0u, 0u, 0u};
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        uint64_t num, den;
        if (parse_decimal(tok[ch], &num, &den) != 0) {
            parser->error = VCL_LUT3D_ERR_RANGE;
            goto bad;
        }
        /* Still validate every discarded entry, but avoid 64-bit division
         * on discarded rows of a 65-point cube. */
        if (keep)
            to_q16(num, den, &rgb[ch]);
    }
    if (keep) {
        uint32_t grid = parser->target_grid;
        uint32_t index = ((blue / step) * grid + (green / step)) * grid + (red / step);
        parser->table[index * 3u + 0u] = rgb[0];
        parser->table[index * 3u + 1u] = rgb[1];
        parser->table[index * 3u + 2u] = rgb[2];
    }
    parser->entries++;
    return 0;
bad:
    if (!parser->error)
        parser->error = VCL_LUT3D_ERR_FORMAT;
    parser->failed = 1;
    vcl_lut3d_clear(parser->state);
    return parser->error;
}

void vcl_lut3d_parse_begin(vcl_lut3d_parser *parser, vcl_lut3d_state *st)
{
    if (!parser)
        return;
    clear_bytes(parser, sizeof(*parser));
    parser->state = st;
    if (!st) {
        parser->failed = 1;
        parser->error = VCL_LUT3D_ERR_FORMAT;
        return;
    }
    parser->target = 0u;
    /* The only table is about to be overwritten. Publish on finish only. */
    st->active = VCL_LUT3D_INACTIVE;
    parser->table = st->table[0];
}

int vcl_lut3d_parse_feed(vcl_lut3d_parser *parser, const uint8_t *data,
                         uint32_t bytes)
{
    if (!parser || !parser->state || !parser->table || parser->finished ||
        (bytes && !data)) {
        if (parser) {
            parser->failed = 1;
            parser->error = VCL_LUT3D_ERR_FORMAT;
        }
        return VCL_LUT3D_ERR_FORMAT;
    }
    if (parser->failed)
        return parser->error ? parser->error : VCL_LUT3D_ERR_IO;
    if (bytes > VCL_LUT3D_FILE_MAX - parser->bytes) {
        parser->limited = 1;
        parser->failed = 1;
        parser->error = VCL_LUT3D_ERR_LIMIT;
        vcl_lut3d_clear(parser->state);
        return VCL_LUT3D_ERR_LIMIT;
    }
    parser->bytes += bytes;
    for (uint32_t i = 0u; i < bytes; ++i) {
        uint8_t ch = data[i];
        if (!ch) {
            parser->failed = 1;
            parser->error = VCL_LUT3D_ERR_FORMAT;
            return parser->error;
        }
        if (ch == '\r' || ch == '\n') {
            parser->line[parser->line_len] = '\0';
            int rc = parse_line(parser);
            parser->line_len = 0u;
            if (rc != 0)
                return rc;
        } else {
            if (parser->line_len + 1u >= sizeof(parser->line)) {
                parser->failed = 1;
                parser->error = VCL_LUT3D_ERR_IO;
                vcl_lut3d_clear(parser->state);
                return VCL_LUT3D_ERR_IO;
            }
            parser->line[parser->line_len++] = (char)ch;
        }
    }
    return 0;
}

int vcl_lut3d_parse_finish(vcl_lut3d_parser *parser, uint32_t *out_size)
{
    if (!parser || !parser->state)
        return VCL_LUT3D_ERR_FORMAT;
    if (parser->finished)
        return parser->error;
    parser->finished = 1;
    if (parser->failed)
        return parser->error ? parser->error : VCL_LUT3D_ERR_IO;
    if (parser->line_len) {
        int rc = parse_line(parser);
        parser->line_len = 0u;
        if (rc != 0)
            return rc;
    }
    if (!parser->seen_size || parser->entries != parser->total) {
        parser->failed = 1;
        parser->error = VCL_LUT3D_ERR_FORMAT;
        vcl_lut3d_clear(parser->state);
        return VCL_LUT3D_ERR_FORMAT;
    }
    parser->state->size = parser->target_grid;
    parser->state->active = parser->target;
    parser->state->generation++;
    if (out_size)
        *out_size = parser->target_grid;
    return 0;
}

int vcl_lut3d_parse_stream(vcl_lut3d_state *st, vcl_lut3d_read_fn read,
                           void *ctx, uint32_t *out_size)
{
    if (!st || !read)
        return VCL_LUT3D_ERR_FORMAT;
    vcl_lut3d_parser parser;
    vcl_lut3d_parse_begin(&parser, st);
    uint8_t buf[LUT_READ_BUF];
    for (;;) {
        int got = read(ctx, buf, (uint32_t)sizeof(buf));
        if (got < 0 || (uint32_t)got > (uint32_t)sizeof(buf)) {
            vcl_lut3d_clear(st);
            return VCL_LUT3D_ERR_IO;
        }
        if (got == 0)
            break;
        int rc = vcl_lut3d_parse_feed(&parser, buf, (uint32_t)got);
        if (rc != 0)
            return rc;
    }
    return vcl_lut3d_parse_finish(&parser, out_size);
}

const char *vcl_lut3d_log_prefix(uint32_t log_type)
{
    switch (log_type) {
    case VCL_LOG_NLOG:
        return VCL_LUT3D_NLOG_PREFIX;
    case VCL_LOG_SLOG3:
        return VCL_LUT3D_SLOG3_PREFIX;
    case VCL_LOG_LOG3G10:
        return VCL_LUT3D_LOG3G10_PREFIX;
    default:
        return NULL;
    }
}

int vcl_lut3d_path_valid(const char *path)
{
    static const char *const prefixes[] = {
        VCL_LUT3D_NLOG_PREFIX,
        VCL_LUT3D_SLOG3_PREFIX,
        VCL_LUT3D_LOG3G10_PREFIX,
    };
    if (!path)
        return 0;
    size_t len = text_len(path);
    if (len >= VCL_LUT3D_PATH_MAX)
        return 0;
    size_t plen = 0u;
    for (size_t k = 0u; k < sizeof(prefixes) / sizeof(prefixes[0]); k++) {
        size_t candidate = text_len(prefixes[k]);
        if (text_starts(path, prefixes[k], candidate)) {
            plen = candidate;
            break;
        }
    }
    if (plen == 0u || len <= plen)
        return 0;
    if (path[plen] == '.' && (path[plen + 1u] == '\0' || path[plen + 1u] == '.'))
        return 0;
    for (size_t i = plen; i < len; i++)
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
            return 0;
    return 1;
}

int vcl_lut3d_sample_q16(const vcl_lut3d_state *st, uint16_t r, uint16_t g,
                         uint16_t b, uint16_t out[3])
{
    if (!st || !out)
        return 0;
    if (st->active != 0u)
        return 0;
    uint32_t n = st->size;
    if (n != 17u && n != VCL_LUT3D_MAX_SIZE)
        return 0;
    const uint16_t *t = st->table[st->active];
    uint32_t maxv = n - 1u;
    uint32_t sr = (uint32_t)r * maxv;
    uint32_t sg = (uint32_t)g * maxv;
    uint32_t sb = (uint32_t)b * maxv;
    uint32_t r0 = sr / 65535u, fr = sr % 65535u;
    uint32_t g0 = sg / 65535u, fg = sg % 65535u;
    uint32_t b0 = sb / 65535u, fb = sb % 65535u;
    uint32_t w[3] = {fr, fg, fb};
    uint32_t step[3] = {r0 < maxv ? 3u : 0u, g0 < maxv ? 3u * n : 0u,
                        b0 < maxv ? 3u * n * n : 0u};
    for (uint32_t i = 0u; i < 2u; i++) {
        for (uint32_t j = i + 1u; j < 3u; j++) {
            if (w[j] > w[i]) {
                uint32_t tw = w[i];
                w[i] = w[j];
                w[j] = tw;
                uint32_t ta = step[i];
                step[i] = step[j];
                step[j] = ta;
            }
        }
    }
    /* Round w * 65536 / 65535. The four nonnegative weights sum to 65536. */
    for (uint32_t i = 0; i < 3; ++i)
        w[i] += w[i] >= 32768u;
    const uint16_t *c0 = t + ((b0 * n + g0) * n + r0) * 3u;
    const uint16_t *c1 = c0 + step[0];
    const uint16_t *c2 = c1 + step[1];
    const uint16_t *c3 = c2 + step[2];
    for (uint32_t ch = 0; ch < 3; ++ch) {
        uint32_t value = c0[ch] * (65536u - w[0]) + c1[ch] * (w[0] - w[1]) +
                         c2[ch] * (w[1] - w[2]) + c3[ch] * w[2];
        out[ch] = (uint16_t)((value + 32768u) >> 16);
    }
    return 1;
}

static uint32_t lut_strength_q15(uint32_t strength)
{
    if (strength > 100u)
        strength = 100u;
    return (strength * 32768u + 50u) / 100u;
}

int vcl_lut3d_sample_mix_q16(const vcl_lut3d_state *st, uint16_t r, uint16_t g,
                             uint16_t b, uint32_t strength, uint16_t out[3])
{
    if (!st || !out)
        return 0;
    uint16_t raw[3];
    if (!vcl_lut3d_sample_q16(st, r, g, b, raw))
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    uint16_t src[3] = {r, g, b};
    for (uint32_t i = 0u; i < 3u; i++) {
        uint32_t v = (uint32_t)(((uint64_t)raw[i] * w +
                                 (uint64_t)src[i] * inv + 16384u) >> 15);
        out[i] = (uint16_t)(v > 65535u ? 65535u : v);
    }
    return 1;
}

int vcl_lut3d_render_rgb16(const vcl_lut3d_state *st, uint64_t generation,
                           uint32_t route, uint32_t strength,
                           const uint16_t *src, uint32_t pixels,
                           uint16_t *scratch, uint32_t capacity_pixels,
                           vcl_lut3d_outputs *out)
{
    if (!out)
        return 0;
    out->monitor = out->record = NULL;
    if (!src || !pixels || route >= VCL_VA_MODE_COUNT || strength > 100u ||
        pixels > UINT32_MAX / (3u * sizeof(*src)))
        return 0;
    if (route == VCL_VA_MODE_OFF || !strength) {
        out->monitor = out->record = src;
        return 1;
    }
    uintptr_t a = (uintptr_t)src, b = (uintptr_t)scratch;
    if (!scratch || capacity_pixels < pixels || !vcl_lut3d_active(st) ||
        generation != st->generation || (a > b ? a - b : b - a) < pixels * 3u * sizeof(*src))
        return 0;
    for (uint32_t i = 0; i < 3u * pixels; i += 3u) {
        if (!vcl_lut3d_sample_mix_q16(st, src[i], src[i + 1], src[i + 2], strength, scratch + i))
            return 0;
    }
    out->monitor = (route & VCL_VA_MODE_MONITOR) ? scratch : src;
    out->record = (route & VCL_VA_MODE_BURN) ? scratch : src;
    return 1;
}

/* The camera's 229-point Log table is indexed by scene light on a non-uniform
 * grid, not by the Log code. A LUT made for that Log therefore has to be looked
 * up with the code the camera would have written: out[i] = LUT(base[i]). */
int vcl_lut3d_resample_curve229_q15(const vcl_lut3d_state *st, uint32_t strength,
                                    const uint16_t base[229],
                                    uint16_t out[229])
{
    if (!st || !base || !out || !vcl_lut3d_active(st))
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    for (uint32_t i = 0u; i < 229u; i++) {
        uint32_t code = base[i] > 32767u ? 32767u : base[i];
        uint16_t u = (uint16_t)((code * 65535u + 16383u) / 32767u);
        uint16_t rgb[3];
        if (!vcl_lut3d_sample_q16(st, u, u, u, rgb))
            return 0;
        uint32_t avg = ((uint32_t)rgb[0] + (uint32_t)rgb[1] +
                        (uint32_t)rgb[2] + 1u) / 3u;
        uint64_t q = ((uint64_t)avg * 32767u + 32767u) / 65535u;
        if (q > 32767u)
            q = 32767u;
        uint32_t mixed = (uint32_t)(((uint64_t)q * w +
                                     (uint64_t)code * inv + 16384u) >> 15);
        out[i] = (uint16_t)(mixed > 32767u ? 32767u : mixed);
    }
    return 1;
}
