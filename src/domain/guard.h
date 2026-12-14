/*
 * guard.h - the HijackGuard aggregate: one car's protection state.
 *
 * Pure domain logic. No I/O, no OS calls, no malloc, no clocks: time comes
 * in as now_ms, the car comes in as sensors, decisions go out as outputs
 * and events. That is why the same code runs on QNX, in CI and in replay.
 */
#ifndef HG_GUARD_H
#define HG_GUARD_H

#include <stdbool.h>
#include <stdint.h>

#include "boxin.h"
#include "evidence.h"
#include "geo.h"
#include "hg_config.h"
#include "hg_signals.h"
#include "hg_types.h"
#include "occupancy.h"
#include "panic.h"
#include "safestop.h"

#define HG_MAX_EVENTS 16u
#define HG_NO_CAP     (-1.0f)

typedef struct {
    hg_mode_t   mode;
    hg_reason_t reason;
    float       speed_cap_kmh;   /* HG_NO_CAP when the car is unrestricted */
    bool        hazards;
    bool        horn;
    bool        siren;
    bool        doors_unlocked;  /* HijackGuard never LOCKS a door         */
    bool        rec_outside;     /* 360 cameras                            */
    bool        rec_cabin;       /* cabin camera                           */
    bool        rec_audio;       /* cabin microphone                       */
    bool        engine_lockout;  /* engine may not run / restart           */
    bool        armed;           /* box-in trap is set                     */
    bool        evidence_enough;
    hg_screen_t screen;          /* what the in-car screen shows           */
    uint32_t    countdown_ms;    /* challenge countdown                    */
    double      departure_m;     /* distance from where the owner was left */
    bool        possible_owner_inside;
    uint8_t     n_events;
    uint8_t     events_dropped;
    hg_event_t  events[HG_MAX_EVENTS];
} hg_outputs_t;

typedef struct {
    const hg_timing_t *cfg;
    hg_profiles_t  profiles;

    hg_mode_t      mode;
    hg_reason_t    reason;
    uint64_t       mode_since;

    hg_occupancy_t occ;
    hg_boxin_t     boxin;
    hg_panic_t     panic;
    hg_safestop_t  ss;
    hg_evidence_t  evidence;

    bool           armed;           /* possible hijack: trap set            */
    uint8_t        clues;           /* HG_CLUE_* seen in this episode: WHY  */
    bool           threat_reported; /* the pre-alert for these clues is out */
    uint64_t       armed_at;
    bool           duress;          /* sticky until the owner's own thumb   */
    bool           definite;        /* this hijack is certain, not a hunch  */
    bool           driver_left;     /* seat emptied with the engine running */
    hg_anchor_t    owner_spot;      /* where the owner was left             */
    uint64_t       suspect_since;   /* departure + evidence clocks          */
    uint64_t       verify_deadline;
    uint64_t       challenge_deadline;
    bool           challenge_failed;
    bool           covert_prompt;   /* keep showing "Touch to continue"     */
    uint64_t       prompt_until;
    bool           occupants_clear;
    uint64_t       occupants_clear_since;
    uint64_t       last_location_ms;
    uint64_t       immobilised_at;
    bool           rec_outside;
    bool           rec_cabin;
    bool           rec_audio;
    bool           alerted;         /* someone outside was told something  */
    hg_screen_t    flash;
    uint64_t       flash_until;
    bool           engine_was_on;
    bool           kill_sent;
    bool           has_last;
    uint64_t       last_ms;
} hg_guard_t;

void hg_guard_init(hg_guard_t *g, const hg_timing_t *cfg,
                   const hg_profiles_t *profiles);

/* Run one control tick. Fills *out completely (events included). */
void hg_guard_step(hg_guard_t *g, const hg_sensors_t *s, const hg_inputs_t *in,
                   uint64_t now_ms, hg_outputs_t *out);

#endif /* HG_GUARD_H */
