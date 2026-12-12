/*
 * test.h - a tiny test framework: no dependencies, works on QNX too.
 */
#ifndef HG_TEST_H
#define HG_TEST_H

#include <math.h>
#include <stdio.h>

extern int hg_test_checks;
extern int hg_test_failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        hg_test_checks++;                                                  \
        if (!(cond)) {                                                     \
            hg_test_failures++;                                            \
            fprintf(stderr, "  %s:%d: CHECK failed: %s\n", __FILE__,       \
                    __LINE__, #cond);                                      \
        }                                                                  \
    } while (0)

#define CHECK_EQ(a, b)                                                     \
    do {                                                                   \
        long long va_ = (long long)(a), vb_ = (long long)(b);              \
        hg_test_checks++;                                                  \
        if (va_ != vb_) {                                                  \
            hg_test_failures++;                                            \
            fprintf(stderr, "  %s:%d: %s == %s failed (%lld vs %lld)\n",   \
                    __FILE__, __LINE__, #a, #b, va_, vb_);                 \
        }                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                              \
    do {                                                                   \
        double va_ = (double)(a), vb_ = (double)(b);                       \
        hg_test_checks++;                                                  \
        if (fabs(va_ - vb_) > (double)(tol)) {                             \
            hg_test_failures++;                                            \
            fprintf(stderr, "  %s:%d: %s ~= %s failed (%g vs %g)\n",       \
                    __FILE__, __LINE__, #a, #b, va_, vb_);                 \
        }                                                                  \
    } while (0)

#define RUN(fn)                                                            \
    do {                                                                   \
        int before_ = hg_test_failures;                                    \
        fn();                                                              \
        printf("  %-4s %s\n", hg_test_failures == before_ ? "ok" : "FAIL", \
               #fn);                                                       \
    } while (0)

void suite_domain(void);
void suite_guard(void);
void suite_cmd(void);
void suite_invariants(void);
void suite_sim(void);

#endif /* HG_TEST_H */
