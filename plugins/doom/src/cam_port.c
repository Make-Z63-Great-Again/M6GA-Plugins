/* The small C library behind include/cam_port.h. SPDX-License-Identifier: GPL-2.0-or-later */
#include "cam_port.h"
#include "plat.h"

size_t d_strlen(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
char *d_strcpy(char *d, const char *s) { char *o = d; while ((*o++ = *s++)) {} return d; }
char *d_strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; ++i) d[i] = s[i];
    for (; i < n; ++i) d[i] = 0;
    return d;
}
char *d_strcat(char *d, const char *s) { d_strcpy(d + d_strlen(d), s); return d; }
int d_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
int d_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int d_isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
int d_abs(int v) { return v < 0 ? (int)(0u - (unsigned)v) : v; }
int d_strncmp(const char *a, const char *b, size_t n)
{
    for (; n; --n, ++a, ++b) if (*a != *b || !*a) return (int)(uint8_t)*a - (int)(uint8_t)*b;
    return 0;
}
int d_strcmp(const char *a, const char *b) { return d_strncmp(a, b, (size_t)-1); }
int d_strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n; --n, ++a, ++b) {
        int x = d_toupper((uint8_t)*a), y = d_toupper((uint8_t)*b);
        if (x != y || !x) return x - y;
    }
    return 0;
}
int d_strcasecmp(const char *a, const char *b) { return d_strncasecmp(a, b, (size_t)-1); }
int d_atoi(const char *s)
{
    int neg = 0; unsigned v = 0;
    while (d_isspace((uint8_t)*s)) ++s;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    while (*s >= '0' && *s <= '9') v = v * 10u + (unsigned)(*s++ - '0');
    return (int)(neg ? 0u - v : v);
}

/* %d %i %u %x %X %p %s %c %% with width, 0 and precision */
int d_vsnprintf(char *out, size_t cap, const char *f, va_list ap)
{
    size_t n = 0;
#define PUT(c) do { char c_ = (char)(c); if (n + 1 < cap) out[n] = c_; ++n; } while (0)
    for (; *f; ++f) {
        if (*f != '%') { PUT(*f); continue; }
        ++f;
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0;
        for (;; ++f) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else break; }
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.') { prec = 0; ++f; while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0'); }
        while (*f == 'l') { ++lng; ++f; }
        char t[32]; const char *s = t; int len = 0, sign = 0;
        if (*f == 's') { s = va_arg(ap, const char *); if (!s) s = "(null)"; while (s[len] && (prec < 0 || len < prec)) ++len; }
        else if (*f == 'c') { t[0] = (char)va_arg(ap, int); len = 1; }
        else if (*f == '%') { t[0] = '%'; len = 1; }
        else if (*f == 'd' || *f == 'i' || *f == 'u' || *f == 'x' || *f == 'X' || *f == 'p') {
            unsigned long long v; unsigned base = *f == 'x' || *f == 'X' || *f == 'p' ? 16u : 10u;
            if (*f == 'p') v = (uintptr_t)va_arg(ap, void *);
            else if (*f == 'd' || *f == 'i') { long long i = lng ? va_arg(ap, long) : va_arg(ap, int); sign = i < 0; v = sign ? 0ull - (unsigned long long)i : (unsigned long long)i; }
            else v = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            char *e = t + sizeof t, *q = e;
            do { *--q = "0123456789abcdef"[v % base]; v /= base; } while (v);
            while ((int)(e - q) < prec && q > t + 1) *--q = '0';
            if (zero && prec < 0 && !left) while ((int)(e - q) + sign < width && q > t + 1) *--q = '0';
            if (sign) *--q = '-';
            s = q; len = (int)(e - q);
        } else { if (!*f) break; t[0] = *f; len = 1; }
        for (int i = len; !left && i < width; ++i) PUT(' ');
        for (int i = 0; i < len; ++i) PUT(s[i]);
        for (int i = len; left && i < width; ++i) PUT(' ');
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return (int)n;
#undef PUT
}
int d_sprintf(char *out, const char *f, ...)
{
    va_list ap; va_start(ap, f);
    int n = d_vsnprintf(out, 4096, f, ap);
    va_end(ap);
    return n;
}
int d_printf(const char *f, ...)
{
    char t[200];
    va_list ap; va_start(ap, f);
    int n = d_vsnprintf(t, sizeof t, f, ap);
    va_end(ap);
    plat_log(t);
    return n;
}
void *d_malloc(size_t n) { return plat_alloc((uint32_t)n); }
void d_free(void *p) { plat_free(p); }
/* realloc is used once, for the lump directory of the first and only WAD */
void *d_realloc(void *p, size_t n) { d_free(p); return d_malloc(n); }

int cam_path(char *out, int cap, const char *name);
int d_open(const char *name, int mode, ...)
{
    char full[160];
    return cam_path(full, sizeof full, name) ? plat_open(full, mode) : -1;
}
int d_read(int h, void *b, int n) { return plat_read(h, b, n); }
int d_write(int h, const void *b, int n) { return plat_write(h, b, n); }
int d_close(int h) { return plat_close(h); }
int d_lseek(int h, int o, int w) { (void)w; return plat_seek(h, o); }
int cam_filesize(int h) { return plat_size(h); }
