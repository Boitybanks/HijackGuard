/*
 * geo.h - distances on the Earth, and "how far have we gone from the owner".
 */
#ifndef HG_GEO_H
#define HG_GEO_H

#include <stdbool.h>

#include "hg_signals.h"

/* A remembered place: where the owner was left, or where panic was pressed. */
typedef struct {
    bool   set;
    bool   gps_valid;
    double lat;
    double lon;
    double odometer_m;
} hg_anchor_t;

/* Great-circle (haversine) distance in metres. */
double hg_geo_distance_m(double lat1, double lon1, double lat2, double lon2);

/* Remember the car's current position. */
hg_anchor_t hg_anchor_here(const hg_sensors_t *s);

/*
 * Conservative distance from an anchor, in metres.
 * With GPS at both ends: the straight-line distance (driving in circles
 * near the owner does not count). Without GPS (jammer): half the wheel
 * odometer distance, because road distance always over-estimates how far
 * away we really are. Returns 0 for an unset anchor.
 */
double hg_departure_m(const hg_anchor_t *a, const hg_sensors_t *s);

#endif /* HG_GEO_H */
