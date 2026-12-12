/*
 * test_main.c - I run every unit-test suite and fail the build on any
 * broken check. The guard itself is tested end to end by the scenario
 * replays (make replay), with the safety monitor checking every tick.
 */
#include "test.h"

int hg_test_checks = 0;
int hg_test_failures = 0;

int main(void)
{
    printf("domain\n");
    suite_domain();
    printf("\n%d checks, %d failed\n", hg_test_checks, hg_test_failures);
    return hg_test_failures == 0 ? 0 : 1;
}
