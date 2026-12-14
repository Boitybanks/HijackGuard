/*
 * world.c - I run the loop a real car would run: read the sensors, let
 * the guard decide, let the safety monitor check that decision, act on
 * the car, then let physics move it on by one tick.
 */
#include <stdio.h>
#include <string.h>

#include "world.h"

static const hg_profiles_t DEFAULT_PROFILES = {
    .owner_kg = 68.0f, .family_kg = {0}, .n_family = 0, .tolerance_kg = 6.0f,
};

void hg_world_init(hg_world_t *w, const hg_timing_t *cfg)
{
    memset(w, 0, sizeof(*w));
    w->cfg = cfg;
    w->profiles = DEFAULT_PROFILES;
    hg_guard_init(&w->guard, cfg, &w->profiles);
    hg_vehicle_init(&w->car);
    hg_alertq_init(&w->queue);
    hg_monitor_init(&w->monitor);
    w->out.mode = HG_MODE_PARKED;
    w->out.speed_cap_kmh = HG_NO_CAP;
}

static void apply_boxin(hg_vehicle_t *car, const hg_cmd_t *c)
{
    if (c->kind == HG_CMD_BOXIN_CLEAR) {
        car->rear_gap_m = -1.0f;
        car->rear_stopped = false;
        car->people_from_rear = 0;
        return;
    }
    car->rear_gap_m = c->f;
    car->rear_stopped = c->on != 0;
    car->people_from_rear = (uint8_t)c->a;
}

static void apply_profile(hg_world_t *w, const hg_cmd_t *c)
{
    if (c->on) {
        w->profiles.owner_kg = c->f;
    } else if (w->profiles.n_family < 4u) {
        w->profiles.family_kg[w->profiles.n_family++] = c->f;
    }
    w->guard.profiles = w->profiles;
}

