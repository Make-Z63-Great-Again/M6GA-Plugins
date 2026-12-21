#include "vcl_lut3d.h"

#include <stddef.h>

#define LUT_READ_BUF 8192u

typedef struct {
    vcl_lut3d_read_fn read;
    void *ctx;
    uint8_t buf[LUT_READ_BUF];
    uint32_t pos;
    uint32_t len;
    uint32_t total;
    int eof;
    int failed;
    int limited;
} LutStream;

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

static int stream_byte(LutStream *s)
{
    if (s->pos >= s->len) {
        if (s->eof || s->failed)
            return -1;
        int got = s->read(s->ctx, s->buf, (uint32_t)sizeof(s->buf));
        if (got < 0 || (uint32_t)got > (uint32_t)sizeof(s->buf)) {
            s->failed = 1;
            return -1;
        }
        if (got == 0) {
            s->eof = 1;
            return -1;
        }
        if ((uint64_t)s->total + (uint32_t)got > VCL_LUT3D_FILE_MAX) {
            s->failed = 1;
            s->limited = 1;
            return -1;
        }
        s->total += (uint32_t)got;
        s->pos = 0u;
        s->len = (uint32_t)got;
    }
    return (int)s->buf[s->pos++];
}

static void clear_bytes(void *dst, size_t bytes)
{
    uint8_t *out = dst;
    for (size_t i = 0u; i < bytes; i++)
        out[i] = 0u;
}

/* Returns 1 for a line (LF/CRLF/CR, possibly empty), 0 at EOF, -1 on error. */
static int next_line(LutStream *s, char *line, uint32_t cap)
{
    uint32_t n = 0u;
    int ch = -1;
    while ((ch = stream_byte(s)) >= 0) {
        if (ch == '\r' || ch == '\n')
            break;
        if (n + 1u >= cap)
            return -1;
        line[n++] = (char)ch;
    }
    if (s->failed)
        return -1;
    line[n] = '\0';
    if (n == 0u && ch < 0)
        return 0;
    if (n >= 3u && (uint8_t)line[0] == 0xefu && (uint8_t)line[1] == 0xbbu &&
        (uint8_t)line[2] == 0xbfu) {
        for (uint32_t i = 3u; i <= n; i++)
            line[i - 3u] = line[i];
    }
    return 1;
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
    return st && st->active <= 1u;
}

uint32_t vcl_lut3d_size(const vcl_lut3d_state *st)
{
    return vcl_lut3d_active(st) ? st->size : 0u;
}

uint64_t vcl_lut3d_generation(const vcl_lut3d_state *st)
{
    return st ? st->generation : 0u;
}

int vcl_lut3d_parse_stream(vcl_lut3d_state *st, vcl_lut3d_read_fn read,
                           void *ctx, uint32_t *out_size)
{
    if (!st || !read)
        return VCL_LUT3D_ERR_FORMAT;
    LutStream s;
    clear_bytes(&s, sizeof(s));
    s.read = read;
    s.ctx = ctx;
    uint32_t cur = st->active;
    uint32_t target = cur == 0u ? 1u : 0u;
    uint16_t *table = st->table[target];
    clear_bytes(table, sizeof(st->table[0]));
    char line[256];
    uint32_t size = 0u;
    uint32_t target_grid = 0u;
    uint32_t total = 0u;
    uint32_t entries = 0u;
    int seen_size = 0, seen_dmin = 0, seen_dmax = 0, seen_range = 0, seen_title = 0;
    int started = 0;
    int err = VCL_LUT3D_ERR_FORMAT;
    int rc;
    while ((rc = next_line(&s, line, (uint32_t)sizeof(line))) > 0) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0' || *p == '#')
            continue;
        if (word_is(p, "TITLE")) {
            if (started || seen_title || p[5] == '\0' ||
                (p[5] != ' ' && p[5] != '\t'))
                goto bad;
            seen_title = 1;
            continue;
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
            if (started || seen_size || nt != 2u ||
                parse_small_int(tok[1], &size) != 0)
                goto bad;
            if (size != 17u && size != 33u && size != 65u) {
                err = VCL_LUT3D_ERR_RANGE;
                goto bad;
            }
            total = size * size * size;
            target_grid = size == 17u ? 17u : 33u;
            seen_size = 1;
            continue;
        }
        if (ascii_ieq(tok[0], "DOMAIN_MIN") || ascii_ieq(tok[0], "DOMAIN_MAX")) {
            int is_max = ascii_ieq(tok[0], "DOMAIN_MAX");
            int *seen = is_max ? &seen_dmax : &seen_dmin;
            if (started || *seen || nt != 4u)
                goto bad;
            for (uint32_t i = 1u; i < 4u; i++) {
                uint64_t num, den;
                if (parse_decimal(tok[i], &num, &den) != 0 ||
                    num != (is_max ? den : 0u)) {
                    err = VCL_LUT3D_ERR_RANGE;
                    goto bad;
                }
            }
            *seen = 1;
            continue;
        }
        if (ascii_ieq(tok[0], "LUT_3D_INPUT_RANGE")) {
            uint64_t lo_n, lo_d, hi_n, hi_d;
            if (started || seen_range || seen_dmin || seen_dmax || nt != 3u ||
                parse_decimal(tok[1], &lo_n, &lo_d) != 0 ||
                parse_decimal(tok[2], &hi_n, &hi_d) != 0 ||
                lo_n != 0u || hi_n != hi_d) {
                err = VCL_LUT3D_ERR_RANGE;
                goto bad;
            }
            seen_range = 1;
            continue;
        }
        if (!seen_size || nt != 3u)
            goto bad;
        started = 1;
        if (entries >= total)
            goto bad;
        uint16_t rgb[3];
        for (uint32_t ch = 0u; ch < 3u; ch++) {
            uint64_t num, den;
            if (parse_decimal(tok[ch], &num, &den) != 0) {
                err = VCL_LUT3D_ERR_RANGE;
                goto bad;
            }
            to_q16(num, den, &rgb[ch]);
        }
        /* For 65^3 cubes keep every even sample to downsample to 33^3 in place. */
        uint32_t red = entries % size;
        uint32_t green = (entries / size) % size;
        uint32_t blue = entries / (size * size);
        if (size != 65u || ((red | green | blue) & 1u) == 0u) {
            uint32_t index = size == 65u
                ? (((blue >> 1) * 33u + (green >> 1)) * 33u + (red >> 1))
                : entries;
            table[index * 3u + 0u] = rgb[0];
            table[index * 3u + 1u] = rgb[1];
            table[index * 3u + 2u] = rgb[2];
        }
        entries++;
    }
    if (rc < 0 || s.failed) {
        vcl_lut3d_clear(st);
        return s.limited ? VCL_LUT3D_ERR_LIMIT : VCL_LUT3D_ERR_IO;
    }
    if (!seen_size || entries != total)
        goto bad;
    st->size = target_grid;
    st->active = target;
    st->generation++;
    if (out_size)
        *out_size = target_grid;
    return 0;
