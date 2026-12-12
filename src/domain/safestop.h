/*
 * safestop.h - the gentle speed ramp-down (BUILD_BRIEF section 7).
 */
#ifndef HG_SAFESTOP_H
#define HG_SAFESTOP_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_config.h"

typedef struct {
    float    cap_kmh;       /* current speed cap handed to the powertrain */
    bool     below;         /* speed is under the stop threshold          */
    uint64_t below_since;
} hg_safestop_t;

/* Start the ramp at the car's current speed (no sudden drop). */
void hg_ss_begin(hg_safestop_t *ss, float speed_kmh);

/*
 * Advance the ramp by dt_ms:  cap = max(0, min(cap, v) - R * dt)
 * so the cap never falls faster than R (1 m/s^2) and cannot be "banked"
 * by braking and then accelerating again. Returns true once the car has
 * stayed below stop_speed_kmh for stop_hold_ms.
 */
bool hg_ss_step(hg_safestop_t *ss, float speed_kmh, uint32_t dt_ms,
                uint64_t now_ms, const hg_timing_t *cfg);

/* Seconds a stop takes from speed v at the configured ramp rate. */
float hg_ss_eta_s(float speed_kmh, const hg_timing_t *cfg);

#endif /* HG_SAFESTOP_H */
