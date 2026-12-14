/*
 * invariants.c - I am the safety monitor. I do not trust the guard: I
 * re-derive each promise from what I can see and count every breach.
 */
#include <stdio.h>
#include <string.h>

#include "invariants.h"
#include "threat.h"

#define EPS_KMH 0.01f

static const char *const NAMES[HG_INV_COUNT + 1] = {
    "?",
    "NO_KILL_AT_SPEED",
    "GENTLE_CAP",
    "NEVER_LOCK_IN",
    "PEOPLE_FIRST",
    "DISTANCE_FIRST",
    "NO_HIGHWAY_STOP",
    "SILENT_NEAR_OWNER",
    "DELIBERATE_SPRAY",
    "PANIC_IMMEDIATE",
    "POKER_FACE",
    "OWNER_OVERRIDE",
    "NO_AUTO_START",
    "PRE_ALERT_IMMEDIATE",
    "EVIDENCE_FIRST",
};

const char *hg_inv_name(int id)
{
    return (id > 0 && id <= HG_INV_COUNT) ? NAMES[id] : NAMES[0];
}

typedef struct {
    hg_monitor_t *m;
    char         *why;
    size_t        why_len;
    int           broken;
} ctx_t;

static void breach(ctx_t *c, int id, const char *detail)
{
    if (c->broken == 0 && c->why != NULL && c->why_len > 0) {
        snprintf(c->why, c->why_len, "%s: %s", hg_inv_name(id), detail);
    }
    c->broken++;
    c->m->violations++;
    c->m->per_rule[id]++;
}

static bool has_event(const hg_outputs_t *out, hg_event_kind_t kind)
{
    for (unsigned i = 0; i < out->n_events; i++) {
        if (out->events[i].kind == kind) {
            return true;
        }
    }
    return false;
}

static bool has_alert(const hg_outputs_t *out, hg_alert_kind_t kind)
{
    for (unsigned i = 0; i < out->n_events; i++) {
        if (out->events[i].kind == HG_EV_ALERT &&
            out->events[i].alert == kind) {
            return true;
        }
    }
    return false;
}

static bool entered(const hg_monitor_t *m, const hg_outputs_t *out,
                    hg_mode_t mode)
{
    return out->mode == mode && (!m->has_prev || m->prev_mode != mode);
}

static void check_kill(ctx_t *c, const hg_guard_t *g, const hg_sensors_t *s,
                       const hg_outputs_t *out)
{
    if (has_event(out, HG_EV_ENGINE_KILL) &&
        s->speed_kmh >= g->cfg->stop_speed_kmh) {
        breach(c, HG_INV_NO_KILL_AT_SPEED, "engine killed at speed");
    }
}

static void check_cap(ctx_t *c, const hg_guard_t *g, const hg_sensors_t *s,
                      const hg_outputs_t *out, uint32_t dt_ms)
{
    if (out->mode != HG_MODE_SAFE_STOP) {
        return;
    }
    float ref = s->speed_kmh;
    if (c->m->has_prev && c->m->prev_cap >= 0.0f && c->m->prev_cap < ref) {
        ref = c->m->prev_cap;
    }
    float floor = ref - g->cfg->stop_decel_kmh_s * ((float)dt_ms / 1000.0f);
    if (floor > 0.0f && out->speed_cap_kmh < floor - EPS_KMH) {
        breach(c, HG_INV_GENTLE_CAP, "speed cap dropped too fast");
    }
}

static void check_doors(ctx_t *c, const hg_outputs_t *out)
{
    if (out->mode == HG_MODE_IMMOBILISED && !out->doors_unlocked) {
        breach(c, HG_INV_NEVER_LOCK_IN, "stopped with doors not unlocked");
    }
}

static void check_people(ctx_t *c, const hg_guard_t *g,
                         const hg_outputs_t *out)
{
    bool stopping = out->mode == HG_MODE_CHALLENGE ||
                    out->mode == HG_MODE_SAFE_STOP;
    if (stopping && (out->possible_owner_inside || g->duress)) {
        breach(c, HG_INV_PEOPLE_FIRST, "stopping with the owner maybe inside");
    }
}

