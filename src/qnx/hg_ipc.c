/*
 * hg_ipc.c - small helpers every HijackGuard QNX process shares.
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sched.h>
#include <stdbool.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>

#include "hg_ipc.h"

int hg_set_prio(int prio)
{
    struct sched_param sp;
    sp.sched_priority = prio;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0 ? 0
                                                                      : -1;
}

int hg_connect(const char *name, unsigned wait_ms)
{
    const struct timespec step = {0, 50L * 1000L * 1000L};
    for (unsigned waited = 0;; waited += 50u) {
        int coid = name_open(name, 0);
        if (coid != -1) {
            return coid;
        }
        if (waited >= wait_ms) {
            return -1;
        }
        nanosleep(&step, NULL);
    }
}

double hg_cycles_to_us(uint64_t cycles)
{
    uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    return cps ? (double)cycles * 1e6 / (double)cps : 0.0;
}

uint64_t hg_cycles_per_ms(void)
{
    return SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1000u;
}

/* ---- routing command lines ---------------------------------------------- */

static int g_route_core = -1;
static int g_route_panic = -1;

static int send_cmd(const char *line, char *why, size_t why_len)
{
    if (g_route_core == -1) {
        g_route_core = hg_connect(HG_NAME_CORE, 0);
    }
    if (g_route_core == -1) {
        snprintf(why, why_len, "hg_core is not running");
        return -1;
    }
    hg_msg_cmd_t m;
    hg_reply_cmd_t r;
    memset(&m, 0, sizeof(m));
    memset(&r, 0, sizeof(r));
    m.type = HG_MSG_CMD;
    size_t n = strnlen(line, sizeof(m.text) - 1u);
    memcpy(m.text, line, n);
    m.len = (uint16_t)n;
    if (MsgSend(g_route_core, &m, sizeof(m), &r, sizeof(r)) == -1) {
        ConnectDetach(g_route_core);
        g_route_core = -1;
        snprintf(why, why_len, "hg_core went away");
        return -1;
    }
    if (r.status != 0) {
        r.why[sizeof(r.why) - 1u] = '\0';
        snprintf(why, why_len, "%s", r.why);
        return -1;
    }
    return 0;
}

static int send_press(int down, char *why, size_t why_len)
{
    if (g_route_panic == -1) {
        g_route_panic = hg_connect(HG_NAME_PANIC, 0);
    }
    if (g_route_panic == -1) {
        snprintf(why, why_len, "hg_panic is not running");
        return -1;
    }
    static uint32_t seq;
    hg_msg_press_t p = {.type = HG_MSG_PRESS, .down = (uint8_t)down,
                        .test = 0, .seq = ++seq};
    hg_reply_alert_t r;
    memset(&r, 0, sizeof(r));

    /* A real button is an interrupt: deliver it at panic priority. */
    struct sched_param old;
    int policy;
    bool raised = pthread_getschedparam(pthread_self(), &policy, &old) == 0 &&
                  hg_set_prio(HG_PRIO_PANIC) == 0;
    p.t_press = ClockCycles();
    int rc = MsgSend(g_route_panic, &p, sizeof(p), &r, sizeof(r));
    if (raised) {
        pthread_setschedparam(pthread_self(), policy, &old);
    }
    if (rc == -1) {
        ConnectDetach(g_route_panic);
        g_route_panic = -1;
        snprintf(why, why_len, "hg_panic went away");
        return -1;
    }
    if (down && r.status != 0) {
        snprintf(why, why_len, "alert not sent (is hg_alert running?)");
        return -1;
    }
    return 0;
}

static pthread_mutex_t g_route_lock = PTHREAD_MUTEX_INITIALIZER;

int hg_route_line(const char *line, char *why, size_t why_len)
{
    /* Several gateway listeners may send at once; the lazy connections
     * above are shared, so one line at a time. */
    pthread_mutex_lock(&g_route_lock);
    int rc;
    if (strcmp(line, "panic down") == 0) {
        rc = send_press(1, why, why_len);
    } else if (strcmp(line, "panic up") == 0) {
        rc = send_press(0, why, why_len);
    } else {
        rc = send_cmd(line, why, why_len);
    }
    pthread_mutex_unlock(&g_route_lock);
    return rc;
}