bad:
    vcl_lut3d_clear(st);
    return err;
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

static uint16_t lut_corner(const uint16_t *t, uint32_t n,
                           uint32_t r0, uint32_t g0, uint32_t b0,
                           uint32_t mask, uint32_t ch)
{
    uint32_t r = r0 + (mask & 1u);
    uint32_t g = g0 + ((mask >> 1) & 1u);
    uint32_t b = b0 + ((mask >> 2) & 1u);
    if (r >= n)
        r = n - 1u;
    if (g >= n)
        g = n - 1u;
    if (b >= n)
        b = n - 1u;
    return t[((b * n + g) * n + r) * 3u + ch];
}

int vcl_lut3d_sample_q16(const vcl_lut3d_state *st, uint16_t r, uint16_t g,
                         uint16_t b, uint16_t out[3])
{
    if (!st || !out)
        return 0;
    if (st->active > 1u)
        return 0;
    uint32_t n = st->size;
    if (n != 17u && n != 33u)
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
    uint32_t ax[3] = {0u, 1u, 2u};
    for (uint32_t i = 0u; i < 2u; i++) {
        for (uint32_t j = i + 1u; j < 3u; j++) {
            if (w[j] > w[i]) {
                uint32_t tw = w[i];
                w[i] = w[j];
                w[j] = tw;
                uint32_t ta = ax[i];
                ax[i] = ax[j];
                ax[j] = ta;
            }
        }
    }
    uint64_t nw[3];
    for (uint32_t i = 0u; i < 3u; i++)
        nw[i] = ((uint64_t)w[i] * 65536u + 32767u) / 65535u;
    uint32_t m0 = 1u << ax[0];
    uint32_t m1 = m0 | (1u << ax[1]);
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        int64_t c0 = lut_corner(t, n, r0, g0, b0, 0u, ch);
        int64_t c1 = lut_corner(t, n, r0, g0, b0, m0, ch);
        int64_t c2 = lut_corner(t, n, r0, g0, b0, m1, ch);
        int64_t c3 = lut_corner(t, n, r0, g0, b0, 7u, ch);
        int64_t v = c0 << 16;
        v += (c1 - c0) * (int64_t)nw[0];
        v += (c2 - c1) * (int64_t)nw[1];
        v += (c3 - c2) * (int64_t)nw[2];
        v = (v + 32768) >> 16;
        if (v < 0)
            v = 0;
        if (v > 65535)
            v = 65535;
        out[ch] = (uint16_t)v;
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

int vcl_lut3d_resample_curve229_q15(const vcl_lut3d_state *st, uint32_t strength,
                                    uint16_t out[229])
{
    if (!st || !out || !vcl_lut3d_active(st))
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    for (uint32_t i = 0u; i < 229u; i++) {
        uint32_t u = (i * 65535u + 114u) / 228u;
        uint16_t rgb[3];
        if (!vcl_lut3d_sample_q16(st, (uint16_t)u, (uint16_t)u,
                                  (uint16_t)u, rgb))
            return 0;
        uint32_t avg = ((uint32_t)rgb[0] + (uint32_t)rgb[1] +
                        (uint32_t)rgb[2] + 1u) / 3u;
        uint64_t q = ((uint64_t)avg * 32767u + 32767u) / 65535u;
        if (q > 32767u)
            q = 32767u;
        uint32_t ident = (i * 32767u + 114u) / 228u;
        uint32_t mixed = (uint32_t)(((uint64_t)q * w +
                                     (uint64_t)ident * inv + 16384u) >> 15);
        out[i] = (uint16_t)(mixed > 32767u ? 32767u : mixed);
    }
    return 1;
}
