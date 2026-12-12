/*
 * alertq.c - I hold alerts while hijackers jam the signal, in order, with
 * no malloc. When the signal returns, they all go out, oldest first.
 */
#include "alertq.h"

void hg_alertq_init(hg_alertq_t *q)
{
    q->head = 0;
    q->count = 0;
    q->dropped = 0;
}

static uint32_t slot(const hg_alertq_t *q, uint32_t i)
{
    return (q->head + i) % HG_ALERTQ_CAP;
}

/* Remove item i (0 = oldest) by shifting the newer ones down. */
static void remove_at(hg_alertq_t *q, uint32_t i)
{
    for (uint32_t k = i; k + 1u < q->count; k++) {
        q->items[slot(q, k)] = q->items[slot(q, k + 1u)];
    }
    q->count--;
}

static bool drop_oldest_location(hg_alertq_t *q)
{
    for (uint32_t i = 0; i < q->count; i++) {
        if (q->items[slot(q, i)].kind == HG_ALERT_LOCATION) {
            remove_at(q, i);
            q->dropped++;
            return true;
        }
    }
    return false;
}

static bool drop_oldest_non_critical(hg_alertq_t *q)
{
    for (uint32_t i = 0; i < q->count; i++) {
        if (q->items[slot(q, i)].sev != HG_SEV_CRITICAL) {
            remove_at(q, i);
            q->dropped++;
            return true;
        }
    }
    return false;
}

bool hg_alertq_push(hg_alertq_t *q, const hg_alert_t *a)
{
    if (q->count == HG_ALERTQ_CAP && !drop_oldest_location(q)) {
        if (a->kind == HG_ALERT_LOCATION) {
            q->dropped++;
            return false;
        }
        if (!drop_oldest_non_critical(q)) {
            /* Full of critical alerts. Keep the first ones (the panic, the
             * hijack) and let the newest replace the last queued one, so
             * the freshest position still goes out. */
            q->items[slot(q, q->count - 1u)] = *a;
            q->dropped++;
            return true;
        }
    }
    q->items[slot(q, q->count)] = *a;
    q->count++;
    return true;
}

bool hg_alertq_pop(hg_alertq_t *q, hg_alert_t *out)
{
    if (q->count == 0u) {
        return false;
    }
    *out = q->items[q->head];
    q->head = (q->head + 1u) % HG_ALERTQ_CAP;
    q->count--;
    return true;
}

uint32_t hg_alertq_count(const hg_alertq_t *q)
{
    return q->count;
}
