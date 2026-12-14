/*
 * names.c - I turn HijackGuard's enums into words for JSON, logs and the
 * dashboard. The strings here ARE the wire protocol (BUILD_BRIEF 5.3):
 * change one and the dashboard must change too.
 */
#include <string.h>

#include "hg_types.h"

#define HG_COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

static const char *const MODE_NAMES[HG_MODE_COUNT] = {
    "PARKED", "NORMAL", "CHECK_TOUCH", "SUSPECT",
    "TRACK_ONLY", "CHALLENGE", "SAFE_STOP", "IMMOBILISED",
};

static const char *const REASON_NAMES[HG_REASON_COUNT] = {
    "NONE", "VERIFIED_START", "SEAT_CHANGE", "DRIVER_VERIFIED",
    "UNKNOWN_THUMB", "VERIFY_TIMEOUT", "PANIC", "ARMED_TRAP", "DURESS",
    "POSSIBLE_OWNER", "OCCUPANTS_LEFT", "DEPARTED", "CHALLENGE_FAILED",
    "STOPPED", "ENGINE_OFF", "BACKUP_UNLOCK", "OWNER_CANCEL", "PARKED",
    "EVIDENCE_READY", "EVIDENCE_TIMEOUT",
};

static const char *const THUMB_NAMES[HG_THUMB_COUNT] = {
    "none", "owner", "family", "guest", "guest_expired", "duress", "unknown",
};

static const char *const SEAT_NAMES[HG_SEAT_COUNT] = {
    "driver", "front", "rear_left", "rear_right",
};

static const char *const SCREEN_NAMES[HG_SCREEN_COUNT] = {
    "HOME", "CHECK_TOUCH", "CONFIRMED", "CHALLENGE",
    "STOPPING", "STOPPED", "START_REFUSED", "THREAT_BEHIND",
};

static const char *const SCREEN_TEXT[HG_SCREEN_COUNT] = {
    "",
    "Touch to continue",
    "Have a safe trip",
    "Verify driver: touch the start button",
    "Engine fault. The vehicle will stop. Pull over safely.",
    "This vehicle is being tracked. Police are on the way.",
    "Fingerprint not recognised",
    "Threat behind you. Drive off if it's safe.",
};

static const char *const ALERT_NAMES[HG_ALERT_COUNT] = {
    "PANIC", "PRE_ALERT", "UNVERIFIED_DRIVER", "HIJACK_CONFIRMED",
    "POSSIBLE_KIDNAP", "DURESS", "EVIDENCE_PACK", "STOPPING", "STOPPED",
    "LOCATION", "ALL_CLEAR", "STAND_DOWN", "START_REFUSED", "INCIDENT_REPORT",
};

static const char *const ALERT_TEXT[HG_ALERT_COUNT] = {
    "Panic button pressed. Silent alert.",
    "Possible hijacking in progress at this location.",
    "Someone is driving the car without confirming who they are.",
    "This vehicle is hijacked. The person driving is not the owner.",
    "Hijacked with someone who may be the owner inside. Tracking only.",
    "Owner used the duress finger: forced to drive. Tracking only.",
    "Evidence pack: faces, voices, getaway car and route.",
    "Vehicle is being slowed down safely.",
    "Vehicle stopped and immobilised. Doors unlocked.",
    "Live location update.",
    "All clear: the owner is safe and in control.",
    "False alarm, owner safe. Please stand down.",
    "Someone tried to start the car with an unknown finger.",
    "Full incident report: why, timeline, faces, voices, route. Sent by WhatsApp and email.",
};

static const char *const SEV_NAMES[HG_SEV_COUNT] = {
    "info", "warn", "critical",
};

static const char *const DEST_NAMES[HG_DEST_COUNT] = {
    "owner_app", "contacts", "tracker", "insurer", "police",
};

