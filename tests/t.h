/* A test runner of carside's own: each test is a function; a failed check
 * says where and ends that test. */
#ifndef CS_T_H
#define CS_T_H

#include <math.h>
#include <stdio.h>
#include <string.h>

extern int t_failed_checks;
extern const char *t_dir; /* tests/, for fixtures */

#define T_FAIL(...)                                                   \
    do {                                                              \
        fprintf(stderr, "  %s:%d: ", __FILE__, __LINE__);             \
        fprintf(stderr, __VA_ARGS__);                                 \
        fprintf(stderr, "\n");                                        \
        t_failed_checks++;                                            \
        return;                                                       \
    } while (0)

#define T_CHECK(c) \
    do { if (!(c)) T_FAIL("%s", #c); } while (0)

#define T_INT(a, b)                                                                     \
    do {                                                                                \
        long long t_a_ = (long long)(a), t_b_ = (long long)(b);                         \
        if (t_a_ != t_b_) T_FAIL("%s == %s: %lld, wanted %lld", #a, #b, t_a_, t_b_);    \
    } while (0)

#define T_NEAR(a, b, eps)                                                               \
    do {                                                                                \
        double t_a_ = (double)(a), t_b_ = (double)(b);                                  \
        if (!(fabs(t_a_ - t_b_) <= (eps))) T_FAIL("%s: %g, wanted %g", #a, t_a_, t_b_); \
    } while (0)

#define T_STR(a, b)                                                                      \
    do {                                                                                 \
        const char *t_a_ = (a), *t_b_ = (b);                                             \
        if (!t_a_ || strcmp(t_a_, t_b_) != 0)                                            \
            T_FAIL("%s: \"%s\", wanted \"%s\"", #a, t_a_ ? t_a_ : "(null)", t_b_);       \
    } while (0)

#define T_HAS(hay, needle)                                                               \
    do {                                                                                 \
        const char *t_h_ = (hay), *t_n_ = (needle);                                      \
        if (!t_h_ || !strstr(t_h_, t_n_))                                                \
            T_FAIL("%s does not hold \"%s\":\n%s", #hay, t_n_, t_h_ ? t_h_ : "(null)");  \
    } while (0)

#endif
