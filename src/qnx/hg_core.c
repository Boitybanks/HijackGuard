/*
 * hg_core.c - the HijackGuard brain on QNX.
 *
 * I run the guard every 50 ms on a QNX timer that wakes me with a pulse.
 * Everything else reaches me as a message on my channel:
 *   - command lines from the console (hg_sim) or the dashboard (hg_gateway)
 *   - panic pulses from hg_panic (one-way, so the panic path never waits)
 *   - "give me the next JSON lines" from hg_gateway. I hold that request
 *     and reply only when I have lines (a deferred reply). MsgReply never
 *     blocks, so a slow dashboard can never delay a safety decision.
 *
 *   hg_core [-d scenario_dir] [-v] [-p scenario]
 */
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include "hg_ipc.h"
#include "runtime.h"

#define RING_BYTES (4u * HG_LINES_MAX)
#define TICK_NS    (50L * 1000L * 1000L)

typedef struct {
    char     buf[RING_BYTES];
    size_t   used;
    uint32_t dropped;
    int      waiter;      /* rcvid of a gateway waiting for lines, or 0 */
    bool     verbose;
} lines_t;

typedef union {
    uint16_t         type;
    struct _pulse    pulse;
    hg_msg_cmd_t     cmd;
    hg_msg_wait_t    wait;
    hg_msg_latency_t lat;
} core_msg_t;

static hg_runtime_t     g_rt;
static lines_t          g_lines;
static hg_reply_lines_t g_reply;

/* ---- JSON lines out ----------------------------------------------------- */

static void on_line(void *ctx, const char *line, size_t len)
{
    lines_t *l = ctx;
    if (l->verbose) {
        printf("%.*s\n", (int)len, line);
    }
    if (l->used + len + 1u > sizeof(l->buf)) {
        l->dropped++;          /* the dashboard is behind: drop, never wait */
        return;
    }
    memcpy(l->buf + l->used, line, len);
    l->buf[l->used + len] = '\n';
    l->used += len + 1u;
}

/* Hand the waiting gateway as many whole lines as fit in one reply. */
static void flush_lines(lines_t *l)
{
    if (l->waiter == 0 || l->used == 0) {
        return;
    }
    size_t n = l->used < HG_LINES_MAX ? l->used : HG_LINES_MAX;
    while (n > 0 && l->buf[n - 1u] != '\n') {
        n--;                   /* never split a line */
    }
    memcpy(g_reply.data, l->buf, n);
    g_reply.len = (uint32_t)n;
    g_reply.dropped = l->dropped;
    l->dropped = 0;
    memmove(l->buf, l->buf + n, l->used - n);
    l->used -= n;
    (void)MsgReply(l->waiter, EOK, &g_reply,
                   offsetof(hg_reply_lines_t, data) + n);
    l->waiter = 0;
}

/* ---- the tick and how steady it is -------------------------------------- */

typedef struct {
    uint64_t last;
    uint64_t worst;   /* largest gap away from 50 ms, in cycles */
    uint32_t ticks;
} jitter_t;

static jitter_t g_jit;

static void on_tick(void)
{
    uint64_t now = ClockCycles();
    if (g_jit.last != 0) {
        uint64_t gap = now - g_jit.last;
        uint64_t want = hg_cycles_per_ms() * 50u;
        uint64_t off = gap > want ? gap - want : want - gap;
        if (off > g_jit.worst) {
            g_jit.worst = off;
        }
    }
    g_jit.last = now;

    hg_rt_tick(&g_rt);

    if (++g_jit.ticks % 100u == 0u) {  /* every 5 s */
        hg_rt_latency(&g_rt, "tick_jitter_worst",
                      hg_cycles_to_us(g_jit.worst));
        g_jit.worst = 0;
    }
    flush_lines(&g_lines);
}

static int start_timer(int chid)
{
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) {
        return -1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, HG_PRIO_CORE, HG_PULSE_TICK, 0);
    timer_t id;
    if (timer_create(CLOCK_MONOTONIC, &ev, &id) == -1) {
        return -1;
    }
    struct itimerspec its = {
        .it_value = {0, TICK_NS},
        .it_interval = {0, TICK_NS},
    };
    return timer_settime(id, 0, &its, NULL);
}

/* ---- messages ----------------------------------------------------------- */

