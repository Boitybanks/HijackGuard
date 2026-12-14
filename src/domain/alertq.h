/*
 * alertq.h - alerts wait here while the signal is jammed.
 */
#ifndef HG_ALERTQ_H
#define HG_ALERTQ_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_types.h"

#define HG_ALERTQ_CAP 32u

typedef struct {
    hg_alert_kind_t kind;
    hg_severity_t   sev;
    uint8_t         dest;
    uint64_t        t_ms;     /* when the alert was raised */
    double          lat;
    double          lon;
    bool            gps_valid;
    uint8_t         clues;    /* why it was raised (HG_CLUE_*) */
} hg_alert_t;

typedef struct {
    hg_alert_t items[HG_ALERTQ_CAP];
    uint32_t   head;     /* oldest */
    uint32_t   count;
    uint32_t   dropped;  /* location updates dropped to make room */
} hg_alertq_t;

void hg_alertq_init(hg_alertq_t *q);

/*
 * Add an alert. When full, the oldest LOCATION update is dropped first;
 * a safety alert is never dropped to make room for a location update.
 * Returns false only if the queue is full of safety alerts and the new
 * one is a location update (which is then discarded).
 */
bool hg_alertq_push(hg_alertq_t *q, const hg_alert_t *a);

/* Take the oldest alert. Returns false when empty. */
bool hg_alertq_pop(hg_alertq_t *q, hg_alert_t *out);

uint32_t hg_alertq_count(const hg_alertq_t *q);

#endif /* HG_ALERTQ_H */
