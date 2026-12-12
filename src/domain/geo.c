/*
 * geo.c - I measure how far the car is from where the owner was left.
 * "Distance before action" (BUILD_BRIEF 4.4) depends on me being honest,
 * so when GPS is jammed I under-estimate rather than over-estimate.
 */
#include <math.h>

#include "geo.h"

#define EARTH_RADIUS_M 6371000.0
#define DEG_TO_RAD     (3.14159265358979323846 / 180.0)
#define ODOMETER_TRUST 0.5 /* road distance >= straight-line distance */

double hg_geo_distance_m(double lat1, double lon1, double lat2, double lon2)
{
    double p1 = lat1 * DEG_TO_RAD;
    double p2 = lat2 * DEG_TO_RAD;
    double dp = (lat2 - lat1) * DEG_TO_RAD;
    double dl = (lon2 - lon1) * DEG_TO_RAD;
    double h = sin(dp / 2.0) * sin(dp / 2.0) +
               cos(p1) * cos(p2) * sin(dl / 2.0) * sin(dl / 2.0);
    if (h > 1.0) {
        h = 1.0;
    }
    return 2.0 * EARTH_RADIUS_M * asin(sqrt(h));
}

hg_anchor_t hg_anchor_here(const hg_sensors_t *s)
{
    hg_anchor_t a;
    a.set = true;
    a.gps_valid = s->gps_valid;
    a.lat = s->lat;
    a.lon = s->lon;
    a.odometer_m = s->odometer_m;
    return a;
}

double hg_departure_m(const hg_anchor_t *a, const hg_sensors_t *s)
{
    if (!a->set) {
        return 0.0;
    }
    if (a->gps_valid && s->gps_valid) {
        return hg_geo_distance_m(a->lat, a->lon, s->lat, s->lon);
    }
    double road = s->odometer_m - a->odometer_m;
    return (road > 0.0) ? road * ODOMETER_TRUST : 0.0;
}