/* Copy scenario text into a fixed-size field, cutting it to fit. */
static void copy_text(char *dst, size_t size, const char *src)
{
    size_t n = strnlen(src, size - 1u);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool apply_vision(hg_world_t *w, const hg_cmd_t *c)
{
    hg_vehicle_t *car = &w->car;
    switch (c->kind) {
    case HG_CMD_OUTSIDE:
        car->outside_people = (uint8_t)c->a;
        car->outside_faces = (uint8_t)c->b;
        car->outside_masked = (uint8_t)c->c;
        car->outside_armed = (uint8_t)c->d;
        return true;
    case HG_CMD_GETAWAY:
        copy_text(car->plate, sizeof(car->plate), c->text);
        copy_text(car->car_colour, sizeof(car->car_colour), c->text2);
        return true;
    case HG_CMD_CLOTHING:
        copy_text(car->clothing, sizeof(car->clothing), c->text);
        return true;
    case HG_CMD_CAMERA:
        car->camera_blocked = c->on != 0;
        return true;
    case HG_CMD_PROFILE:
        apply_profile(w, c);
        return true;
    default:
        return false;
    }
}

bool hg_world_apply(hg_world_t *w, const hg_cmd_t *c)
{
    hg_vehicle_t *car = &w->car;
    switch (c->kind) {
    case HG_CMD_THUMB:
        w->pending.thumb = (hg_thumb_t)c->a;
        return true;
    case HG_CMD_PANIC:
        if (c->on) {
            w->pending.panic_down = true;
        } else {
            w->pending.panic_up = true;
        }
        return true;
    case HG_CMD_SEAT:
        car->seat_kg[c->a] = c->f;
        return true;
    case HG_CMD_DOOR:
        car->door_open[c->a] = c->on != 0;
        return true;
    case HG_CMD_BOOT:
        car->boot_person = c->on != 0;
        return true;
    case HG_CMD_DRIVE:
        car->target_kmh = c->f;
        return true;
    case HG_CMD_ENGINE_OFF:
        if (car->speed_kmh < 5.0f) {
            car->engine_on = false; /* real cars refuse this at speed */
        }
        return true;
    case HG_CMD_PIN:
    case HG_CMD_APP_UNLOCK:
        if (c->kind == HG_CMD_APP_UNLOCK || c->on) {
            w->pending.backup_unlock = true;
        }
        return true;
    case HG_CMD_JAM:
        car->signal_ok = c->on == 0;
        return true;
    case HG_CMD_GPS:
        car->gps_on = c->on != 0;
        return true;
    case HG_CMD_BOXIN:
    case HG_CMD_BOXIN_CLEAR:
        apply_boxin(car, c);
        return true;
    default:
        return apply_vision(w, c);
    }
}

static void actuate(hg_world_t *w)
{
    for (unsigned i = 0; i < w->out.n_events; i++) {
        hg_event_kind_t k = w->out.events[i].kind;
        if (k == HG_EV_ENGINE_START) {
            w->car.engine_on = true;
        } else if (k == HG_EV_ENGINE_KILL) {
            w->car.engine_on = false;
        }
    }
}

static void report_alert(hg_tick_report_t *r, const hg_alert_t *a,
                         hg_alert_status_t status)
{
    if (r->n_alerts < HG_ALERTQ_CAP) {
        r->alerts[r->n_alerts].alert = *a;
        r->alerts[r->n_alerts].status = status;
        r->n_alerts++;
    }
}

/* The tracker acknowledged the hijack report (simulated: on delivery). */
static void note_delivery(hg_world_t *w, const hg_alert_t *a)
{
    if (a->kind == HG_ALERT_HIJACK_CONFIRMED ||
        a->kind == HG_ALERT_POSSIBLE_KIDNAP || a->kind == HG_ALERT_DURESS ||
        a->kind == HG_ALERT_UNVERIFIED_DRIVER) {
        w->report_ack = true;
    }
}

static void route_alerts(hg_world_t *w, hg_tick_report_t *r)
{
    bool online = w->sensors.signal_ok;
    hg_alert_t a;
    /* Anything waiting goes first, oldest first, when the signal is back. */
    while (online && hg_alertq_pop(&w->queue, &a)) {
        report_alert(r, &a, HG_ALERT_STATUS_FLUSHED);
        w->alerts_sent++;
        note_delivery(w, &a);
    }
    for (unsigned i = 0; i < w->out.n_events; i++) {
        const hg_event_t *ev = &w->out.events[i];
        if (ev->kind != HG_EV_ALERT) {
            continue;
        }
        a.kind = ev->alert;
        a.sev = ev->sev;
        a.dest = ev->dest;
        a.clues = ev->clues;
        a.t_ms = w->now_ms;
        a.lat = w->sensors.lat;
        a.lon = w->sensors.lon;
        a.gps_valid = w->sensors.gps_valid;
        if (online) {
            report_alert(r, &a, HG_ALERT_STATUS_SENT);
            w->alerts_sent++;
            note_delivery(w, &a);
        } else {
            hg_alertq_push(&w->queue, &a);
            report_alert(r, &a, HG_ALERT_STATUS_QUEUED);
        }
    }
}

static bool is_alarm(hg_mode_t m)
{
    return m == HG_MODE_SUSPECT || m == HG_MODE_TRACK_ONLY ||
           m == HG_MODE_CHALLENGE || m == HG_MODE_SAFE_STOP ||
           m == HG_MODE_IMMOBILISED;
}

void hg_world_tick(hg_world_t *w, hg_tick_report_t *r)
{
    memset(r, 0, sizeof(*r));
    hg_vehicle_sense(&w->car, &w->sensors);
    w->sensors.report_ack = w->report_ack;
    hg_guard_step(&w->guard, &w->sensors, &w->pending, w->now_ms, &w->out);
    r->violations = hg_monitor_check(&w->monitor, &w->guard, &w->sensors,
                                     &w->pending, &w->out, w->cfg->tick_ms,
                                     r->why, sizeof(r->why));
    actuate(w);
    route_alerts(w, r);
    hg_vehicle_step(&w->car, w->out.speed_cap_kmh, w->out.rec_cabin,
                    w->cfg->tick_ms);
    if (!is_alarm(w->out.mode)) {
        w->report_ack = false; /* a new hijack needs a new report */
    }
    memset(&w->pending, 0, sizeof(w->pending));
    w->now_ms += w->cfg->tick_ms;
}
