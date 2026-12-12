/*
 * boxin.c - I am layer 1. When our car is stopped, a vehicle stops tight
 * behind it and people get OUT of that vehicle, I raise a box-in warning.
 * Vendors walking up at a robot are not enough on their own. I never act
 * on the car myself: the guard pre-alerts, records and arms the trap.
 */
#include "boxin.h"

void hg_boxin_init(hg_boxin_t *b)
{
    b->cond = false;
    b->cond_since = 0;
    b->reported = false;
    b->ever = false;
    b->last_ms = 0;
}

static bool pattern_visible(const hg_sensors_t *s, const hg_timing_t *cfg)
{
    return s->speed_kmh <= cfg->boxin_slow_kmh &&
           s->rear_gap_m >= 0.0f &&
           s->rear_gap_m <= cfg->boxin_gap_m &&
           s->rear_stopped &&
           s->people_from_rear >= 1u; /* got OUT of the car behind: */
                                      /* not a vendor at a robot     */
}

bool hg_boxin_step(hg_boxin_t *b, const hg_sensors_t *s, uint64_t now_ms,
                   const hg_timing_t *cfg)
{
    if (!pattern_visible(s, cfg)) {
        b->cond = false;
        b->reported = false;
        return false;
    }
    if (!b->cond) {
        b->cond = true;
        b->cond_since = now_ms;
    }
    if (b->reported || now_ms - b->cond_since < cfg->boxin_hold_ms) {
        return false;
    }
    b->reported = true;
    b->ever = true;
    b->last_ms = now_ms;
    return true;
}

bool hg_boxin_recent(const hg_boxin_t *b, uint64_t now_ms,
                     const hg_timing_t *cfg)
{
    return b->ever && now_ms - b->last_ms <= cfg->armed_window_ms;
}
