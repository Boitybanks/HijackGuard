/*
 * hg_types.h - HijackGuard's published language.
 *
 * I am the shared vocabulary of HijackGuard. Every process, the dashboard
 * bridge and the tests speak in these words, so a "SUSPECT" in the C core
 * means exactly the same thing as "SUSPECT" on the judge's screen.
 *
 * Rule: add new values only at the end of an enum (before *_COUNT), and add
 * the matching string in src/domain/names.c. BUILD_BRIEF section 5 lists them.
 */
#ifndef HG_TYPES_H
#define HG_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Guard modes (BUILD_BRIEF section 4) -------------------------------- */
typedef enum {
    HG_MODE_PARKED = 0,   /* engine off; only a registered thumb starts it   */
    HG_MODE_NORMAL,       /* a verified driver is in charge                  */
    HG_MODE_CHECK_TOUCH,  /* new body in the driver seat: "Touch to continue"*/
    HG_MODE_SUSPECT,      /* covert: no verified driver, car drives normally */
    HG_MODE_TRACK_ONLY,   /* owner may be inside or duress: track, never stop*/
    HG_MODE_CHALLENGE,    /* far from the owner: on-screen thumb request     */
    HG_MODE_SAFE_STOP,    /* gentle speed ramp-down with hazards             */
    HG_MODE_IMMOBILISED,  /* stopped, will not restart, doors unlocked       */
    HG_MODE_COUNT
} hg_mode_t;

/* ---- Why the mode changed ---------------------------------------------- */
typedef enum {
    HG_REASON_NONE = 0,
    HG_REASON_VERIFIED_START,     /* registered thumb started the engine     */
    HG_REASON_SEAT_CHANGE,        /* driver seat emptied and refilled        */
    HG_REASON_DRIVER_VERIFIED,    /* registered thumb confirmed the driver   */
    HG_REASON_UNKNOWN_THUMB,      /* start button touched by a stranger      */
    HG_REASON_VERIFY_TIMEOUT,     /* nobody confirmed in time                */
    HG_REASON_PANIC,              /* owner pressed the hidden panic button   */
    HG_REASON_ARMED_TRAP,         /* stranger's weight sat down after a box-in*/
    HG_REASON_DURESS,             /* the secret duress finger was used       */
    HG_REASON_POSSIBLE_OWNER,     /* someone who may be the owner is inside  */
    HG_REASON_OCCUPANTS_LEFT,     /* the possible owner got out              */
    HG_REASON_DEPARTED,           /* far enough from the owner to act        */
    HG_REASON_CHALLENGE_FAILED,   /* stranger failed the on-screen check     */
    HG_REASON_STOPPED,            /* safe stop finished                      */
    HG_REASON_ENGINE_OFF,         /* engine switched off during a hijack     */
    HG_REASON_BACKUP_UNLOCK,      /* PIN or app unlock                       */
    HG_REASON_OWNER_CANCEL,       /* owner's thumb ended the alarm           */
    HG_REASON_PARKED,             /* owner switched the engine off           */
    HG_REASON_EVIDENCE_READY,     /* faces, voices and report secured        */
    HG_REASON_EVIDENCE_TIMEOUT,   /* camera covered or jammed: stop anyway   */
    HG_REASON_COUNT
} hg_reason_t;

/* ---- What the fingerprint reader on the start button saw ---------------- */
typedef enum {
    HG_THUMB_NONE = 0,
    HG_THUMB_OWNER,
    HG_THUMB_FAMILY,
    HG_THUMB_GUEST,          /* guest pass still valid                     */
    HG_THUMB_GUEST_EXPIRED,  /* guest pass ran out: treated like a stranger */
    HG_THUMB_DURESS,         /* owner's secret "I am being forced" finger  */
    HG_THUMB_UNKNOWN,        /* not registered                             */
    HG_THUMB_COUNT
} hg_thumb_t;

typedef enum {
    HG_SEAT_DRIVER = 0,
    HG_SEAT_FRONT,
    HG_SEAT_REAR_LEFT,
    HG_SEAT_REAR_RIGHT,
    HG_SEAT_COUNT
} hg_seat_t;

/* ---- What the in-car screen shows (the hijacker can see this) ---------- */
typedef enum {
    HG_SCREEN_HOME = 0,       /* ordinary car screen                         */
    HG_SCREEN_CHECK_TOUCH,    /* "Touch to continue"                       */
    HG_SCREEN_CONFIRMED,      /* "Have a safe trip" (strangers see it too)  */
    HG_SCREEN_CHALLENGE,      /* "Verify driver" with a countdown            */
    HG_SCREEN_STOPPING,       /* "Engine fault. Vehicle will stop."          */
    HG_SCREEN_STOPPED,        /* "Tracked. Police are on the way."           */
    HG_SCREEN_START_REFUSED,  /* "Fingerprint not recognised"                */
    HG_SCREEN_THREAT_BEHIND,  /* to the owner: "Threat behind you..."        */
    HG_SCREEN_COUNT
} hg_screen_t;