static void on_pulse(const struct _pulse *p)
{
    switch (p->code) {
    case HG_PULSE_TICK:
        on_tick();
        break;
    case HG_PULSE_PANIC_DOWN:
        hg_rt_panic(&g_rt, true);
        break;
    case HG_PULSE_PANIC_UP:
        hg_rt_panic(&g_rt, false);
        break;
    case _PULSE_CODE_DISCONNECT:
        ConnectDetach(p->scoid);   /* a client went away */
        break;
    case _PULSE_CODE_UNBLOCK:
        /* A waiting gateway was killed or timed out: let it go. */
        if (g_lines.waiter != 0 && p->value.sival_int == g_lines.waiter) {
            MsgError(g_lines.waiter, EINTR);
            g_lines.waiter = 0;
        }
        break;
    default:
        break;
    }
}

static void on_cmd(int rcvid, hg_msg_cmd_t *m)
{
    hg_reply_cmd_t r;
    memset(&r, 0, sizeof(r));
    m->text[sizeof(m->text) - 1u] = '\0';
    r.status = hg_rt_command(&g_rt, m->text, r.why, sizeof(r.why));
    MsgReply(rcvid, EOK, &r, sizeof(r));
    flush_lines(&g_lines);
}

static void on_wait(int rcvid)
{
    if (g_lines.waiter != 0) {
        MsgError(g_lines.waiter, EBUSY);  /* only one dashboard at a time */
    }
    g_lines.waiter = rcvid;
    flush_lines(&g_lines);
}

static void on_message(int rcvid, core_msg_t *m)
{
    switch (m->type) {
    case _IO_CONNECT:                     /* name_open() from a client */
        MsgReply(rcvid, EOK, NULL, 0);
        break;
    case HG_MSG_CMD:
        on_cmd(rcvid, &m->cmd);
        break;
    case HG_MSG_WAIT_LINES:
        on_wait(rcvid);
        break;
    case HG_MSG_HELLO:
        hg_rt_hello(&g_rt);
        MsgReply(rcvid, EOK, NULL, 0);
        flush_lines(&g_lines);
        break;
    case HG_MSG_LATENCY:
        m->lat.what[sizeof(m->lat.what) - 1u] = '\0';
        hg_rt_latency(&g_rt, m->lat.what, m->lat.micros);
        MsgReply(rcvid, EOK, NULL, 0);
        flush_lines(&g_lines);
        break;
    default:
        MsgError(rcvid, ENOSYS);
        break;
    }
}

/* ---- main --------------------------------------------------------------- */

static void usage(void)
{
    fprintf(stderr, "usage: hg_core [-d scenario_dir] [-p scenario] [-v]\n");
}

int main(int argc, char **argv)
{
    const char *dir = "scenarios";
    const char *play = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "d:p:v")) != -1) {
        switch (opt) {
        case 'd': dir = optarg; break;
        case 'p': play = optarg; break;
        case 'v': g_lines.verbose = true; break;
        default: usage(); return 2;
        }
    }

    if (hg_set_prio(HG_PRIO_CORE) != 0) {
        perror("hg_core: priority (run as root?)");
    }
    name_attach_t *att = name_attach(NULL, HG_NAME_CORE, 0);
    if (att == NULL) {
        perror("hg_core: name_attach");
        return 1;
    }
    hg_rt_init(&g_rt, "qnx", "QNX OS 8.0 (SDP 8.0)", dir, on_line, &g_lines);
    hg_rt_hello(&g_rt);
    if (play != NULL) {
        char err[160];
        char line[200];
        snprintf(line, sizeof(line), "scenario %s", play);
        if (hg_rt_command(&g_rt, line, err, sizeof(err)) != 0) {
            fprintf(stderr, "hg_core: %s\n", err);
        }
    }
    if (start_timer(att->chid) != 0) {
        perror("hg_core: timer");
        return 1;
    }
    fprintf(stderr, "hg_core: running, 50 ms tick, priority %d\n",
            HG_PRIO_CORE);

    core_msg_t msg;
    for (;;) {
        int rcvid = MsgReceive(att->chid, &msg, sizeof(msg), NULL);
        if (rcvid == -1) {
            if (errno != EINTR) {
                perror("hg_core: MsgReceive");
            }
            continue;
        }
        if (rcvid == 0) {
            on_pulse(&msg.pulse);
        } else {
            on_message(rcvid, &msg);
        }
    }
}
