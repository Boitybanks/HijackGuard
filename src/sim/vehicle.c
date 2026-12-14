/*
 * vehicle.c - I am a simple, honest car. I speed up at most 2.5 m/s^2,
 * a driver brakes at most 4 m/s^2, and when HijackGuard caps my speed I
 * can only coast down (engine braking, at most 1.5 m/s^2). I drive along
 * a fixed route in Orlando West, Soweto, so the GPS moves like a real one.
 */
#include <math.h>
#include <string.h>

#include "geo.h"
#include "vehicle.h"

#define ACCEL_MAX   2.5f  /* m/s^2 */
#define BRAKE_MAX   4.0f  /* m/s^2, driver's brakes */
#define LIMP_DECEL  1.5f  /* m/s^2, engine braking under a cap */
#define DRIVER_GAIN 0.8f  /* 1/s, how eagerly the driver chases a speed */
#define KMH_PER_MS  3.6f
#define FACE_PERIOD_MS 2500u /* one clear face image per person */

/* Orlando West, Soweto: a ~3 km drive heading north-east. */
static const double ROUTE[][2] = {
    {-26.23860, 27.90650}, {-26.23780, 27.90860}, {-26.23690, 27.91100},
    {-26.23550, 27.91380}, {-26.23380, 27.91650}, {-26.23200, 27.91900},
    {-26.23010, 27.92140}, {-26.22820, 27.92400}, {-26.22600, 27.92650},
    {-26.22380, 27.92900}, {-26.22150, 27.93150}, {-26.21920, 27.93400},
};
#define ROUTE_POINTS (sizeof(ROUTE) / sizeof(ROUTE[0]))

void hg_route_position(double odometer_m, double *lat, double *lon)
{
    double left = (odometer_m > 0.0) ? odometer_m : 0.0;
    for (unsigned i = 0; i + 1u < ROUTE_POINTS; i++) {
        double seg = hg_geo_distance_m(ROUTE[i][0], ROUTE[i][1],
                                       ROUTE[i + 1u][0], ROUTE[i + 1u][1]);
        bool last = (i + 2u == ROUTE_POINTS);
        if (left <= seg || last) {
            /* On the last segment, keep going straight past its end. */
            double f = left / seg;
            *lat = ROUTE[i][0] + f * (ROUTE[i + 1u][0] - ROUTE[i][0]);
            *lon = ROUTE[i][1] + f * (ROUTE[i + 1u][1] - ROUTE[i][1]);
            return;
        }
        left -= seg;
    }
    *lat = ROUTE[0][0];
    *lon = ROUTE[0][1];
}

void hg_vehicle_init(hg_vehicle_t *v)
{
    memset(v, 0, sizeof(*v));
    v->gps_on = true;
    v->signal_ok = true;
    v->rear_gap_m = -1.0f;
}

static float clamp_f(float x, float lo, float hi)
{
    return (x < lo) ? lo : (x > hi) ? hi : x;
}

static float driver_accel(const hg_vehicle_t *v, float speed_ms, float dt)
{
    bool driving = v->engine_on && hg_seat_taken(v->seat_kg[HG_SEAT_DRIVER]);
    float want = driving ? v->target_kmh / KMH_PER_MS : 0.0f;
    if (want <= 0.0f && speed_ms < 1.0f) {
        return -fminf(BRAKE_MAX, speed_ms / dt); /* come to a clean stop */
    }
    float a = clamp_f(DRIVER_GAIN * (want - speed_ms) * 2.0f,
                      -BRAKE_MAX, ACCEL_MAX);
    if (!v->engine_on && a > 0.0f) {
        a = 0.0f; /* no engine, no push */
    }
    return a;
}

static float apply_cap(float a, float speed_ms, float cap_kmh, float dt)
{
    if (cap_kmh < 0.0f) {
        return a;
    }
    float cap_ms = cap_kmh / KMH_PER_MS;
    if (speed_ms > cap_ms) {
        float coast = -fminf(LIMP_DECEL, (speed_ms - cap_ms) / dt);
        return fminf(a, coast);
    }
    return fminf(a, (cap_ms - speed_ms) / dt);
}

static void capture_faces(hg_vehicle_t *v, bool recording, uint32_t dt_ms)
{
    if (!recording || v->camera_blocked) {
        v->face_timer_ms = 0;
        return;
    }
    v->face_timer_ms += dt_ms;
    if (v->face_timer_ms < FACE_PERIOD_MS) {
        return;
    }
    v->face_timer_ms = 0;
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        if (hg_seat_taken(v->seat_kg[i]) && v->cabin_faces < 60000u) {
            v->cabin_faces++;
        }
    }
}

void hg_vehicle_step(hg_vehicle_t *v, float cap_kmh, bool cabin_recording,
                     uint32_t dt_ms)
{
    capture_faces(v, cabin_recording, dt_ms);
    float dt = (float)dt_ms / 1000.0f;
    if (dt <= 0.0f) {
        return;
    }
    float speed_ms = v->speed_kmh / KMH_PER_MS;
    float a = driver_accel(v, speed_ms, dt);
    a = apply_cap(a, speed_ms, cap_kmh, dt);
    float next = speed_ms + a * dt;
    if (next < 0.0f) {
        next = 0.0f;
    }
    v->odometer_m += (double)((speed_ms + next) * 0.5f * dt);
    v->speed_kmh = next * KMH_PER_MS;
    v->accel_ms2 = a;
}

void hg_vehicle_sense(const hg_vehicle_t *v, hg_sensors_t *s)
{
    memset(s, 0, sizeof(*s));
    s->speed_kmh = v->speed_kmh;
    s->engine_on = v->engine_on;
    for (unsigned i = 0; i < HG_SEAT_COUNT; i++) {
        s->seat_kg[i] = v->seat_kg[i];
        s->door_open[i] = v->door_open[i];
    }
    s->boot_person = v->boot_person;
    s->gps_valid = v->gps_on;
    if (v->gps_on) {
        hg_route_position(v->odometer_m, &s->lat, &s->lon);
    }
    s->odometer_m = v->odometer_m;
    s->signal_ok = v->signal_ok;
    s->rear_gap_m = v->rear_gap_m;
    s->rear_stopped = v->rear_stopped;
    s->people_from_rear = v->people_from_rear;
    s->outside_people = v->outside_people;
    s->outside_faces = v->outside_faces;
    s->outside_masked = v->outside_masked;
    s->outside_armed = v->outside_armed;
    memcpy(s->plate, v->plate, sizeof(s->plate));
    memcpy(s->car_colour, v->car_colour, sizeof(s->car_colour));
    memcpy(s->clothing, v->clothing, sizeof(s->clothing));
    s->cabin_faces = v->cabin_faces;
    s->cabin_camera_blocked = v->camera_blocked;
}
