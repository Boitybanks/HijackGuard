/*
 * guard.c - I am HijackGuard's judgement.
 *
 * Every 50 ms I look at the car and decide: who is in charge of it right
 * now, and is it safe to do anything about it? My promises are in
 * BUILD_BRIEF section 14 and are re-checked every tick by invariants.c:
 *   - No single clue decides. A box-in, balaclavas and a weapon: two or
 *     more together are "possible hijacking in progress" (silent
 *     pre-alert, recording, trap armed). One alone only warns and records.
 *   - Every new driver gets the same routine "Touch to continue". A wrong
 *     fingerprint on top of the clues confirms the hijack.
 *   - I never stop a car while its owner or family might be inside.
 *   - I never act until the car is far from where the owner was left,
 *     and I gather evidence and send it BEFORE I slow the car.
 *   - I never cut power at speed, never jerk, never lock anyone in, and
 *     never make a sound while the owner could be standing next to the car.
 *   - I never tell the hijacker anything until the car has stopped.
 */
#include <string.h>

#include "guard.h"
#include "threat.h"

#define DEST_RESPONDERS (HG_DEST_CONTACTS | HG_DEST_TRACKER | \
                         HG_DEST_INSURER | HG_DEST_POLICE)

/* ---------------------------------------------------------------------- */
/* Small helpers                                                          */
/* ---------------------------------------------------------------------- */

static void emit(hg_outputs_t *out, hg_event_t ev)
{
    if (out->n_events >= HG_MAX_EVENTS) {
        out->events_dropped++;
        return;
    }
    out->events[out->n_events++] = ev;
}

static hg_event_t blank_event(hg_event_kind_t kind)
{
    hg_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = kind;
    return ev;
}

static void emit_simple(hg_outputs_t *out, hg_event_kind_t kind)
{
    emit(out, blank_event(kind));
}

static void emit_alert(hg_guard_t *g, hg_outputs_t *out, hg_alert_kind_t kind,
                       hg_severity_t sev, uint8_t dest)
{
    hg_event_t ev = blank_event(HG_EV_ALERT);
    ev.alert = kind;
    ev.sev = sev;
    ev.dest = dest;
    ev.clues = g->clues;
    emit(out, ev);
    if (kind != HG_ALERT_START_REFUSED && kind != HG_ALERT_ALL_CLEAR &&
        kind != HG_ALERT_STAND_DOWN) {
        g->alerted = true;
    }
}

static void emit_announce(hg_outputs_t *out, hg_announce_t a)
{
    hg_event_t ev = blank_event(HG_EV_ANNOUNCE);
    ev.announce = a;
    emit(out, ev);
}

static void set_mode(hg_guard_t *g, hg_mode_t to, hg_reason_t why,
                     uint64_t now, hg_outputs_t *out)
{
    if (g->mode == to && g->reason == why) {
        return;
    }
    hg_event_t ev = blank_event(HG_EV_MODE);
    ev.from = g->mode;
    ev.to = to;
    ev.reason = why;
    emit(out, ev);
    g->mode = to;
    g->reason = why;
    g->mode_since = now;
}

static void flash(hg_guard_t *g, hg_screen_t screen, uint64_t now)
{
    g->flash = screen;
    g->flash_until = now + g->cfg->flash_ms;
}

static void record_everything(hg_guard_t *g, hg_outputs_t *out)
{
    if (!g->rec_outside || !g->rec_cabin || !g->rec_audio) {
        emit_simple(out, HG_EV_RECORD_START);
    }
    g->rec_outside = true;
    g->rec_cabin = true;
    g->rec_audio = true;
}

static void stop_recording(hg_guard_t *g)
{
    g->rec_outside = false;
    g->rec_cabin = false;
    g->rec_audio = false;
}

static bool is_valid_driver(hg_thumb_t t)
{
    return t == HG_THUMB_OWNER || t == HG_THUMB_FAMILY || t == HG_THUMB_GUEST;
}

static bool is_stranger(hg_thumb_t t)
{
    return t == HG_THUMB_UNKNOWN || t == HG_THUMB_GUEST_EXPIRED;
}

static bool is_hijack_mode(hg_mode_t m)
{
    return m == HG_MODE_SUSPECT || m == HG_MODE_TRACK_ONLY ||
           m == HG_MODE_CHALLENGE || m == HG_MODE_SAFE_STOP ||
           m == HG_MODE_IMMOBILISED;
}

static bool can_stop_mode(hg_mode_t m)
{
    return m == HG_MODE_SUSPECT || m == HG_MODE_CHALLENGE ||
           m == HG_MODE_SAFE_STOP;
}

