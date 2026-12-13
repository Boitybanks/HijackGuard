/*
 * hg_bench.c - proves the panic button stays fast when the car is busy.
 *
 * I press the panic button N times with the system idle, then N times
 * while busy threads hammer every CPU (standing in for navigation, media
 * and camera work), and measure press -> alert handed to the modem.
 * Presses are marked as tests, so the car itself is never alarmed.
 *
 *   hg_bench [-n presses] [-l load_threads]
 *
 * Needs hg_panic and hg_alert running. Run as root so priorities apply.
 */
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>
#include <unistd.h>

#include "hg_ipc.h"

#define MAX_PRESSES 2000
#define MAX_LOAD    64
#define LOAD_BYTES  (512u * 1024u)
#define TARGET_US   10000.0

typedef struct {
    double min, avg, p99, max;
    int    failed;
} stats_t;

static atomic_bool g_stop;

/* A busy app: copies memory around and does sums, never sleeps. */
static void *load_thread(void *arg)
{
    (void)arg;
    unsigned char *a = calloc(1, LOAD_BYTES);
    unsigned char *b = calloc(1, LOAD_BYTES);
    volatile double x = 1.0;
    while (a != NULL && b != NULL && !atomic_load(&g_stop)) {
        memcpy(b, a, LOAD_BYTES);
        memcpy(a, b, LOAD_BYTES);
        for (int i = 0; i < 20000; i++) {
            x = x * 1.0000001 + 0.5;
        }
    }
    free(a);
    free(b);
    return NULL;
}

static int start_load(pthread_t *ids, int n)
{
    pthread_attr_t attr;
    struct sched_param sp = {.sched_priority = HG_PRIO_NORMAL};
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_RR);
    pthread_attr_setschedparam(&attr, &sp);
    int started = 0;
    for (int i = 0; i < n; i++) {
        if (pthread_create(&ids[i], &attr, load_thread, NULL) == 0) {
            started++;
        }
    }
    pthread_attr_destroy(&attr);
    return started;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

/* One press and release. Returns the latency in us, or -1. */
static double press_once(int coid, uint32_t seq)
{
    hg_reply_alert_t r;
    hg_msg_press_t p = {.type = HG_MSG_PRESS, .down = 1, .test = 1,
                        .seq = seq};
    p.t_press = ClockCycles();
    if (MsgSend(coid, &p, sizeof(p), &r, sizeof(r)) == -1 || r.status != 0) {
        return -1.0;
    }
    double us = hg_cycles_to_us(r.t_sent - p.t_press);
    p.down = 0;
    p.t_press = ClockCycles();
    (void)MsgSend(coid, &p, sizeof(p), &r, sizeof(r));
    return us;
}

static void run_phase(int coid, int n, double *samples, stats_t *st)
{
    const struct timespec gap = {0, 20L * 1000L * 1000L};
    int ok = 0;
    double sum = 0.0;
    memset(st, 0, sizeof(*st));
    for (int i = 0; i < n; i++) {
        double us = press_once(coid, (uint32_t)i);
        if (us < 0.0) {
            st->failed++;
        } else {
            samples[ok++] = us;
            sum += us;
        }
        nanosleep(&gap, NULL);
    }
    if (ok == 0) {
        return;
    }
    qsort(samples, (size_t)ok, sizeof(double), cmp_double);
    st->min = samples[0];
    st->max = samples[ok - 1];
    st->avg = sum / ok;
    int i99 = (ok * 99) / 100;
    st->p99 = samples[i99 < ok ? i99 : ok - 1];
}

static void print_row(const char *name, const stats_t *st)
{
    printf("  %-8s min %8.1f  avg %8.1f  p99 %8.1f  max %8.1f us%s\n", name,
           st->min, st->avg, st->p99, st->max,
           st->failed ? "  (some presses failed)" : "");
}

static void report_to_core(const char *what, double us)
{
    int coid = hg_connect(HG_NAME_CORE, 0);
    if (coid == -1) {
        return;   /* the core is optional for the benchmark */
    }
    hg_msg_latency_t m = {.type = HG_MSG_LATENCY, .micros = us};
    snprintf(m.what, sizeof(m.what), "%s", what);
    (void)MsgSend(coid, &m, sizeof(m), NULL, 0);
    ConnectDetach(coid);
}

int main(int argc, char **argv)
{
    int n = 100;
    int cpus = (int)_syspage_ptr->num_cpu;
    int loads = cpus * 2;
    int opt;
    while ((opt = getopt(argc, argv, "n:l:")) != -1) {
        switch (opt) {
        case 'n': n = atoi(optarg); break;
        case 'l': loads = atoi(optarg); break;
        default:
            fprintf(stderr, "usage: hg_bench [-n presses] [-l threads]\n");
            return 2;
        }
    }
    if (n < 1 || n > MAX_PRESSES || loads < 0 || loads > MAX_LOAD) {
        fprintf(stderr, "hg_bench: -n 1..%d, -l 0..%d\n", MAX_PRESSES,
                MAX_LOAD);
        return 2;
    }
    if (hg_set_prio(HG_PRIO_PANIC) != 0) {
        perror("hg_bench: priority (run as root?)");
    }
    int coid = hg_connect(HG_NAME_PANIC, 2000);
    if (coid == -1) {
        fprintf(stderr, "hg_bench: hg_panic is not running\n");
        return 1;
    }

    static double samples[MAX_PRESSES];
    static pthread_t ids[MAX_LOAD];
    stats_t idle, busy;

    printf("HijackGuard panic benchmark: %d presses per phase, %d CPU(s)\n",
           n, cpus);
    run_phase(coid, n, samples, &idle);

    atomic_store(&g_stop, false);
    int started = start_load(ids, loads);
    run_phase(coid, n, samples, &busy);
    atomic_store(&g_stop, true);
    for (int i = 0; i < started; i++) {
        pthread_join(ids[i], NULL);
    }

    printf("\nPanic press -> alert handed to the modem\n");
    print_row("idle", &idle);
    printf("  (with %d busy threads at priority %d)\n", started,
           HG_PRIO_NORMAL);
    print_row("loaded", &busy);
    bool pass = busy.failed == 0 && idle.failed == 0 && busy.max < TARGET_US &&
                idle.max < TARGET_US;
    printf("\nTarget: every press under %.0f us -> %s\n", TARGET_US,
           pass ? "PASS" : "FAIL");

    report_to_core("panic_alert_avg_loaded", busy.avg);
    report_to_core("panic_alert_max_loaded", busy.max);
    return pass ? 0 : 1;
}