static void check_distance(ctx_t *c, const hg_guard_t *g,
                           const hg_outputs_t *out)
{
    double need = (double)g->cfg->departure_dist_m;
    bool challenge = entered(c->m, out, HG_MODE_CHALLENGE);
    bool off_near = entered(c->m, out, HG_MODE_IMMOBILISED) &&
                    out->reason == HG_REASON_ENGINE_OFF &&
                    c->m->prev_mode == HG_MODE_SUSPECT;
    if ((challenge || off_near) && out->departure_m < need) {
        breach(c, HG_INV_DISTANCE_FIRST, "acted too close to the owner");
    }
}

static void check_highway(ctx_t *c, const hg_guard_t *g, const hg_sensors_t *s,
                          const hg_outputs_t *out)
{
    if (entered(c->m, out, HG_MODE_SAFE_STOP) &&
        s->speed_kmh > g->cfg->stop_start_max_kmh) {
        breach(c, HG_INV_NO_HIGHWAY_STOP, "safe stop started too fast");
    }
}

static void check_siren(ctx_t *c, const hg_guard_t *g, const hg_sensors_t *s,
                        const hg_outputs_t *out)
{
    bool noise = out->siren || out->horn;
    if (!noise) {
        return;
    }
    if (out->mode != HG_MODE_IMMOBILISED) {
        breach(c, HG_INV_SILENT_NEAR_OWNER, "siren/horn before the car stopped");
    } else if (hg_profile_is_owner(&g->profiles, s->seat_kg[HG_SEAT_DRIVER])) {
        breach(c, HG_INV_SILENT_NEAR_OWNER, "siren with the owner in the seat");
    }
}

static void track_panic(hg_monitor_t *m, const hg_inputs_t *in, uint64_t now)
{
    if (in->panic_down && !m->panic_down) {
        m->panic_down = true;
        m->panic_down_at = now;
        m->sprayed_this_hold = false;
    }
}

static void check_spray(ctx_t *c, const hg_guard_t *g, const hg_inputs_t *in,
                        const hg_outputs_t *out, uint64_t now)
{
    if (has_event(out, HG_EV_SPRAY)) {
        bool held = c->m->panic_down &&
                    now - c->m->panic_down_at >= g->cfg->spray_hold_ms;
        if (!held || c->m->sprayed_this_hold) {
            breach(c, HG_INV_DELIBERATE_SPRAY, "spray without a 2 s hold");
        }
        c->m->sprayed_this_hold = true;
    }
    if (in->panic_up) {
        c->m->panic_down = false;
        c->m->sprayed_this_hold = false;
    }
}

static void check_panic(ctx_t *c, const hg_inputs_t *in, bool was_down,
                        const hg_outputs_t *out)
{
    if (in->panic_down && !was_down && !has_alert(out, HG_ALERT_PANIC)) {
        breach(c, HG_INV_PANIC_IMMEDIATE, "panic alert not raised at once");
    }
}

static void check_screen(ctx_t *c, const hg_outputs_t *out)
{
    bool covert = out->mode == HG_MODE_SUSPECT ||
                  out->mode == HG_MODE_TRACK_ONLY;
    bool innocent = out->screen == HG_SCREEN_HOME ||
                    out->screen == HG_SCREEN_CONFIRMED ||
                    out->screen == HG_SCREEN_CHECK_TOUCH;
    if (covert && !innocent) {
        breach(c, HG_INV_POKER_FACE, "screen revealed the suspicion");
    }
}

static void check_owner(ctx_t *c, const hg_inputs_t *in,
                        const hg_outputs_t *out)
{
    if (in->thumb != HG_THUMB_OWNER || !c->m->has_prev) {
        return;
    }
    hg_mode_t p = c->m->prev_mode;
    bool alarm = p == HG_MODE_CHECK_TOUCH || p == HG_MODE_SUSPECT ||
                 p == HG_MODE_TRACK_ONLY || p == HG_MODE_CHALLENGE ||
                 p == HG_MODE_SAFE_STOP || p == HG_MODE_IMMOBILISED;
    bool calm = (out->mode == HG_MODE_NORMAL || out->mode == HG_MODE_PARKED) &&
                out->speed_cap_kmh < 0.0f;
    if (alarm && !calm) {
        breach(c, HG_INV_OWNER_OVERRIDE, "owner's thumb did not stand down");
    }
}

