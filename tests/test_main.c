/*
 * test_main.c - I run every unit-test suite and fail the build on any
 * broken check.
 */
#include "test.h"

int hg_test_checks = 0;
int hg_test_failures = 0;

int main(void)
{
    printf("domain\n");
    suite_domain();
    printf("guard\n");
    suite_guard();
    printf("invariants (the monitor must catch broken outputs)\n");
    suite_invariants();
    printf("commands\n");
    suite_cmd();
    printf("simulation\n");
    suite_sim();
    printf("\n%d checks, %d failed\n", hg_test_checks, hg_test_failures);
    return hg_test_failures == 0 ? 0 : 1;
}
