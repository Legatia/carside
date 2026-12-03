#define _POSIX_C_SOURCE 200809L
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

void cs_diag_set(cs_diag *d, const char *path, int line, const char *fmt, ...) {
    if (!d) return;
    snprintf(d->path, sizeof d->path, "%s", path ? path : "");
    d->line = line;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d->what, sizeof d->what, fmt, ap);
    va_end(ap);
}

void *cs_grow(void *items_ptr, size_t *n, size_t *cap, size_t size) {
    void **items = (void **)items_ptr;
    if (*n == *cap) {
        size_t nc = *cap ? *cap * 2 : 8;
        void *p = realloc(*items, nc * size);
        if (!p) return NULL;
        *items = p;
        *cap = nc;
    }
    char *slot = (char *)*items + *n * size;
    memset(slot, 0, size);
    *n += 1;
    return slot;
}

char *cs_strndup(const char *s, size_t n) {
    char *p = malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

char *cs_strdup(const char *s) { return cs_strndup(s, strlen(s)); }

char *cs_read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 1 << 16, n = 0;
    char *buf = malloc(cap + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    for (;;) {
        if (n == cap) {
            cap *= 2;
            char *p = realloc(buf, cap + 1);
            if (!p) {
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = p;
        }
        size_t got = fread(buf + n, 1, cap - n, f);
        n += got;
        if (got == 0) break;
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    if (len) *len = n;
    return buf;
}

bool cs_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

const char *cs_trim(const char *s, size_t *n) {
    size_t a = 0, b = *n;
    while (a < b && cs_space(s[a])) a++;
    while (b > a && cs_space(s[b - 1])) b--;
    *n = b - a;
    return s + a;
}

bool cs_starts(const char *s, size_t n, const char *prefix) {
    size_t p = strlen(prefix);
    return n >= p && memcmp(s, prefix, p) == 0;
}

bool cs_eq(const char *s, size_t n, const char *z) {
    return strlen(z) == n && memcmp(s, z, n) == 0;
}

bool cs_ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return *a == *b;
}

bool cs_icontains(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    if (n == 0) return true;
    for (const char *h = hay; *h; h++) {
        size_t i = 0;
        while (i < n && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return true;
    }
    return false;
}

bool cs_next_line(const char *text, size_t len, size_t *at, const char **line, size_t *line_len) {
    if (*at >= len) return false;
    size_t b = *at, e = b;
    while (e < len && text[e] != '\n') e++;
    *line = text + b;
    *line_len = e - b;
    *at = e < len ? e + 1 : e;
    return true;
}

bool cs_parse_double(const char *s, size_t n, double *out) {
    char tmp[64];
    if (n == 0 || n >= sizeof tmp) return false;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    char *end;
    errno = 0;
    double v = strtod(tmp, &end);
    if (end != tmp + n || errno == ERANGE || !isfinite(v)) return false;
    *out = v;
    return true;
}

bool cs_parse_i64(const char *s, size_t n, int base, int64_t *out) {
    char tmp[32];
    if (n == 0 || n >= sizeof tmp) return false;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    char *end;
    errno = 0;
    long long v = strtoll(tmp, &end, base);
    if (end != tmp + n || errno == ERANGE) return false;
    *out = v;
    return true;
}

bool cs_parse_u64(const char *s, size_t n, int base, uint64_t *out) {
    char tmp[32];
    if (n == 0 || n >= sizeof tmp || s[0] == '-' || s[0] == '+') return false;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    char *end;
    errno = 0;
    unsigned long long v = strtoull(tmp, &end, base);
    if (end != tmp + n || errno == ERANGE) return false;
    *out = v;
    return true;
}

void cs_buf_add(cs_buf *b, const char *s, size_t n) {
    if (b->failed) return;
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 256;
        while (nc < b->n + n + 1) nc *= 2;
        char *p = realloc(b->s, nc);
        if (!p) {
            b->failed = true;
            return;
        }
        b->s = p;
        b->cap = nc;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void cs_buf_puts(cs_buf *b, const char *s) { cs_buf_add(b, s, strlen(s)); }

void cs_buf_printf(cs_buf *b, const char *fmt, ...) {
    char small[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n < sizeof small) {
        cs_buf_add(b, small, (size_t)n);
        return;
    }
    char *big = malloc((size_t)n + 1);
    if (!big) {
        b->failed = true;
        return;
    }
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    cs_buf_add(b, big, (size_t)n);
    free(big);
}

void cs_buf_free(cs_buf *b) {
    free(b->s);
    b->s = NULL;
    b->n = b->cap = 0;
    b->failed = false;
}

const char *cs_buf_str(cs_buf *b) { return b->s ? b->s : ""; }

void cs_buf_number(cs_buf *b, double v) {
    if (!isfinite(v)) {
        cs_buf_puts(b, "null");
        return;
    }
    if (v == floor(v) && fabs(v) < 1e15) {
        cs_buf_printf(b, "%.0f", v);
        return;
    }
    char tmp[64];
    snprintf(tmp, sizeof tmp, "%.6f", v);
    size_t n = strlen(tmp);
    while (n > 0 && tmp[n - 1] == '0') n--;
    if (n > 0 && tmp[n - 1] == '.') n--;
    /* "-0" after cutting a tiny negative number */
    if (n == 2 && tmp[0] == '-' && tmp[1] == '0') {
        cs_buf_puts(b, "0");
        return;
    }
    cs_buf_add(b, tmp, n);
}

double cs_now(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

double cs_wall(void) {
#ifdef _WIN32
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    return (double)(t - 116444736000000000ULL) / 1e7;
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

void cs_sleep(double s) {
    if (s <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)(s * 1000.0 + 0.5));
#else
    struct timespec ts;
    ts.tv_sec = (time_t)s;
    ts.tv_nsec = (long)((s - (double)ts.tv_sec) * 1e9);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
#endif
}

void cs_iso_time(double wall, char *out, size_t cap) {
    time_t t = (time_t)wall;
    struct tm tm;
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &tm);
}
