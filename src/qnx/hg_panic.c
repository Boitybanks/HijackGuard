/*
 * hg_panic.c - the hidden panic button, on the fastest path we have.
 *
 * When the button goes down I hand the alert straight to hg_alert, before
 * anything else happens, then tell the core with a one-way pulse so the
 * guard can react on its next tick. I never wait for the core.
 *
 * In a real car the button is a GPIO line: InterruptAttachEvent() would
 * deliver its edge to me as a pulse at HG_PRIO_PANIC. In the demo the
 * press arrives as a message from hg_bench, hg_sim or hg_gateway. QNX
 * runs me at the sender's priority, and every caller sends at
 * HG_PRIO_PANIC, just like the interrupt would.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "hg_ipc.h"

typedef union {
    uint16_t       type;
    struct _pulse  pulse;
    hg_msg_press_t press;
} panic_msg_t;

static int g_alert_coid = -1;
static int g_core_coid = -1;

static int alert_coid(void)
{
    if (g_alert_coid == -1) {
        g_alert_coid = hg_connect(HG_NAME_ALERT, 0);
    }
    return g_alert_coid;
}

static int core_coid(void)
{
    if (g_core_coid == -1) {
        g_core_coid = hg_connect(HG_NAME_CORE, 0);
    }
    return g_core_coid;
}

/* Hand the alert to hg_alert. Returns when it has gone out. */
static int send_alert(const hg_msg_press_t *p, hg_reply_alert_t *r)
{
    hg_msg_alert_t a = {
        .type = HG_MSG_ALERT, .seq = p->seq, .t_press = p->t_press,
    };
    int coid = alert_coid();
    if (coid == -1) {
        return -1;
    }
    if (MsgSend(coid, &a, sizeof(a), r, sizeof(*r)) == -1) {
        ConnectDetach(coid);      /* hg_alert restarted: reconnect next time */
        g_alert_coid = -1;
        return -1;
    }
    return 0;
}

static void tell_core(bool down)
{
    int coid = core_coid();
    if (coid == -1) {
        return;
    }
    int code = down ? HG_PULSE_PANIC_DOWN : HG_PULSE_PANIC_UP;
    if (MsgSendPulse(coid, HG_PRIO_CORE, code, 0) == -1) {
        ConnectDetach(coid);
        g_core_coid = -1;
    }
}

static void on_press(int rcvid, const hg_msg_press_t *p)
{
    hg_reply_alert_t r;
    memset(&r, 0, sizeof(r));
    r.seq = p->seq;
    if (p->down) {
        r.status = send_alert(p, &r);   /* the alert first, always */
    }
    if (!p->test) {
        tell_core(p->down != 0);
    }
    MsgReply(rcvid, EOK, &r, sizeof(r));
}

int main(void)
{
    if (hg_set_prio(HG_PRIO_PANIC) != 0) {
        perror("hg_panic: priority (run as root?)");
    }
    name_attach_t *att = name_attach(NULL, HG_NAME_PANIC, 0);
    if (att == NULL) {
        perror("hg_panic: name_attach");
        return 1;
    }
    fprintf(stderr, "hg_panic: waiting for the button, priority %d\n",
            HG_PRIO_PANIC);

    panic_msg_t msg;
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
        case HG_MSG_PRESS:
            on_press(rcvid, &msg.press);
            break;
        default:
            MsgError(rcvid, ENOSYS);
            break;
        }
    }
}
