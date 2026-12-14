/*
 * evidence.h - the evidence locker: what HijackGuard can prove.
 */
#ifndef HG_EVIDENCE_H
#define HG_EVIDENCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hg_config.h"
#include "hg_signals.h"

typedef struct {
    uint8_t  outside_people;
    uint8_t  outside_faces;
    uint8_t  outside_masked;
    uint8_t  outside_armed;
    char     plate[HG_PLATE_MAX];
    char     car_colour[HG_COLOUR_MAX];
    char     clothing[HG_CLOTHING_MAX];
    uint16_t cabin_faces;
    uint8_t  cabin_people;      /* most people seen inside at once */
    uint32_t audio_ms;          /* talk recorded during the hijack */
    bool     camera_blocked;
} hg_evidence_t;

void hg_evidence_init(hg_evidence_t *e);

/* Keep the best evidence seen so far. audio_on adds dt_ms of talk. */
void hg_evidence_observe(hg_evidence_t *e, const hg_sensors_t *s,
                         uint8_t cabin_people, bool audio_on,
                         uint32_t dt_ms);

/* Two clear face images per person inside, and enough recorded talk. */
bool hg_evidence_enough(const hg_evidence_t *e, const hg_timing_t *cfg);

/*
 * The spoken summary, e.g. "2 people, 4 face images, 45 seconds of audio,
 * and the car you arrived in". Returns snprintf's result.
 */
int hg_evidence_sentence(const hg_evidence_t *e, char *buf, size_t len);

#endif /* HG_EVIDENCE_H */