/* ---- Alerts ------------------------------------------------------------- */
typedef enum {
    HG_ALERT_PANIC = 0,         /* owner pressed the hidden button          */
    HG_ALERT_PRE_ALERT,         /* box-in: "possible hijacking in progress" */
    HG_ALERT_UNVERIFIED_DRIVER, /* nobody touched start: low confidence     */
    HG_ALERT_HIJACK_CONFIRMED,  /* the person driving is not the owner      */
    HG_ALERT_POSSIBLE_KIDNAP,   /* owner may be inside: tracking only       */
    HG_ALERT_DURESS,            /* secret duress finger used                */
    HG_ALERT_EVIDENCE_PACK,     /* full evidence, sent before the stop      */
    HG_ALERT_STOPPING,
    HG_ALERT_STOPPED,
    HG_ALERT_LOCATION,
    HG_ALERT_ALL_CLEAR,         /* owner's thumb ended the alarm            */
    HG_ALERT_STAND_DOWN,        /* owner drove off the box-in: false alarm  */
    HG_ALERT_START_REFUSED,
    HG_ALERT_INCIDENT_REPORT,   /* full report after the stop: WhatsApp + email */
    HG_ALERT_COUNT
} hg_alert_kind_t;

typedef enum {
    HG_SEV_INFO = 0,
    HG_SEV_WARN,
    HG_SEV_CRITICAL,
    HG_SEV_COUNT
} hg_severity_t;

/* Who receives an alert: a bitmask. */
enum {
    HG_DEST_OWNER_APP = 1u << 0,
    HG_DEST_CONTACTS  = 1u << 1,
    HG_DEST_TRACKER   = 1u << 2,
    HG_DEST_INSURER   = 1u << 3,
    HG_DEST_POLICE    = 1u << 4,
    HG_DEST_COUNT     = 5
};
#define HG_DEST_EVERYONE (HG_DEST_OWNER_APP | HG_DEST_CONTACTS | \
                          HG_DEST_TRACKER | HG_DEST_INSURER | HG_DEST_POLICE)

/* ---- Spoken announcements ---------------------------------------------- */
typedef enum {
    HG_ANNOUNCE_NONE = 0,
    HG_ANNOUNCE_THREAT_BEHIND,  /* chime + "Threat behind you..."           */
    HG_ANNOUNCE_STOPPING,       /* to the driver: "Engine fault..."         */
    HG_ANNOUNCE_POLICE_COMING,  /* outside: "This vehicle is being tracked" */
    HG_ANNOUNCE_COUNT
} hg_announce_t;

/* ---- Domain events (things that happened during one tick) -------------- */
typedef enum {
    HG_EV_MODE = 0,       /* from, to, reason                         */
    HG_EV_ALERT,          /* alert, dest, sev                         */
    HG_EV_ANNOUNCE,       /* announce                                 */
    HG_EV_PHOTO,          /* cabin camera photo (evidence)            */
    HG_EV_RECORD_START,   /* 360 cameras start recording              */
    HG_EV_SPRAY,          /* deliberate 2 s hold fired the spray      */
    HG_EV_ENGINE_START,   /* the guard allows the engine to start     */
    HG_EV_ENGINE_KILL,    /* the guard stops the engine (below 5 km/h)*/
    HG_EV_START_REFUSED,  /* thumb not allowed to start               */
    HG_EV_BOXIN_WARNING,  /* box-in detected (layer 1)                */
    HG_EV_THUMB,          /* a thumb was read (evidence), thumb field */
    HG_EV_COUNT
} hg_event_kind_t;

typedef struct {
    hg_event_kind_t kind;
    hg_mode_t       from;
    hg_mode_t       to;
    hg_reason_t     reason;
    hg_alert_kind_t alert;
    uint8_t         dest;
    hg_severity_t   sev;
    hg_announce_t   announce;
    hg_thumb_t      thumb;
    uint8_t         clues;   /* HG_CLUE_* behind an alert: the WHY */
} hg_event_t;

/* ---- String tables (src/domain/names.c) --------------------------------- */
const char *hg_mode_name(hg_mode_t m);
const char *hg_reason_name(hg_reason_t r);
const char *hg_thumb_name(hg_thumb_t t);
const char *hg_seat_name(hg_seat_t s);
const char *hg_screen_name(hg_screen_t s);
const char *hg_screen_text(hg_screen_t s);
const char *hg_alert_name(hg_alert_kind_t a);
const char *hg_alert_text(hg_alert_kind_t a);
const char *hg_severity_name(hg_severity_t s);
const char *hg_dest_name(unsigned bit_index);
const char *hg_announce_name(hg_announce_t a);
const char *hg_announce_text(hg_announce_t a);
const char *hg_event_name(hg_event_kind_t e);

/* Parse helpers: return the value or -1 when the word is unknown. */
int hg_thumb_parse(const char *word);
int hg_seat_parse(const char *word);
int hg_mode_parse(const char *word);
int hg_alert_parse(const char *word);

#endif /* HG_TYPES_H */
