/*
 * json_out.c - I write HijackGuard's story as JSON lines for the
 * dashboard. No library, no malloc: snprintf into the caller's buffer.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "json_out.h"
#include "threat.h"

typedef struct {
    char  *buf;
    size_t len;
    size_t used;
    bool   overflow;
} jw_t;

static void jw_printf(jw_t *w, const char *fmt, ...)
{
    if (w->overflow) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(w->buf + w->used, w->len - w->used, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= w->len - w->used) {
        w->overflow = true;
        return;
    }
    w->used += (size_t)n;
}

/* Write a JSON string with escaping. */
static void jw_str(jw_t *w, const char *s)
{
    jw_printf(w, "\"");
    for (const char *p = s; *p != '\0' && !w->overflow; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '"' || ch == '\\') {
            jw_printf(w, "\\%c", ch);
        } else if (ch < 0x20u) {
            jw_printf(w, "\\u%04x", ch);
        } else {
            jw_printf(w, "%c", ch);
        }
    }
    jw_printf(w, "\"");
}

static int jw_end(jw_t *w)
{
    jw_printf(w, "}");
    if (w->overflow) {
        if (w->len > 0) {
            w->buf[0] = '\0';
        }
        return -1;
    }
    return (int)w->used;
}

static jw_t jw_begin(char *buf, size_t len, uint64_t t_ms, const char *ev)
{
    jw_t w = {buf, len, 0, len == 0};
    jw_printf(&w, "{\"t\":%.2f,\"ev\":", (double)t_ms / 1000.0);
    jw_str(&w, ev);
    return w;
}

static void jw_bool(jw_t *w, const char *key, bool v)
{
    jw_printf(w, ",\"%s\":%d", key, v ? 1 : 0);
}

static void jw_dests(jw_t *w, uint8_t dest)
{
    jw_printf(w, ",\"to\":[");
    bool first = true;
    for (unsigned i = 0; i < HG_DEST_COUNT; i++) {
        if (dest & (1u << i)) {
            jw_printf(w, first ? "" : ",");
            jw_str(w, hg_dest_name(i));
            first = false;
        }
    }
    jw_printf(w, "]");
}

/* "why":["boxed in at the gate","balaclavas",...]: the reasons behind an alert. */
static void jw_why(jw_t *w, uint8_t clues)
{
    jw_printf(w, ",\"why\":[");
    bool first = true;
    for (unsigned i = 0; i < HG_CLUE_COUNT; i++) {
        const char *name = hg_clue_name((uint8_t)(1u << i));
        if ((clues & (1u << i)) && name != NULL) {
            jw_printf(w, first ? "" : ",");
            jw_str(w, name);
            first = false;
        }
    }
    jw_printf(w, "]");
}

int hg_json_hello(char *buf, size_t len, const char *source,
                  const char *platform, const char *timing)
{
    jw_t w = jw_begin(buf, len, 0, "hello");
    jw_printf(&w, ",\"source\":");
    jw_str(&w, source);
    jw_printf(&w, ",\"platform\":");
    jw_str(&w, platform);
    jw_printf(&w, ",\"timing\":");
    jw_str(&w, timing);
    jw_printf(&w, ",\"protocol\":1");
    return jw_end(&w);
}

static void state_car(jw_t *w, const hg_world_t *wd)
{
    const hg_sensors_t *s = &wd->sensors;
    jw_printf(w, ",\"speed\":%.1f,\"odo\":%.1f", (double)s->speed_kmh,
              s->odometer_m);
    jw_printf(w, ",\"lat\":%.6f,\"lon\":%.6f", s->lat, s->lon);
    jw_bool(w, "gps", s->gps_valid);
    jw_bool(w, "signal", s->signal_ok);
    jw_bool(w, "engine", s->engine_on);
    jw_printf(w, ",\"seats\":[%.0f,%.0f,%.0f,%.0f]", (double)s->seat_kg[0],
              (double)s->seat_kg[1], (double)s->seat_kg[2],
              (double)s->seat_kg[3]);
    jw_printf(w, ",\"doors\":[%d,%d,%d,%d]", s->door_open[0],
              s->door_open[1], s->door_open[2], s->door_open[3]);
    jw_bool(w, "boot", s->boot_person);
    jw_printf(w, ",\"rear_gap\":%.1f,\"people_out\":%u",
              (double)s->rear_gap_m, (unsigned)s->people_from_rear);
    jw_bool(w, "camera_blocked", s->cabin_camera_blocked);
}

