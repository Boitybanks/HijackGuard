/*
 * invariants.h - the safety monitor (BUILD_BRIEF section 14).
 *
 * I watch the guard from the outside, tick by tick, and shout if it ever
 * breaks one of HijackGuard's safety promises. Replay and CI run me on
 * every scenario; hg_core on QNX runs me live and logs any violation.
 */
#ifndef HG_INVARIANTS_H
#define HG_INVARIANTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "guard.h"

typedef enum {
    HG_INV_NO_KILL_AT_SPEED = 1,  /* engine only stopped below 5 km/h      */
    HG_INV_GENTLE_CAP,            /* cap never falls faster than 1 m/s^2   */
    HG_INV_NEVER_LOCK_IN,         /* stopped car = doors unlocked          */
    HG_INV_PEOPLE_FIRST,          /* owner may be inside = never stop      */
    HG_INV_DISTANCE_FIRST,        /* no challenge/stop near the owner      */
    HG_INV_NO_HIGHWAY_STOP,       /* safe stop never starts above 80 km/h  */
    HG_INV_SILENT_NEAR_OWNER,     /* noise only once stopped, never with   */
                                  /* the owner in the driver seat          */
    HG_INV_DELIBERATE_SPRAY,      /* spray only after a 2 s hold, once     */
    HG_INV_PANIC_IMMEDIATE,       /* panic alert in the same tick          */
    HG_INV_POKER_FACE,            /* screen never reveals suspicion        */
    HG_INV_OWNER_OVERRIDE,        /* the owner's thumb always wins         */
    HG_INV_NO_AUTO_START,         /* the engine only starts on a touch     */
    HG_INV_PRE_ALERT_IMMEDIATE,   /* 2+ clues = PRE_ALERT in the same    */
                                  /* tick, and never on one clue alone   */
    HG_INV_EVIDENCE_FIRST,        /* evidence pack goes out before a stop  */
    HG_INV_COUNT_PLUS_ONE
} hg_inv_id_t;

#define HG_INV_COUNT ((int)HG_INV_COUNT_PLUS_ONE - 1)

typedef struct {
    bool      has_prev;
    hg_mode_t prev_mode;
    float     prev_cap;
    bool      panic_down;
    uint64_t  panic_down_at;
    bool      sprayed_this_hold;
    bool      boxin_seen;       /* a box-in warning was given...       */
    uint64_t  boxin_seen_at;    /* ...at this time                     */
    bool      threat_prev;      /* 2+ clues together on the last tick  */
    uint32_t  violations;
    uint32_t  per_rule[HG_INV_COUNT + 1];
} hg_monitor_t;

void hg_monitor_init(hg_monitor_t *m);

/*
 * Check one tick. Call after hg_guard_step with the same sensors/inputs.
 * Returns the number of rules broken this tick (0 = all good) and writes
 * a readable description of the first one into why.
 */
int hg_monitor_check(hg_monitor_t *m, const hg_guard_t *g,
                     const hg_sensors_t *s, const hg_inputs_t *in,
                     const hg_outputs_t *out, uint32_t dt_ms,
                     char *why, size_t why_len);

const char *hg_inv_name(int id);

#endif /* HG_INVARIANTS_H */
