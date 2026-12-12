/*
 * hg_config.h - HijackGuard timing sets (BUILD_BRIEF section 4.2).
 *
 * I hold every number that decides *when* HijackGuard acts. DEMO squeezes
 * the story into a 70-second video; REAL is what a car on a Soweto road
 * would use. The logic never hard-codes a time: it always asks me.
 */
#ifndef HG_CONFIG_H
#define HG_CONFIG_H

#include <stdint.h>

typedef struct {
    const char *name;            /* "demo" or "real"                          */
    uint32_t tick_ms;            /* core control loop period                  */
    uint32_t seat_debounce_ms;   /* a seat must stay changed this long        */
    uint32_t verify_window_ms;   /* time to touch start after a seat change   */
    uint32_t departure_min_ms;   /* minimum time before any challenge         */
    float    departure_dist_m;   /* straight-line distance from the owner     */
    uint32_t challenge_ms;       /* on-screen thumb countdown                 */
    float    stop_start_max_kmh; /* never begin a safe stop above this        */
    float    stop_decel_kmh_s;   /* speed cap falls at most this fast         */
    float    stop_speed_kmh;     /* "stopped" means below this                */
    uint32_t stop_hold_ms;       /* ...for this long                          */
    float    boxin_gap_m;        /* rear vehicle closer than this             */
    float    boxin_slow_kmh;     /* we are (almost) stationary                */
    uint32_t boxin_hold_ms;      /* box-in condition must hold this long      */
    uint32_t armed_window_ms;    /* box-in arms the trap for this long        */
    float    standdown_kmh;      /* owner drove off the box-in above this     */
    uint32_t evidence_audio_ms;  /* recorded talk wanted before the stop      */
    uint32_t evidence_max_ms;    /* camera covered/jammed: stop after this    */
    uint32_t occupant_clear_ms;  /* possible owner gone for this long         */
    uint32_t spray_hold_ms;      /* deliberate panic hold for the spray       */
    uint32_t location_period_ms; /* live location updates during a hijack     */
    uint32_t horn_ms;            /* horn sounds this long after the stop      */
    uint32_t flash_ms;           /* short screen messages ("confirmed")       */
} hg_timing_t;

extern const hg_timing_t HG_TIMING_DEMO;
extern const hg_timing_t HG_TIMING_REAL;

/* Returns DEMO or REAL by name, or 0 (NULL) if the name is unknown. */
const hg_timing_t *hg_timing_by_name(const char *name);

#endif /* HG_CONFIG_H */
