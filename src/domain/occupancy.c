/*
 * occupancy.c - I feel the seats. My most important job is to notice when
 * the owner, or their child, could still be inside, because HijackGuard
 * must never stop a car with them in it. Weight is a soft clue, so I use
 * it only to be MORE careful, never to accuse anyone on its own.
 */
#include <math.h>
#include <string.h>

#include "occupancy.h"

void hg_occ_init(hg_occupancy_t *o)
{
    memset(o, 0, sizeof(*o));
}

hg_occ_edges_t hg_occ_update(hg_occupancy_t *o,
                             const float kg[HG_SEAT_COUNT],
                             uint64_t now_ms, uint32_t debounce_ms)
{
    hg_occ_edges_t e = {0u, 0u};
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        bool raw = hg_seat_taken(kg[i]);
        if (raw == o->stable[i]) {
            o->pending[i] = false;
            continue;
        }
        if (!o->pending[i]) {
            o->pending[i] = true;
            o->pending_since[i] = now_ms;
        }
        if (now_ms - o->pending_since[i] < debounce_ms) {
            continue;
        }
        o->stable[i] = raw;
        o->pending[i] = false;
        if (raw) {
            e.became_occupied |= 1u << i;
        } else {
            e.became_empty |= 1u << i;
            o->known[i] = false;
        }
    }
    return e;
}

void hg_occ_mark_verified(hg_occupancy_t *o)
{
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        o->known[i] = (i != HG_SEAT_DRIVER) && o->stable[i];
    }
}

static bool near_kg(float a, float b, float tol)
{
    return b > 0.0f && fabsf(a - b) <= tol;
}

bool hg_profile_is_owner(const hg_profiles_t *p, float kg)
{
    return near_kg(kg, p->owner_kg, p->tolerance_kg);
}

bool hg_profile_matches(const hg_profiles_t *p, float kg)
{
    if (hg_profile_is_owner(p, kg)) {
        return true;
    }
    for (unsigned i = 0; i < p->n_family && i < 4u; i++) {
        if (near_kg(kg, p->family_kg[i], p->tolerance_kg)) {
            return true;
        }
    }
    return false;
}

bool hg_occ_possible_owner_inside(const hg_occupancy_t *o,
                                  const hg_sensors_t *s,
                                  const hg_profiles_t *p)
{
    if (s->boot_person) {
        return true;
    }
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        if (i == HG_SEAT_DRIVER || !o->stable[i]) {
            continue;
        }
        if (o->known[i] || hg_profile_matches(p, s->seat_kg[i])) {
            return true;
        }
    }
    return false;
}

bool hg_occ_driver_present(const hg_occupancy_t *o)
{
    return o->stable[HG_SEAT_DRIVER];
}

uint8_t hg_occ_count(const hg_occupancy_t *o)
{
    uint8_t n = 0;
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        n = (uint8_t)(n + (o->stable[i] ? 1u : 0u));
    }
    return n;
}
