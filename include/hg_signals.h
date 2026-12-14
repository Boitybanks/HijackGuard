/*
 * hg_signals.h - what the car tells HijackGuard each tick.
 *
 * I am the snapshot of the physical car: seat weights, doors, speed,
 * position, signal, and what the cameras' vision AI has seen so far. The
 * simulator fills me in the demo; in a real car the body computer, the
 * seat-occupancy sensors and the camera ECU would. The core only reads me.
 */
#ifndef HG_SIGNALS_H
#define HG_SIGNALS_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_types.h"

#define HG_SEAT_OCCUPIED_KG 10.0f /* below this a seat counts as empty */
#define HG_PLATE_MAX        12
#define HG_COLOUR_MAX       12
#define HG_CLOTHING_MAX     41

typedef struct {
    float    speed_kmh;
    bool     engine_on;
    float    seat_kg[HG_SEAT_COUNT];   /* seat-weight sensors (kg)        */
    bool     door_open[HG_SEAT_COUNT];
    bool     boot_person;              /* 60 GHz in-cabin/boot radar       */
    bool     gps_valid;                /* false when a GPS jammer is used  */
    double   lat;
    double   lon;
    double   odometer_m;               /* wheel odometer, never jammed     */
    bool     signal_ok;                /* cellular link for alerts         */
    bool     report_ack;               /* the hijack report was delivered  */

    /* Layer 1: rear camera/radar */
    float    rear_gap_m;               /* < 0 = nothing behind             */
    bool     rear_stopped;             /* the vehicle behind is stationary */
    uint8_t  people_from_rear;         /* people who got OUT of that car   */

    /* Vision AI evidence (cumulative, best so far) */
    uint8_t  outside_people;
    uint8_t  outside_faces;            /* clear face images captured       */
    uint8_t  outside_masked;           /* people wearing balaclavas        */
    uint8_t  outside_armed;            /* people with a visible weapon     */
    char     plate[HG_PLATE_MAX];      /* getaway car plate, "" = unread   */
    char     car_colour[HG_COLOUR_MAX];
    char     clothing[HG_CLOTHING_MAX];
    uint16_t cabin_faces;              /* face images taken inside         */
    bool     cabin_camera_blocked;     /* lens covered                     */
} hg_sensors_t;

/* Things a person did during this tick (edges, not levels). */
typedef struct {
    hg_thumb_t thumb;          /* start button touched, with this thumb     */
    bool       panic_down;     /* hidden panic button pressed               */
    bool       panic_up;       /* ...released                               */
    bool       backup_unlock;  /* correct PIN on the screen or app unlock   */
} hg_inputs_t;

/* Registered people, by weight (soft biometric, stays in the car). */
typedef struct {
    float   owner_kg;
    float   family_kg[4];
    uint8_t n_family;
    float   tolerance_kg;      /* clothes, bags, a heavy lunch              */
} hg_profiles_t;

static inline bool hg_seat_taken(float kg)
{
    return kg >= HG_SEAT_OCCUPIED_KG;
}

#endif /* HG_SIGNALS_H */