static void check_autostart(ctx_t *c, const hg_inputs_t *in,
                            const hg_outputs_t *out)
{
    if (has_event(out, HG_EV_ENGINE_START) && in->thumb == HG_THUMB_NONE) {
        breach(c, HG_INV_NO_AUTO_START, "engine started without a touch");
    }
}

/*
 * No single clue decides; clues together never wait. I keep my own record
 * of box-in warnings and read balaclavas and weapons from the sensors.
 */
static void check_pre_alert(ctx_t *c, const hg_guard_t *g,
                            const hg_sensors_t *s, const hg_outputs_t *out,
                            uint64_t now)
{
    hg_monitor_t *m = c->m;
    if (has_event(out, HG_EV_BOXIN_WARNING)) {
        m->boxin_seen = true;
        m->boxin_seen_at = now;
    }
    bool boxin = m->boxin_seen &&
                 now - m->boxin_seen_at <= g->cfg->armed_window_ms;
    uint8_t vision = hg_threat_vision_clues(boxin, s);
    bool threat = hg_threat_possible(vision);
    bool calm = !m->has_prev || m->prev_mode == HG_MODE_PARKED ||
                m->prev_mode == HG_MODE_NORMAL ||
                m->prev_mode == HG_MODE_CHECK_TOUCH;
    bool pre = has_alert(out, HG_ALERT_PRE_ALERT);
    if (threat && !m->threat_prev && calm && !pre) {
        breach(c, HG_INV_PRE_ALERT_IMMEDIATE,
               "clues added up without a pre-alert");
    }
    if (pre && !threat) {
        breach(c, HG_INV_PRE_ALERT_IMMEDIATE, "pre-alert on a single clue");
    }
    m->threat_prev = threat;
}

static void check_evidence_first(ctx_t *c, const hg_outputs_t *out)
{
    if (!entered(c->m, out, HG_MODE_SAFE_STOP)) {
        return;
    }
    for (unsigned i = 0; i < out->n_events; i++) {
        const hg_event_t *ev = &out->events[i];
        if (ev->kind == HG_EV_ALERT && ev->alert == HG_ALERT_EVIDENCE_PACK) {
            return; /* sent before the mode change in the same tick */
        }
        if (ev->kind == HG_EV_MODE && ev->to == HG_MODE_SAFE_STOP) {
            break;
        }
    }
    breach(c, HG_INV_EVIDENCE_FIRST, "slowing before the evidence went out");
}

void hg_monitor_init(hg_monitor_t *m)
{
    memset(m, 0, sizeof(*m));
}

int hg_monitor_check(hg_monitor_t *m, const hg_guard_t *g,
                     const hg_sensors_t *s, const hg_inputs_t *in,
                     const hg_outputs_t *out, uint32_t dt_ms,
                     char *why, size_t why_len)
{
    ctx_t c = {m, why, why_len, 0};
    uint64_t now = g->last_ms;
    bool was_down = m->panic_down;
    if (why != NULL && why_len > 0) {
        why[0] = '\0';
    }
    track_panic(m, in, now);

    check_kill(&c, g, s, out);
    check_cap(&c, g, s, out, dt_ms);
    check_doors(&c, out);
    check_people(&c, g, out);
    check_distance(&c, g, out);
    check_highway(&c, g, s, out);
    check_siren(&c, g, s, out);
    check_spray(&c, g, in, out, now);
    check_panic(&c, in, was_down, out);
    check_screen(&c, out);
    check_owner(&c, in, out);
    check_autostart(&c, in, out);
    check_pre_alert(&c, g, s, out, now);
    check_evidence_first(&c, out);

    m->has_prev = true;
    m->prev_mode = out->mode;
    m->prev_cap = out->speed_cap_kmh;
    return c.broken;
}
