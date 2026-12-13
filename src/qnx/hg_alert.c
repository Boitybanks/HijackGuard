/*
 * hg_alert.c - the car's outbox for the panic alert.
 *
 * hg_panic hands me a panic alert and I put it on the wire at once. In
 * the demo "the wire" is an outbox in memory standing in for the cellular
 * modem; the time I stamp is the moment the alert was handed over. I
 * print what I sent only after replying, so logging never slows the alert.
 *
 * The ordinary alerts (hijack confirmed, evidence pack, location) come
 * from the core's alert queue, which also holds them while the signal is
 * jammed. This process is only the panic button's express lane.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "hg_ipc.h"

#define OUTBOX_CAP 64u

typedef struct {
    uint32_t seq;
    uint64_t t_press;
    uint64_t t_sent;
} outbox_entry_t;

typedef union {
    uint16_t       type;
    struct _pulse  pulse;
    hg_msg_alert_t alert;
} alert_msg_t;

static outbox_entry_t g_outbox[OUTBOX_CAP];
static uint32_t       g_sent;

static void on_alert(int rcvid, const hg_msg_alert_t *a)
{
    outbox_entry_t *e = &g_outbox[g_sent % OUTBOX_CAP];
    e->seq = a->seq;
    e->t_press = a->t_press;
    e->t_sent = ClockCycles();          /* handed to the modem */
    g_sent++;

    hg_reply_alert_t r = {.status = 0, .seq = a->seq, .t_sent = e->t_sent};
    MsgReply(rcvid, EOK, &r, sizeof(r));

    /* Only now, with the alert gone, is there time to talk about it. */
    if (g_sent <= 3u || g_sent % 50u == 0u) {
        printf("hg_alert: PANIC alert #%u sent to owner app, contacts, "
               "tracker, police (%.1f us after the press)\n",
               (unsigned)g_sent, hg_cycles_to_us(e->t_sent - e->t_press));
        fflush(stdout);
    }
}

int main(void)
{
    if (hg_set_prio(HG_PRIO_ALERT) != 0) {
        perror("hg_alert: priority (run as root?)");
    }
    name_attach_t *att = name_attach(NULL, HG_NAME_ALERT, 0);
    if (att == NULL) {
        perror("hg_alert: name_attach");
        return 1;
    }
    fprintf(stderr, "hg_alert: outbox ready, priority %d\n", HG_PRIO_ALERT);

    alert_msg_t msg;
    for (;;) {
        int rcvid = MsgReceive(att->chid, &msg, sizeof(msg), NULL);
        if (rcvid == -1) {
            continue;
        }
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(msg.pulse.scoid);
            }
            continue;
        }
        switch (msg.type) {
        case _IO_CONNECT:
            MsgReply(rcvid, EOK, NULL, 0);
            break;
        case HG_MSG_ALERT:
            on_alert(rcvid, &msg.alert);
            break;
        default:
            MsgError(rcvid, ENOSYS);
            break;
        }
    }
}