static void state_guard(jw_t *w, const hg_world_t *wd)
{
    const hg_outputs_t *o = &wd->out;
    jw_printf(w, ",\"mode\":");
    jw_str(w, hg_mode_name(o->mode));
    jw_printf(w, ",\"reason\":");
    jw_str(w, hg_reason_name(o->reason));
    if (o->speed_cap_kmh < 0.0f) {
        jw_printf(w, ",\"cap\":null");
    } else {
        jw_printf(w, ",\"cap\":%.1f", (double)o->speed_cap_kmh);
    }
    jw_bool(w, "hazards", o->hazards);
    jw_bool(w, "horn", o->horn);
    jw_bool(w, "siren", o->siren);
    jw_bool(w, "unlocked", o->doors_unlocked);
    jw_bool(w, "rec_outside", o->rec_outside);
    jw_bool(w, "rec_cabin", o->rec_cabin);
    jw_bool(w, "rec_audio", o->rec_audio);
    jw_bool(w, "armed", o->armed);
    jw_bool(w, "lockout", o->engine_lockout);
    jw_printf(w, ",\"screen\":");
    jw_str(w, hg_screen_name(o->screen));
    jw_printf(w, ",\"screen_text\":");
    jw_str(w, hg_screen_text(o->screen));
    jw_printf(w, ",\"countdown\":%.1f", (double)o->countdown_ms / 1000.0);
    jw_printf(w, ",\"depart_m\":%.0f", o->departure_m);
    jw_bool(w, "owner_inside", o->possible_owner_inside);
    jw_bool(w, "duress", wd->guard.duress);
    jw_printf(w, ",\"queued\":%u", (unsigned)hg_alertq_count(&wd->queue));
    jw_printf(w, ",\"violations\":%u", (unsigned)wd->monitor.violations);
}

static void evidence_obj(jw_t *w, const hg_evidence_t *e)
{
    jw_printf(w, ",\"evidence\":{\"outside_people\":%u,\"outside_faces\":%u,"
              "\"masked\":%u,\"armed\":%u,\"cabin_faces\":%u,\"cabin_people\":%u,"
              "\"audio_s\":%u", (unsigned)e->outside_people,
              (unsigned)e->outside_faces, (unsigned)e->outside_masked,
              (unsigned)e->outside_armed,
              (unsigned)e->cabin_faces, (unsigned)e->cabin_people,
              (unsigned)(e->audio_ms / 1000u));
    jw_printf(w, ",\"plate\":");
    jw_str(w, e->plate);
    jw_printf(w, ",\"car_colour\":");
    jw_str(w, e->car_colour);
    jw_printf(w, ",\"clothing\":");
    jw_str(w, e->clothing);
    jw_printf(w, "}");
}

int hg_json_state(char *buf, size_t len, const hg_world_t *wd)
{
    jw_t w = jw_begin(buf, len, wd->guard.last_ms, "state");
    state_guard(&w, wd);
    state_car(&w, wd);
    jw_bool(&w, "evidence_ok", wd->out.evidence_enough);
    evidence_obj(&w, &wd->guard.evidence);
    return jw_end(&w);
}

/* The final announcement reads out the evidence (BUILD_BRIEF 8.3). */
static void announce_text(jw_t *w, const hg_world_t *wd, hg_announce_t a)
{
    char said[200];
    if (a != HG_ANNOUNCE_POLICE_COMING) {
        jw_str(w, hg_announce_text(a));
        return;
    }
    char text[512];
    hg_evidence_sentence(&wd->guard.evidence, said, sizeof(said));
    snprintf(text, sizeof(text),
             "This vehicle has been reported hijacked. Your faces and voices "
             "have been recorded: %s. This has been sent to the tracking "
             "company, the insurer and the police. Leave the vehicle now. "
             "You can hand yourselves in at the nearest police station.",
             said);
    jw_str(w, text);
}