static double departure(const hg_guard_t *g, const hg_sensors_t *s)
{
    return hg_departure_m(&g->owner_spot, s);
}

static bool far_enough(const hg_guard_t *g, const hg_sensors_t *s)
{
    return departure(g, s) >= (double)g->cfg->departure_dist_m;
}

static bool possible_owner(const hg_guard_t *g, const hg_sensors_t *s)
{
    return hg_occ_possible_owner_inside(&g->occ, s, &g->profiles);
}

static bool armed_now(const hg_guard_t *g, uint64_t now)
{
    return g->armed && now - g->armed_at <= g->cfg->armed_window_ms;
}

/* ---------------------------------------------------------------------- */
/* Transitions                                                            */
/* ---------------------------------------------------------------------- */

static void become_verified(hg_guard_t *g, hg_mode_t to, hg_reason_t why,
                            uint64_t now, hg_outputs_t *out)
{
    hg_occ_mark_verified(&g->occ);
    g->clues = 0;
    g->driver_left = false;
    g->owner_spot.set = false;
    g->covert_prompt = false;
    set_mode(g, to, why, now, out);
}

/* The owner (or a registered driver) proved who they are: stand down. */
static void stand_down(hg_guard_t *g, const hg_sensors_t *s,
                       hg_reason_t why, uint64_t now, hg_outputs_t *out)
{
    bool was_alarmed = g->alerted;
    g->duress = false;
    g->definite = false;
    g->armed = false;
    g->challenge_failed = false;
    g->kill_sent = false;
    stop_recording(g);
    hg_panic_clear(&g->panic);
    hg_evidence_init(&g->evidence);
    hg_mode_t to = s->engine_on ? HG_MODE_NORMAL : HG_MODE_PARKED;
    become_verified(g, to, why, now, out);
    flash(g, HG_SCREEN_CONFIRMED, now);
    if (was_alarmed) {
        emit_alert(g, out, HG_ALERT_ALL_CLEAR, HG_SEV_INFO, HG_DEST_EVERYONE);
    }
    g->alerted = false;
}

static void go_track_only(hg_guard_t *g, hg_reason_t why, uint64_t now,
                          hg_outputs_t *out)
{
    if (g->mode == HG_MODE_TRACK_ONLY && g->reason == why) {
        return;
    }
    set_mode(g, HG_MODE_TRACK_ONLY, why, now, out);
    g->challenge_failed = false;
    g->occupants_clear = false;
    emit_simple(out, HG_EV_PHOTO);
    hg_alert_kind_t kind = (why == HG_REASON_DURESS) ? HG_ALERT_DURESS
                                                     : HG_ALERT_POSSIBLE_KIDNAP;
    emit_alert(g, out, kind, HG_SEV_CRITICAL,
               HG_DEST_CONTACTS | HG_DEST_TRACKER | HG_DEST_POLICE);
}

static void use_duress(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                       hg_outputs_t *out)
{
    g->duress = true;
    g->armed = false;
    if (!g->owner_spot.set) {
        g->owner_spot = hg_anchor_here(s);
    }
    g->suspect_since = now;
    record_everything(g, out);
    flash(g, HG_SCREEN_CONFIRMED, now);
    go_track_only(g, HG_REASON_DURESS, now, out);
}

/*
 * No verified driver. The car keeps driving normally (so the hijacker
 * leaves the owner), while I alert silently, record, and start the
 * departure and evidence clocks. "prompt" keeps "Touch to continue" on
 * the screen so the hijacker sees nothing unusual.
 */
static void enter_suspect(hg_guard_t *g, const hg_sensors_t *s,
                          hg_reason_t why, bool prompt, uint64_t now,
                          hg_outputs_t *out)
{
    g->driver_left = false;
    g->armed = false;
    g->suspect_since = now;
    g->challenge_failed = false;
    g->definite = (why != HG_REASON_VERIFY_TIMEOUT);
    g->covert_prompt = prompt;
    g->prompt_until = now + g->cfg->verify_window_ms;
    if (!g->owner_spot.set) {
        g->owner_spot = hg_anchor_here(s);
    }
    record_everything(g, out);
    if (possible_owner(g, s)) {
        go_track_only(g, HG_REASON_POSSIBLE_OWNER, now, out);
        return;
    }
    set_mode(g, HG_MODE_SUSPECT, why, now, out);
    emit_simple(out, HG_EV_PHOTO);
    if (g->definite) {
        emit_alert(g, out, HG_ALERT_HIJACK_CONFIRMED, HG_SEV_CRITICAL,
                   DEST_RESPONDERS);
    } else {
        emit_alert(g, out, HG_ALERT_UNVERIFIED_DRIVER, HG_SEV_WARN,
                   HG_DEST_OWNER_APP | HG_DEST_CONTACTS | HG_DEST_TRACKER);
    }
}

