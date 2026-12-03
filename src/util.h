/* Small things every module uses: growing arrays, text helpers, reading a
 * whole file, and where a file went wrong. Plain C11. */
#ifndef CS_UTIL_H
#define CS_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What went wrong, for the person who wrote the file. */
typedef struct {
    char path[256];
    int line;
    char what[200];
} cs_diag;

void cs_diag_set(cs_diag *d, const char *path, int line, const char *fmt, ...);

/* Makes room for one more element in a growing array (*items, *n, *cap)
 * of `size`-byte elements and returns it zeroed, or NULL when out of
 * memory. *n is counted up. */
void *cs_grow(void *items_ptr, size_t *n, size_t *cap, size_t size);

/* A copy of `n` bytes of `s`, ended with 0; NULL when out of memory. */
char *cs_strndup(const char *s, size_t n);
char *cs_strdup(const char *s);

/* The file's bytes, ended with 0 (not counted in *len); NULL if it can't
 * be read. The caller frees. */
char *cs_read_file(const char *path, size_t *len);

/* Text */
bool cs_space(char c);
/* s[0..*n] without the spaces, tabs and CR at both ends. */
const char *cs_trim(const char *s, size_t *n);
bool cs_starts(const char *s, size_t n, const char *prefix);
bool cs_eq(const char *s, size_t n, const char *z);
bool cs_ieq(const char *a, const char *b);
/* Case-insensitive: does `hay` hold `needle`? */
bool cs_icontains(const char *hay, const char *needle);
/* The next line of text[*at..len] (without its \n), or false at the end. */
bool cs_next_line(const char *text, size_t len, size_t *at, const char **line, size_t *line_len);

/* Numbers from text: the whole of s[0..n] must be the number. */
bool cs_parse_double(const char *s, size_t n, double *out);
bool cs_parse_i64(const char *s, size_t n, int base, int64_t *out);
bool cs_parse_u64(const char *s, size_t n, int base, uint64_t *out);

/* A growing text buffer. */
typedef struct {
    char *s;
    size_t n, cap;
    bool failed; /* out of memory at some point: the text is cut */
} cs_buf;

void cs_buf_add(cs_buf *b, const char *s, size_t n);
void cs_buf_puts(cs_buf *b, const char *s);
void cs_buf_printf(cs_buf *b, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
void cs_buf_free(cs_buf *b);
/* The text so far, always ended with 0 ("" when empty). */
const char *cs_buf_str(cs_buf *b);

/* A number as JSON writes it: no exponent for ordinary values, at most 6
 * places after the point, no trailing zeros. */
void cs_buf_number(cs_buf *b, double v);

/* Seconds on a clock that only goes forward. */
double cs_now(void);
/* Seconds since 1970 (for the logbook). */
double cs_wall(void);
/* Sleeps about `s` seconds. */
void cs_sleep(double s);
/* ISO 8601 UTC, "2026-12-03T07:15:00Z", into out (at least 21 bytes). */
void cs_iso_time(double wall, char *out, size_t cap);

#endif
