/*
 * vehicle.h - a simulated car on a road in Soweto (BUILD_BRIEF section 6).
 */
#ifndef HG_VEHICLE_H
#define HG_VEHICLE_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_signals.h"

typedef struct {
    float    speed_kmh;
    float    target_kmh;      /* what the person driving wants          */
    bool     engine_on;
    double   odometer_m;
    float    seat_kg[HG_SEAT_COUNT];
    bool     door_open[HG_SEAT_COUNT];
    bool     boot_person;
    bool     gps_on;
    bool     signal_ok;
    float    rear_gap_m;
    bool     rear_stopped;
    uint8_t  people_from_rear;
    float    accel_ms2;       /* last acceleration, for the dashboard   */

    /* Simulated vision AI */
    uint8_t  outside_people;
    uint8_t  outside_faces;
    uint8_t  outside_masked;
    uint8_t  outside_armed;
    char     plate[HG_PLATE_MAX];
    char     car_colour[HG_COLOUR_MAX];
    char     clothing[HG_CLOTHING_MAX];
    bool     camera_blocked;
    uint16_t cabin_faces;
    uint32_t face_timer_ms;
} hg_vehicle_t;

void hg_vehicle_init(hg_vehicle_t *v);

/*
 * Advance the physics by dt_ms. cap_kmh < 0 means no cap. The cap only
 * limits propulsion (like a real limp mode): when the car is above it,
 * it slows by engine braking, at most 1.5 m/s^2, unless the driver brakes.
 * While cabin_recording is on and the lens is clear, the camera captures
 * one face image per occupant every 2.5 s.
 */
void hg_vehicle_step(hg_vehicle_t *v, float cap_kmh, bool cabin_recording,
                     uint32_t dt_ms);

/* Read the car's sensors, including GPS position along the route. */
void hg_vehicle_sense(const hg_vehicle_t *v, hg_sensors_t *s);

/* Position along the demo route after travelling odometer_m metres. */
void hg_route_position(double odometer_m, double *lat, double *lon);

#endif /* HG_VEHICLE_H */