static void immobilise(hg_guard_t *g, hg_reason_t why, uint64_t now,
                       hg_outputs_t *out)
{
    set_mode(g, HG_MODE_IMMOBILISED, why, now, out);
    g->immobilised_at = now;
    g->kill_sent = false;
    g->flash_until = 0; /* drop any stale "safe trip" message */
    emit_simple(out, HG_EV_PHOTO);
    emit_alert(g, out, HG_ALERT_STOPPED, HG_SEV_CRITICAL, DEST_RESPONDERS);
    emit_announce(out, HG_ANNOUNCE_POLICE_COMING);
    /* The whole story, for the victim to take to the police and for the
     * insurer and tracker: sent by WhatsApp and email. */
    emit_alert(g, out, HG_ALERT_INCIDENT_REPORT, HG_SEV_INFO,
               HG_DEST_OWNER_APP | HG_DEST_INSURER | HG_DEST_TRACKER);
}

/* Evidence first: the full pack goes out, THEN the car slows down. */
static void begin_safe_stop(hg_guard_t *g, const hg_sensors_t *s,
                            hg_reason_t why, uint64_t now, hg_outputs_t *out)
{
    emit_alert(g, out, HG_ALERT_EVIDENCE_PACK, HG_SEV_CRITICAL,
               DEST_RESPONDERS);
    hg_ss_begin(&g->ss, s->speed_kmh);
    set_mode(g, HG_MODE_SAFE_STOP, why, now, out);
    emit_alert(g, out, HG_ALERT_STOPPING, HG_SEV_CRITICAL, DEST_RESPONDERS);
    emit_announce(out, HG_ANNOUNCE_STOPPING);
}

static void begin_challenge(hg_guard_t *g, uint64_t now, hg_outputs_t *out)
{
    g->challenge_deadline = now + g->cfg->challenge_ms;
    g->challenge_failed = false;
    set_mode(g, HG_MODE_CHALLENGE, HG_REASON_DEPARTED, now, out);
    emit_simple(out, HG_EV_PHOTO); /* the face at the screen */
}

/*
 * Ready to stop? Clear faces + enough talk + the report delivered; or,
 * if they covered the camera or jammed the signal, after a set time.
 */