int hg_json_event(char *buf, size_t len, const hg_world_t *wd,
                  const hg_event_t *ev)
{
    jw_t w = jw_begin(buf, len, wd->guard.last_ms, hg_event_name(ev->kind));
    switch (ev->kind) {
    case HG_EV_MODE:
        jw_printf(&w, ",\"from\":");
        jw_str(&w, hg_mode_name(ev->from));
        jw_printf(&w, ",\"to\":");
        jw_str(&w, hg_mode_name(ev->to));
        jw_printf(&w, ",\"reason\":");
        jw_str(&w, hg_reason_name(ev->reason));
        break;
    case HG_EV_ANNOUNCE:
        jw_printf(&w, ",\"id\":");
        jw_str(&w, hg_announce_name(ev->announce));
        jw_printf(&w, ",\"text\":");
        announce_text(&w, wd, ev->announce);
        break;
    case HG_EV_THUMB:
        jw_printf(&w, ",\"thumb\":");
        jw_str(&w, hg_thumb_name(ev->thumb));
        break;
    default:
        break;
    }
    return jw_end(&w);
}

static const char *status_name(hg_alert_status_t s)
{
    switch (s) {
    case HG_ALERT_STATUS_QUEUED:
        return "queued";
    case HG_ALERT_STATUS_FLUSHED:
        return "flushed";
    default:
        return "sent";
    }
}

int hg_json_alert(char *buf, size_t len, const hg_world_t *wd,
                  const hg_alert_report_t *a)
{
    jw_t w = jw_begin(buf, len, wd->guard.last_ms, "alert");
    jw_printf(&w, ",\"kind\":");
    jw_str(&w, hg_alert_name(a->alert.kind));
    jw_printf(&w, ",\"sev\":");
    jw_str(&w, hg_severity_name(a->alert.sev));
    jw_printf(&w, ",\"text\":");
    jw_str(&w, hg_alert_text(a->alert.kind));
    jw_dests(&w, a->alert.dest);
    jw_printf(&w, ",\"status\":");
    jw_str(&w, status_name(a->status));
    jw_printf(&w, ",\"raised\":%.2f", (double)a->alert.t_ms / 1000.0);
    if (a->alert.gps_valid) {
        jw_printf(&w, ",\"lat\":%.6f,\"lon\":%.6f", a->alert.lat,
                  a->alert.lon);
    }
    hg_alert_kind_t k = a->alert.kind;
    if (a->alert.clues != 0) {
        jw_why(&w, a->alert.clues);
    }
    if (k == HG_ALERT_INCIDENT_REPORT) {
        jw_printf(&w, ",\"channels\":[\"WhatsApp\",\"email\"]");
    }
    if (k == HG_ALERT_PRE_ALERT || k == HG_ALERT_HIJACK_CONFIRMED ||
        k == HG_ALERT_EVIDENCE_PACK || k == HG_ALERT_STOPPED ||
        k == HG_ALERT_INCIDENT_REPORT) {
        evidence_obj(&w, &wd->guard.evidence);
    }
    return jw_end(&w);
}

int hg_json_caption(char *buf, size_t len, uint64_t t_ms, const char *text)
{
    jw_t w = jw_begin(buf, len, t_ms, "caption");
    jw_printf(&w, ",\"text\":");
    jw_str(&w, text);
    return jw_end(&w);
}

int hg_json_violation(char *buf, size_t len, uint64_t t_ms, const char *why)
{
    jw_t w = jw_begin(buf, len, t_ms, "violation");
    jw_printf(&w, ",\"why\":");
    jw_str(&w, why);
    return jw_end(&w);
}

int hg_json_latency(char *buf, size_t len, uint64_t t_ms, const char *what,
                    double micros)
{
    jw_t w = jw_begin(buf, len, t_ms, "latency");
    jw_printf(&w, ",\"what\":");
    jw_str(&w, what);
    jw_printf(&w, ",\"us\":%.1f", micros);
    return jw_end(&w);
}
