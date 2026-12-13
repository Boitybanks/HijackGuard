/*
 * hg_ipc.h - how the HijackGuard processes talk on QNX.
 *
 * Every process finds the others by name (name_attach / name_open) and
 * talks by QNX message passing: MsgSend blocks the sender until the
 * receiver replies, so a message is never lost or half-delivered, and
 * the kernel hands the receiver the sender's priority while it works.
 *
 *   hg_sim / hg_gateway --cmd text-->  hg_core   (runs the guard)
 *   hg_bench / hg_sim  --press------>  hg_panic  --alert--> hg_alert
 *                                           \--pulse-----> hg_core
 *   hg_gateway --wait for lines----->  hg_core   (deferred reply)
 *
 * Pulses are one-way and never block, so hg_panic can tell the core
 * about a press without ever waiting for it.
 */
#ifndef HG_IPC_H
#define HG_IPC_H

#include <stddef.h>
#include <stdint.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>

#define HG_NAME_CORE  "hijackguard/core"
#define HG_NAME_PANIC "hijackguard/panic"
#define HG_NAME_ALERT "hijackguard/alert"

/* Priorities (QNX: 1 lowest .. 255, normal apps run at 10). */
#define HG_PRIO_PANIC  60   /* the panic path beats everything we own   */
#define HG_PRIO_ALERT  55   /* sends the panic alert out                */
#define HG_PRIO_CORE   40   /* the 50 ms guard tick                     */
#define HG_PRIO_NORMAL 10   /* gateway, simulator, infotainment load    */

/* Message types start above the I/O range the OS reserves. */
enum {
    HG_MSG_CMD = _IO_MAX + 1, /* a command line for the core            */
    HG_MSG_WAIT_LINES,        /* gateway: give me the next JSON lines    */
    HG_MSG_PRESS,             /* the panic button changed                */
    HG_MSG_ALERT,             /* hg_panic -> hg_alert: send this now     */
    HG_MSG_LATENCY,           /* hg_bench -> core: show a measurement    */
    HG_MSG_HELLO              /* gateway: a dashboard joined, resend all */
};

/* Pulse codes the core receives. */
enum {
    HG_PULSE_TICK = _PULSE_CODE_MINAVAIL,
    HG_PULSE_PANIC_DOWN,
    HG_PULSE_PANIC_UP
};

#define HG_CMD_TEXT 200

typedef struct {
    uint16_t type;          /* HG_MSG_CMD                                  */
    uint16_t len;
    char     text[HG_CMD_TEXT];
} hg_msg_cmd_t;

typedef struct {
    int32_t status;         /* 0 ok, -1 rejected                           */
    char    why[120];
} hg_reply_cmd_t;

typedef struct {
    uint16_t type;          /* HG_MSG_WAIT_LINES                           */
    uint16_t pad;
    uint32_t max_bytes;
} hg_msg_wait_t;

#define HG_LINES_MAX 8192

typedef struct {
    uint32_t len;           /* bytes of '\n'-separated JSON lines          */
    uint32_t dropped;       /* lines lost because the gateway was slow     */
    char     data[HG_LINES_MAX];
} hg_reply_lines_t;

typedef struct {
    uint16_t type;          /* HG_MSG_PRESS                                */
    uint8_t  down;          /* 1 pressed, 0 released                       */
    uint8_t  test;          /* 1 = benchmark press: don't alarm the car    */
    uint32_t seq;
    uint64_t t_press;       /* ClockCycles() when the button changed       */
} hg_msg_press_t;

typedef struct {
    uint16_t type;          /* HG_MSG_ALERT                                */
    uint16_t pad;
    uint32_t seq;
    uint64_t t_press;
} hg_msg_alert_t;

typedef struct {
    int32_t  status;
    uint32_t seq;
    uint64_t t_sent;        /* ClockCycles() when the alert went out       */
} hg_reply_alert_t;

typedef struct {
    uint16_t type;          /* HG_MSG_LATENCY                              */
    uint16_t pad;
    double   micros;
    char     what[32];
} hg_msg_latency_t;

/* Run the calling thread at a fixed priority with FIFO scheduling.
 * Returns 0, or -1 (and leaves the priority unchanged). */
int hg_set_prio(int prio);

/* Connect to a named HijackGuard process, waiting up to wait_ms for it
 * to start. Returns a connection id, or -1. */
int hg_connect(const char *name, unsigned wait_ms);

/* Send one command line where it belongs: "panic down|up" goes to
 * hg_panic (the fast path, at HG_PRIO_PANIC), everything else to the
 * core. Returns 0, or -1 with a reason in why. */
int hg_route_line(const char *line, char *why, size_t why_len);

/* How many ClockCycles() ticks make one millisecond on this machine. */
uint64_t hg_cycles_per_ms(void);

/* Cycles to microseconds, using this machine's clock rate. */
double hg_cycles_to_us(uint64_t cycles);

#endif /* HG_IPC_H */
