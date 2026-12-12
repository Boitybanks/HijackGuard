/*
 * occupancy.h - who is sitting where, and who might be the owner.
 */
#ifndef HG_OCCUPANCY_H
#define HG_OCCUPANCY_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_signals.h"

typedef struct {
    bool     stable[HG_SEAT_COUNT];     /* debounced seat state            */
    bool     pending[HG_SEAT_COUNT];    /* raw differs from stable          */
    uint64_t pending_since[HG_SEAT_COUNT];
    /* Seated when a driver was last verified (owner, family, a child). */
    bool     known[HG_SEAT_COUNT];
} hg_occupancy_t;

/* Edges produced by one update (bitmasks by seat index). */
typedef struct {
    uint32_t became_occupied;
    uint32_t became_empty;
} hg_occ_edges_t;

void hg_occ_init(hg_occupancy_t *o);

/* Debounce the seat-weight sensors. A short bounce never counts. */
hg_occ_edges_t hg_occ_update(hg_occupancy_t *o,
                             const float kg[HG_SEAT_COUNT],
                             uint64_t now_ms, uint32_t debounce_ms);

/* A driver was verified: everyone seated now is "known" (owner/family). */
void hg_occ_mark_verified(hg_occupancy_t *o);

/* Does this weight match the owner or a registered family member? */
bool hg_profile_matches(const hg_profiles_t *p, float kg);
bool hg_profile_is_owner(const hg_profiles_t *p, float kg);

/*
 * True if someone who may be the owner or family is still in the car:
 * a passenger seated since the last verification who never got out, a
 * passenger whose weight matches a registered person (the owner pushed
 * into the passenger seat), or a person the boot radar can see.
 */
bool hg_occ_possible_owner_inside(const hg_occupancy_t *o,
                                  const hg_sensors_t *s,
                                  const hg_profiles_t *p);

bool hg_occ_driver_present(const hg_occupancy_t *o);

/* Number of occupied seats (for the evidence count). */
uint8_t hg_occ_count(const hg_occupancy_t *o);

#endif /* HG_OCCUPANCY_H */
