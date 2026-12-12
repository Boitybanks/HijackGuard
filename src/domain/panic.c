/*
 * panic.c - I am the hidden button. A press must become an alert in the
 * same tick, with no waiting and no debounce delay on the alert itself.
 * The spray is different: it needs a deliberate, continuous 2-second hold
 * and fires at most once per hold. It never fires on its own.
 */
#include "panic.h"

void hg_panic_init(hg_panic_t *p)
{
    p->down = false;
    p->down_at = 0;
    p->sprayed_this_hold = false;
    p->latched = false;
    p->where.set = false;
    p->where.gps_valid = false;
    p->where.lat = 0.0;
    p->where.lon = 0.0;
    p->where.odometer_m = 0.0;
}

hg_panic_result_t hg_panic_step(hg_panic_t *p, bool down_edge, bool up_edge,
                                const hg_sensors_t *s, uint64_t now_ms,
                                const hg_timing_t *cfg)
{
    hg_panic_result_t r = {false, false};

    if (down_edge && !p->down) {
        p->down = true;
        p->down_at = now_ms;
        p->sprayed_this_hold = false;
        p->latched = true;
        p->where = hg_anchor_here(s);
        r.pressed = true;
    }
    if (up_edge) {
        p->down = false;
        p->sprayed_this_hold = false;
        return r;
    }
    if (p->down && !p->sprayed_this_hold &&
        now_ms - p->down_at >= cfg->spray_hold_ms) {
        p->sprayed_this_hold = true;
        r.spray = true;
    }
    return r;
}

void hg_panic_clear(hg_panic_t *p)
{
    p->latched = false;
    p->where.set = false;
}