static const char *const ANNOUNCE_NAMES[HG_ANNOUNCE_COUNT] = {
    "NONE", "THREAT_BEHIND", "STOPPING", "POLICE_COMING",
};

static const char *const ANNOUNCE_TEXT[HG_ANNOUNCE_COUNT] = {
    "",
    "Threat behind you. Drive off if it's safe.",
    "Engine fault. The vehicle will stop. Pull over safely.",
    "This vehicle has been reported hijacked. Leave the vehicle now.",
};

static const char *const EVENT_NAMES[HG_EV_COUNT] = {
    "mode", "alert", "announce", "photo", "record", "spray",
    "engine_start", "engine_kill", "start_refused", "boxin_warning", "thumb",
};

static const char *pick(const char *const *table, unsigned count, unsigned i)
{
    return (i < count) ? table[i] : "?";
}

static int find(const char *const *table, unsigned count, const char *word)
{
    if (word == 0) {
        return -1;
    }
    for (unsigned i = 0; i < count; i++) {
        if (strcmp(table[i], word) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const char *hg_mode_name(hg_mode_t m)
{
    return pick(MODE_NAMES, HG_COUNT_OF(MODE_NAMES), (unsigned)m);
}

const char *hg_reason_name(hg_reason_t r)
{
    return pick(REASON_NAMES, HG_COUNT_OF(REASON_NAMES), (unsigned)r);
}

const char *hg_thumb_name(hg_thumb_t t)
{
    return pick(THUMB_NAMES, HG_COUNT_OF(THUMB_NAMES), (unsigned)t);
}

const char *hg_seat_name(hg_seat_t s)
{
    return pick(SEAT_NAMES, HG_COUNT_OF(SEAT_NAMES), (unsigned)s);
}

const char *hg_screen_name(hg_screen_t s)
{
    return pick(SCREEN_NAMES, HG_COUNT_OF(SCREEN_NAMES), (unsigned)s);
}

const char *hg_screen_text(hg_screen_t s)
{
    return pick(SCREEN_TEXT, HG_COUNT_OF(SCREEN_TEXT), (unsigned)s);
}

const char *hg_alert_name(hg_alert_kind_t a)
{
    return pick(ALERT_NAMES, HG_COUNT_OF(ALERT_NAMES), (unsigned)a);
}

const char *hg_alert_text(hg_alert_kind_t a)
{
    return pick(ALERT_TEXT, HG_COUNT_OF(ALERT_TEXT), (unsigned)a);
}

const char *hg_severity_name(hg_severity_t s)
{
    return pick(SEV_NAMES, HG_COUNT_OF(SEV_NAMES), (unsigned)s);
}

const char *hg_dest_name(unsigned bit_index)
{
    return pick(DEST_NAMES, HG_COUNT_OF(DEST_NAMES), bit_index);
}

const char *hg_announce_name(hg_announce_t a)
{
    return pick(ANNOUNCE_NAMES, HG_COUNT_OF(ANNOUNCE_NAMES), (unsigned)a);
}

const char *hg_announce_text(hg_announce_t a)
{
    return pick(ANNOUNCE_TEXT, HG_COUNT_OF(ANNOUNCE_TEXT), (unsigned)a);
}

const char *hg_event_name(hg_event_kind_t e)
{
    return pick(EVENT_NAMES, HG_COUNT_OF(EVENT_NAMES), (unsigned)e);
}

int hg_thumb_parse(const char *word)
{
    return find(THUMB_NAMES, HG_COUNT_OF(THUMB_NAMES), word);
}

int hg_seat_parse(const char *word)
{
    return find(SEAT_NAMES, HG_COUNT_OF(SEAT_NAMES), word);
}

int hg_mode_parse(const char *word)
{
    return find(MODE_NAMES, HG_COUNT_OF(MODE_NAMES), word);
}

int hg_alert_parse(const char *word)
{
    return find(ALERT_NAMES, HG_COUNT_OF(ALERT_NAMES), word);
}
