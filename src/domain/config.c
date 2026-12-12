/*
 * config.c - I am the two timing sets. Change a number here and every
 * process, test and scenario picks it up. See BUILD_BRIEF section 4.2.
 */
#include <string.h>

#include "hg_config.h"

const hg_timing_t HG_TIMING_DEMO = {
    .name = "demo",
    .tick_ms = 50,
    .seat_debounce_ms = 500,
    .verify_window_ms = 8000,
    .departure_min_ms = 10000,
    .departure_dist_m = 150.0f,
    .challenge_ms = 10000,
    .stop_start_max_kmh = 80.0f,
    .stop_decel_kmh_s = 3.6f, /* 1 m/s^2: gentler than normal braking */
    .stop_speed_kmh = 5.0f,
    .stop_hold_ms = 1000,
    .boxin_gap_m = 3.0f,
    .boxin_slow_kmh = 3.0f,
    .boxin_hold_ms = 1500,
    .armed_window_ms = 60000,
    .standdown_kmh = 20.0f,
    .evidence_audio_ms = 10000,
    .evidence_max_ms = 30000,
    .occupant_clear_ms = 3000,
    .spray_hold_ms = 2000,
    .location_period_ms = 5000,
    .horn_ms = 10000,
    .flash_ms = 2000,
};

const hg_timing_t HG_TIMING_REAL = {
    .name = "real",
    .tick_ms = 50,
    .seat_debounce_ms = 1000,
    .verify_window_ms = 20000,
    .departure_min_ms = 60000,
    .departure_dist_m = 1000.0f,
    .challenge_ms = 30000,
    .stop_start_max_kmh = 80.0f,
    .stop_decel_kmh_s = 3.6f,
    .stop_speed_kmh = 5.0f,
    .stop_hold_ms = 1000,
    .boxin_gap_m = 3.0f,
    .boxin_slow_kmh = 3.0f,
    .boxin_hold_ms = 3000,
    .armed_window_ms = 300000,
    .standdown_kmh = 20.0f,
    .evidence_audio_ms = 45000,
    .evidence_max_ms = 300000,
    .occupant_clear_ms = 10000,
    .spray_hold_ms = 2000,
    .location_period_ms = 15000,
    .horn_ms = 30000,
    .flash_ms = 2000,
};

const hg_timing_t *hg_timing_by_name(const char *name)
{
    if (name == 0) {
        return 0;
    }
    if (strcmp(name, "demo") == 0) {
        return &HG_TIMING_DEMO;
    }
    if (strcmp(name, "real") == 0) {
        return &HG_TIMING_REAL;
    }
    return 0;
}
