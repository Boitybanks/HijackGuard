/*
 * world.h - one simulated car with HijackGuard inside it.
 *
 * I wire the pure guard to the simulated vehicle, the alert queue and the
 * safety monitor. The replay tool and the host runtime both drive me, so
 * the dashboard always sees the real C logic, never a copy of it.
 */
#ifndef HG_WORLD_H
#define HG_WORLD_H

#include <stdbool.h>
#include <stdint.h>

#include "alertq.h"
#include "cmd.h"
#include "guard.h"
#include "invariants.h"
#include "vehicle.h"

typedef enum {
    HG_ALERT_STATUS_SENT = 0,   /* went out this tick                      */
    HG_ALERT_STATUS_QUEUED,     /* no signal: waiting in the queue         */
    HG_ALERT_STATUS_FLUSHED     /* was queued, went out when signal returned*/
} hg_alert_status_t;

typedef struct {
    hg_alert_t        alert;
    hg_alert_status_t status;
} hg_alert_report_t;

typedef struct {
    hg_alert_report_t alerts[HG_ALERTQ_CAP];
    uint32_t          n_alerts;
    int               violations;
    char              why[160];
} hg_tick_report_t;

typedef struct {
    const hg_timing_t *cfg;
    hg_guard_t   guard;
    hg_vehicle_t car;
    hg_alertq_t  queue;
    hg_monitor_t monitor;
    hg_inputs_t  pending;     /* inputs collected since the last tick  */
    hg_sensors_t sensors;     /* what the guard saw on the last tick   */
    hg_outputs_t out;         /* what the guard decided on that tick   */
    uint64_t     now_ms;
    uint32_t     alerts_sent;
    hg_profiles_t profiles;   /* registered weights (default owner 68 kg) */
    bool         report_ack;  /* the tracker confirmed the hijack report */
} hg_world_t;

void hg_world_init(hg_world_t *w, const hg_timing_t *cfg);

/* Apply a car command. Returns false for commands that are not about the
 * car (scenario, timing, reset, caption): the caller handles those. */
bool hg_world_apply(hg_world_t *w, const hg_cmd_t *c);

/* Run one tick: sense, decide, check, actuate, move the car. */
void hg_world_tick(hg_world_t *w, hg_tick_report_t *report);

#endif /* HG_WORLD_H */
