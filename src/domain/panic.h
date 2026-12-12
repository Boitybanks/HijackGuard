/*
 * panic.h - layer 2: the hidden panic button and the deliberate spray hold.
 */
#ifndef HG_PANIC_H
#define HG_PANIC_H

#include <stdbool.h>
#include <stdint.h>

#include "geo.h"
#include "hg_config.h"

typedef struct {
    bool        down;
    uint64_t    down_at;
    bool        sprayed_this_hold;
    bool        latched;       /* panic stays "on" until the owner clears it */
    hg_anchor_t where;         /* where the panic was pressed                */
} hg_panic_t;

typedef struct {
    bool pressed;   /* send the silent alert NOW */
    bool spray;     /* deliberate 2 s hold: fire the (simulated) spray */
} hg_panic_result_t;

void hg_panic_init(hg_panic_t *p);

hg_panic_result_t hg_panic_step(hg_panic_t *p, bool down_edge, bool up_edge,
                                const hg_sensors_t *s, uint64_t now_ms,
                                const hg_timing_t *cfg);

/* The owner's thumb says "I'm safe": forget the panic. */
void hg_panic_clear(hg_panic_t *p);

#endif /* HG_PANIC_H */