static bool evidence_ready(const hg_guard_t *g, const hg_sensors_t *s,
                           uint64_t now, hg_reason_t *why)
{
    if (hg_evidence_enough(&g->evidence, g->cfg) && s->report_ack) {
        *why = HG_REASON_EVIDENCE_READY;
        return true;
    }
    if (now - g->suspect_since >= g->cfg->evidence_max_ms) {
        *why = HG_REASON_EVIDENCE_TIMEOUT;
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------- */
/* Thumbs on the start button                                             */
/* ---------------------------------------------------------------------- */

static void thumb_parked(hg_guard_t *g, const hg_sensors_t *s, hg_thumb_t t,
                         uint64_t now, hg_outputs_t *out)
{
    if (is_valid_driver(t)) {
        if (t == HG_THUMB_OWNER) {
            hg_panic_clear(&g->panic);
        }
        g->duress = false;
        emit_simple(out, HG_EV_ENGINE_START);
        become_verified(g, HG_MODE_NORMAL, HG_REASON_VERIFIED_START, now, out);
        return;
    }
    if (t == HG_THUMB_DURESS) {
        emit_simple(out, HG_EV_ENGINE_START);
        use_duress(g, s, now, out);
        return;
    }
    emit_simple(out, HG_EV_START_REFUSED);
    emit_simple(out, HG_EV_PHOTO);
    emit_alert(g, out, HG_ALERT_START_REFUSED, HG_SEV_INFO, HG_DEST_OWNER_APP);
    flash(g, HG_SCREEN_START_REFUSED, now);
}

static void thumb_normal(hg_guard_t *g, const hg_sensors_t *s, hg_thumb_t t,
                         uint64_t now, hg_outputs_t *out)
{
    if (t == HG_THUMB_DURESS) {
        use_duress(g, s, now, out);
        return;
    }
    /* The owner's own thumb is "I'm safe": it ends a panic or a
     * pre-alert and tells everyone who was alerted. */
    if (t == HG_THUMB_OWNER && (g->panic.latched || g->alerted)) {
        stand_down(g, s, HG_REASON_OWNER_CANCEL, now, out);
        return;
    }
    if (!g->driver_left) {
        if (is_valid_driver(t)) {
            flash(g, HG_SCREEN_CONFIRMED, now);
        }
        return;
    }
    /* Driver seat was emptied: this touch decides who is driving now. */
    if (is_valid_driver(t)) {
        become_verified(g, HG_MODE_NORMAL, HG_REASON_DRIVER_VERIFIED, now, out);
        flash(g, HG_SCREEN_CONFIRMED, now);
    } else if (is_stranger(t)) {
        flash(g, HG_SCREEN_CONFIRMED, now); /* poker face */
        g->clues |= HG_CLUE_WRONG_THUMB;
        enter_suspect(g, s, HG_REASON_UNKNOWN_THUMB, false, now, out);
    }
}

static void thumb_check_touch(hg_guard_t *g, const hg_sensors_t *s,
                              hg_thumb_t t, uint64_t now, hg_outputs_t *out)
{
    if (is_valid_driver(t)) {
        become_verified(g, HG_MODE_NORMAL, HG_REASON_DRIVER_VERIFIED, now, out);
        flash(g, HG_SCREEN_CONFIRMED, now);
    } else if (t == HG_THUMB_DURESS) {
        use_duress(g, s, now, out);
    } else if (is_stranger(t)) {
        /* The definite trigger: a stranger touched start. Look normal. */
        flash(g, HG_SCREEN_CONFIRMED, now);
        g->clues |= HG_CLUE_WRONG_THUMB;
        enter_suspect(g, s, HG_REASON_UNKNOWN_THUMB, false, now, out);
    }
}

static void thumb_hijack(hg_guard_t *g, const hg_sensors_t *s, hg_thumb_t t,
                         uint64_t now, hg_outputs_t *out)
{
    bool cancels = (g->mode == HG_MODE_TRACK_ONLY) ? (t == HG_THUMB_OWNER)
                                                   : is_valid_driver(t);
    if (cancels) {
        stand_down(g, s, HG_REASON_OWNER_CANCEL, now, out);
        return;
    }
    if (t == HG_THUMB_DURESS) {
        use_duress(g, s, now, out);
        return;
    }
    if (!is_stranger(t)) {
        return;
    }
    if (g->mode == HG_MODE_CHALLENGE) {
        g->challenge_failed = true;
        return;
    }
    g->definite = true;     /* a wrong thumb removes all doubt */
    g->clues |= HG_CLUE_WRONG_THUMB;
    g->covert_prompt = false;
    /* Never strand the hijacker near the owner (or with a hostage). */
    bool may_restart = (g->mode == HG_MODE_TRACK_ONLY) ||
                       (g->mode == HG_MODE_SUSPECT && !far_enough(g, s));
    if (!s->engine_on && may_restart) {
        emit_simple(out, HG_EV_ENGINE_START);
    }
    flash(g, HG_SCREEN_CONFIRMED, now);
}

static void thumb_immobilised(hg_guard_t *g, const hg_sensors_t *s,
                              hg_thumb_t t, uint64_t now, hg_outputs_t *out)
{
    if (t == HG_THUMB_OWNER) {
        stand_down(g, s, HG_REASON_OWNER_CANCEL, now, out);
        return;
    }
    emit_simple(out, HG_EV_START_REFUSED);
    emit_simple(out, HG_EV_PHOTO);
    flash(g, HG_SCREEN_START_REFUSED, now);
}

static void on_thumb(hg_guard_t *g, const hg_sensors_t *s, hg_thumb_t t,
                     uint64_t now, hg_outputs_t *out)
{
    if (t == HG_THUMB_NONE) {
        return;
    }
    hg_event_t ev = blank_event(HG_EV_THUMB);
    ev.thumb = t;
    emit(out, ev);

    switch (g->mode) {
    case HG_MODE_PARKED:
        thumb_parked(g, s, t, now, out);
        break;
    case HG_MODE_NORMAL:
        thumb_normal(g, s, t, now, out);
        break;
    case HG_MODE_CHECK_TOUCH:
        thumb_check_touch(g, s, t, now, out);
        break;
    case HG_MODE_IMMOBILISED:
        thumb_immobilised(g, s, t, now, out);
        break;
    default:
        thumb_hijack(g, s, t, now, out);
        break;
    }
}

static void on_backup_unlock(hg_guard_t *g, const hg_sensors_t *s,
                             uint64_t now, hg_outputs_t *out)
{
    /* A PIN can be forced out of someone, so it only releases a car that is
     * already stopped. It never cancels tracking of a moving car. */
    if (g->mode == HG_MODE_IMMOBILISED) {
        stand_down(g, s, HG_REASON_BACKUP_UNLOCK, now, out);
    }
}

/* ---------------------------------------------------------------------- */
/* Box-in, seats, panic, engine                                           */
/* ---------------------------------------------------------------------- */

/*
 * A box-in on its own is one clue: warn the owner and start recording,
 * quietly. Nobody outside is told yet.
 */
static void on_boxin(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                     hg_outputs_t *out)
{
    if (!hg_boxin_step(&g->boxin, s, now, g->cfg)) {
        return;
    }
    emit_simple(out, HG_EV_BOXIN_WARNING);
    emit_announce(out, HG_ANNOUNCE_THREAT_BEHIND);
    record_everything(g, out);
}

/*
 * Clues together: a box-in, balaclavas, a weapon. Two or more at once is
 * "possible hijacking in progress": a silent pre-alert with the reasons,
 * everything recording, and the trap armed. The driver sees nothing new.
 */
static void on_threat(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                      hg_outputs_t *out)
{
    uint8_t vision = hg_threat_vision_clues(
        hg_boxin_recent(&g->boxin, now, g->cfg), s);
    g->clues |= vision; /* every clue seen joins the WHY, even a late one */
    if (!hg_threat_possible(vision)) {
        g->threat_reported = false;
        return;
    }
    if (g->threat_reported) {
        return;
    }
    if (g->mode != HG_MODE_NORMAL && g->mode != HG_MODE_CHECK_TOUCH &&
        g->mode != HG_MODE_PARKED) {
        return; /* already in hijack mode: the clues just join the report */
    }
    g->threat_reported = true;
    record_everything(g, out);
    emit_alert(g, out, HG_ALERT_PRE_ALERT, HG_SEV_WARN, DEST_RESPONDERS);
    g->armed = true;
    g->armed_at = now;
}

/* The owner drove away from the box-in: false alarm, everyone stands down. */
static void check_stand_down(hg_guard_t *g, const hg_sensors_t *s,
                             uint64_t now, hg_outputs_t *out)
{
    if (!g->armed) {
        return;
    }
    if (now - g->armed_at > g->cfg->armed_window_ms) {
        g->armed = false; /* the trap expires quietly */
        return;
    }
    bool owner_drove_off = g->mode == HG_MODE_NORMAL && !g->driver_left &&
                           s->speed_kmh > g->cfg->standdown_kmh;
    if (!owner_drove_off) {
        return;
    }
    g->armed = false;
    emit_alert(g, out, HG_ALERT_STAND_DOWN, HG_SEV_INFO, DEST_RESPONDERS);
    if (!g->panic.latched) {
        stop_recording(g);
        g->alerted = false;
    }
}

static void on_driver_left(hg_guard_t *g, const hg_sensors_t *s)
{
    if (!s->engine_on) {
        return;
    }
    if (g->mode != HG_MODE_NORMAL && g->mode != HG_MODE_CHECK_TOUCH) {
        return;
    }
    g->driver_left = true;
    if (!g->owner_spot.set) {
        g->owner_spot = hg_anchor_here(s);
    }
}

static void on_driver_sat(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                          hg_outputs_t *out)
{
    if (!g->driver_left) {
        return;
    }
    if (g->mode != HG_MODE_NORMAL && g->mode != HG_MODE_CHECK_TOUCH) {
        return;
    }
    /* A weight the car doesn't know is a clue, never a verdict: after a
     * drag-out there may be four men in the car. Every new driver gets the
     * same routine "Touch to continue", so the check gives nothing away. */
    if (!hg_profile_matches(&g->profiles, s->seat_kg[HG_SEAT_DRIVER])) {
        g->clues |= HG_CLUE_NEW_WEIGHT;
    }
    g->verify_deadline = now + g->cfg->verify_window_ms;
    set_mode(g, HG_MODE_CHECK_TOUCH, HG_REASON_SEAT_CHANGE, now, out);
}

static void on_seats(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                     hg_outputs_t *out)
{
    hg_occ_edges_t e = hg_occ_update(&g->occ, s->seat_kg, now,
                                     g->cfg->seat_debounce_ms);
    uint32_t driver = 1u << HG_SEAT_DRIVER;
    if (e.became_empty & driver) {
        on_driver_left(g, s);
    }
    if (e.became_occupied & driver) {
        on_driver_sat(g, s, now, out);
    }
}

static void on_panic(hg_guard_t *g, const hg_sensors_t *s,
                     const hg_inputs_t *in, uint64_t now, hg_outputs_t *out)
{
    hg_panic_result_t r = hg_panic_step(&g->panic, in->panic_down,
                                        in->panic_up, s, now, g->cfg);
    if (r.pressed) {
        g->clues |= HG_CLUE_PANIC;
        emit_alert(g, out, HG_ALERT_PANIC, HG_SEV_CRITICAL,
                   HG_DEST_CONTACTS | HG_DEST_TRACKER | HG_DEST_POLICE);
        emit_simple(out, HG_EV_PHOTO);
        record_everything(g, out);
    }
    if (r.spray) {
        emit_simple(out, HG_EV_SPRAY);
    }
}

static void on_engine_off(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                          hg_outputs_t *out)
{
    bool fell = g->engine_was_on && !s->engine_on;
    g->engine_was_on = s->engine_on;
    if (!fell) {
        return;
    }
    switch (g->mode) {
    case HG_MODE_NORMAL:
    case HG_MODE_CHECK_TOUCH:
        g->driver_left = false;
        g->owner_spot.set = false;
        set_mode(g, HG_MODE_PARKED, HG_REASON_PARKED, now, out);
        break;
    case HG_MODE_SUSPECT:
        if (far_enough(g, s)) {
            immobilise(g, HG_REASON_ENGINE_OFF, now, out);
        }
        break;
    case HG_MODE_CHALLENGE:
    case HG_MODE_SAFE_STOP:
        immobilise(g, HG_REASON_ENGINE_OFF, now, out);
        break;
    default:
        break; /* TRACK_ONLY keeps tracking; IMMOBILISED stays put */
    }
}

/* ---------------------------------------------------------------------- */
/* Per-mode progress                                                      */
/* ---------------------------------------------------------------------- */

static void progress_check_touch(hg_guard_t *g, const hg_sensors_t *s,
                                 uint64_t now, hg_outputs_t *out)
{
    /* Only time out while someone is actually sitting there. */
    if (!hg_occ_driver_present(&g->occ) || now < g->verify_deadline) {
        return;
    }
    /* Ignoring the check after a panic press or a possible hijack is not
     * forgetfulness: the hijack is confirmed. Otherwise it is a hunch. */
    if (g->panic.latched) {
        enter_suspect(g, s, HG_REASON_PANIC, true, now, out);
    } else if (armed_now(g, now)) {
        enter_suspect(g, s, HG_REASON_ARMED_TRAP, true, now, out);
    } else {
        enter_suspect(g, s, HG_REASON_VERIFY_TIMEOUT, false, now, out);
    }
}

static bool may_act(const hg_guard_t *g, const hg_sensors_t *s, uint64_t now)
{
    return now - g->suspect_since >= g->cfg->departure_min_ms &&
           far_enough(g, s) &&
           s->speed_kmh <= g->cfg->stop_start_max_kmh;
}

static void progress_suspect(hg_guard_t *g, const hg_sensors_t *s,
                             uint64_t now, hg_outputs_t *out)
{
    if (!may_act(g, s, now)) {
        return;
    }
    if (!g->definite) {
        begin_challenge(g, now, out); /* a hunch: ask before acting */
        return;
    }
    hg_reason_t why;
    if (evidence_ready(g, s, now, &why)) {
        begin_safe_stop(g, s, why, now, out);
    }
}

static void progress_track_only(hg_guard_t *g, const hg_sensors_t *s,
                                uint64_t now, hg_outputs_t *out)
{
    if (g->duress) {
        return; /* only the owner's real thumb ends a duress */
    }
    if (possible_owner(g, s)) {
        g->occupants_clear = false;
        return;
    }
    if (!g->occupants_clear) {
        g->occupants_clear = true;
        g->occupants_clear_since = now;
        return;
    }
    if (now - g->occupants_clear_since < g->cfg->occupant_clear_ms) {
        return;
    }
    /* The possible owner was let out. Distance is now measured from here. */
    g->owner_spot = hg_anchor_here(s);
    enter_suspect(g, s, HG_REASON_OCCUPANTS_LEFT, false, now, out);
}

static void progress_challenge(hg_guard_t *g, const hg_sensors_t *s,
                               uint64_t now, hg_outputs_t *out)
{
    if (now >= g->challenge_deadline) {
        g->challenge_failed = true;
    }
    if (!g->challenge_failed) {
        return;
    }
    /* Never begin a stop at highway speed: wait for the car to slow. */
    hg_reason_t why;
    if (s->speed_kmh <= g->cfg->stop_start_max_kmh &&
        evidence_ready(g, s, now, &why)) {
        begin_safe_stop(g, s, HG_REASON_CHALLENGE_FAILED, now, out);
    }
}

static void progress_safe_stop(hg_guard_t *g, const hg_sensors_t *s,
                               uint32_t dt_ms, uint64_t now, hg_outputs_t *out)
{
    if (hg_ss_step(&g->ss, s->speed_kmh, dt_ms, now, g->cfg)) {
        immobilise(g, HG_REASON_STOPPED, now, out);
    }
}

static void progress_immobilised(hg_guard_t *g, const hg_sensors_t *s,
                                 hg_outputs_t *out)
{
    if (!s->engine_on) {
        g->kill_sent = false;
        return;
    }
    if (!g->kill_sent && s->speed_kmh < g->cfg->stop_speed_kmh) {
        emit_simple(out, HG_EV_ENGINE_KILL);
        g->kill_sent = true;
    }
}

static void people_first(hg_guard_t *g, const hg_sensors_t *s, uint64_t now,
                         hg_outputs_t *out)
{
    if (can_stop_mode(g->mode) && possible_owner(g, s)) {
        go_track_only(g, HG_REASON_POSSIBLE_OWNER, now, out);
    }
}

static void progress(hg_guard_t *g, const hg_sensors_t *s, uint32_t dt_ms,
                     uint64_t now, hg_outputs_t *out)
{
    people_first(g, s, now, out);
    switch (g->mode) {
    case HG_MODE_NORMAL:
        check_stand_down(g, s, now, out);
        break;
    case HG_MODE_CHECK_TOUCH:
        progress_check_touch(g, s, now, out);
        break;
    case HG_MODE_SUSPECT:
        progress_suspect(g, s, now, out);
        break;
    case HG_MODE_TRACK_ONLY:
        progress_track_only(g, s, now, out);
        break;
    case HG_MODE_CHALLENGE:
        progress_challenge(g, s, now, out);
        break;
    case HG_MODE_SAFE_STOP:
        progress_safe_stop(g, s, dt_ms, now, out);
        break;
    case HG_MODE_IMMOBILISED:
        progress_immobilised(g, s, out);
        break;
    default:
        break;
    }
}

static void location_updates(hg_guard_t *g, uint64_t now, hg_outputs_t *out)
{
    if (!is_hijack_mode(g->mode)) {
        g->last_location_ms = now;
        return;
    }
    if (now - g->last_location_ms >= g->cfg->location_period_ms) {
        g->last_location_ms = now;
        emit_alert(g, out, HG_ALERT_LOCATION, HG_SEV_INFO,
                   HG_DEST_TRACKER | HG_DEST_POLICE);
    }
}

static void gather_evidence(hg_guard_t *g, const hg_sensors_t *s,
                            uint32_t dt_ms)
{
    bool hijack = is_hijack_mode(g->mode) && g->mode != HG_MODE_IMMOBILISED;
    uint8_t inside = hijack ? hg_occ_count(&g->occ) : 0u;
    hg_evidence_observe(&g->evidence, s, inside, hijack && g->rec_audio,
                        dt_ms);
}

/* ---------------------------------------------------------------------- */
/* Outputs                                                                */
/* ---------------------------------------------------------------------- */

static hg_screen_t covert_screen(const hg_guard_t *g, uint64_t now)
{
    if (now < g->flash_until) {
        return g->flash;
    }
    if (g->covert_prompt && now < g->prompt_until) {
        return HG_SCREEN_CHECK_TOUCH;
    }
    return HG_SCREEN_HOME;
}

static hg_screen_t pick_screen(const hg_guard_t *g, uint64_t now)
{
    switch (g->mode) {
    case HG_MODE_CHECK_TOUCH:
        return HG_SCREEN_CHECK_TOUCH;
    case HG_MODE_SUSPECT:
    case HG_MODE_TRACK_ONLY:
        return covert_screen(g, now);
    case HG_MODE_CHALLENGE:
        return HG_SCREEN_CHALLENGE;
    case HG_MODE_SAFE_STOP:
        return HG_SCREEN_STOPPING;
    case HG_MODE_IMMOBILISED:
        return (now < g->flash_until) ? g->flash : HG_SCREEN_STOPPED;
    default:
        break;
    }
    if (now < g->flash_until) {
        return g->flash;
    }
    if (g->mode == HG_MODE_NORMAL && g->armed && !g->driver_left) {
        return HG_SCREEN_THREAT_BEHIND;
    }
    return HG_SCREEN_HOME;
}

/*
 * Noise only once the car is stopped far from the owner, and never while
 * the owner could be the one in the driver seat. A siren on a moving car
 * would panic an armed driver into driving recklessly.
 */
static bool noise_allowed(const hg_guard_t *g, const hg_sensors_t *s,
                          uint64_t now)
{
    return g->mode == HG_MODE_IMMOBILISED &&
           now - g->immobilised_at < g->cfg->horn_ms &&
           !hg_profile_is_owner(&g->profiles, s->seat_kg[HG_SEAT_DRIVER]);
}

static float pick_cap(const hg_guard_t *g)
{
    if (g->mode == HG_MODE_SAFE_STOP) {
        return g->ss.cap_kmh;
    }
    if (g->mode == HG_MODE_IMMOBILISED) {
        return 0.0f;
    }
    return HG_NO_CAP;
}

static void fill_outputs(const hg_guard_t *g, const hg_sensors_t *s,
                         uint64_t now, hg_outputs_t *out)
{
    bool stopping = g->mode == HG_MODE_SAFE_STOP ||
                    g->mode == HG_MODE_IMMOBILISED ||
                    (g->mode == HG_MODE_CHALLENGE && g->challenge_failed);
    out->mode = g->mode;
    out->reason = g->reason;
    out->speed_cap_kmh = pick_cap(g);
    out->hazards = stopping;
    out->horn = noise_allowed(g, s, now);
    out->siren = out->horn;
    out->doors_unlocked = g->mode == HG_MODE_IMMOBILISED;
    out->rec_outside = g->rec_outside;
    out->rec_cabin = g->rec_cabin;
    out->rec_audio = g->rec_audio;
    out->engine_lockout = g->mode == HG_MODE_IMMOBILISED;
    out->armed = armed_now(g, now);
    out->evidence_enough = hg_evidence_enough(&g->evidence, g->cfg);
    out->screen = pick_screen(g, now);
    out->countdown_ms = 0;
    if (g->mode == HG_MODE_CHALLENGE && now < g->challenge_deadline) {
        out->countdown_ms = (uint32_t)(g->challenge_deadline - now);
    }
    out->departure_m = departure(g, s);
    out->possible_owner_inside = possible_owner(g, s);
}

/* ---------------------------------------------------------------------- */
/* Public API                                                             */
/* ---------------------------------------------------------------------- */

void hg_guard_init(hg_guard_t *g, const hg_timing_t *cfg,
                   const hg_profiles_t *profiles)
{
    memset(g, 0, sizeof(*g));
    g->cfg = cfg;
    g->profiles = *profiles;
    g->mode = HG_MODE_PARKED;
    g->reason = HG_REASON_NONE;
    hg_occ_init(&g->occ);
    hg_boxin_init(&g->boxin);
    hg_panic_init(&g->panic);
    hg_evidence_init(&g->evidence);
    g->flash = HG_SCREEN_HOME;
}

static uint32_t tick_dt(hg_guard_t *g, uint64_t now)
{
    uint32_t dt = g->cfg->tick_ms;
    if (g->has_last && now >= g->last_ms) {
        uint64_t d = now - g->last_ms;
        dt = (d > 1000u) ? 1000u : (uint32_t)d;
    }
    g->has_last = true;
    g->last_ms = now;
    return dt;
}

void hg_guard_step(hg_guard_t *g, const hg_sensors_t *s, const hg_inputs_t *in,
                   uint64_t now_ms, hg_outputs_t *out)
{
    out->n_events = 0;
    out->events_dropped = 0;
    uint32_t dt = tick_dt(g, now_ms);

    on_panic(g, s, in, now_ms, out);      /* first: the alert never waits */
    on_boxin(g, s, now_ms, out);          /* then: warn about a box-in    */
    on_threat(g, s, now_ms, out);         /* clues together: pre-alert    */
    on_seats(g, s, now_ms, out);
    on_engine_off(g, s, now_ms, out);
    on_thumb(g, s, in->thumb, now_ms, out);
    if (in->backup_unlock) {
        on_backup_unlock(g, s, now_ms, out);
    }
    gather_evidence(g, s, dt);
    progress(g, s, dt, now_ms, out);
    location_updates(g, now_ms, out);
    fill_outputs(g, s, now_ms, out);
}
