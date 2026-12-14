/*
 * evidence.c - I collect proof: faces, masks, clothing, the getaway car's
 * plate, and the talk inside the cabin. I only ever keep the best I have
 * seen, so covering a camera later cannot erase what was already captured.
 */
#include <stdio.h>
#include <string.h>

#include "evidence.h"

void hg_evidence_init(hg_evidence_t *e)
{
    memset(e, 0, sizeof(*e));
}

static uint8_t max_u8(uint8_t a, uint8_t b)
{
    return (a > b) ? a : b;
}

static void keep_text(char *dst, size_t len, const char *src)
{
    if (src[0] != '\0') {
        snprintf(dst, len, "%s", src);
    }
}

void hg_evidence_observe(hg_evidence_t *e, const hg_sensors_t *s,
                         uint8_t cabin_people, bool audio_on,
                         uint32_t dt_ms)
{
    e->outside_people = max_u8(e->outside_people, s->outside_people);
    e->outside_faces = max_u8(e->outside_faces, s->outside_faces);
    e->outside_masked = max_u8(e->outside_masked, s->outside_masked);
    e->outside_armed = max_u8(e->outside_armed, s->outside_armed);
    keep_text(e->plate, sizeof(e->plate), s->plate);
    keep_text(e->car_colour, sizeof(e->car_colour), s->car_colour);
    keep_text(e->clothing, sizeof(e->clothing), s->clothing);
    if (s->cabin_faces > e->cabin_faces) {
        e->cabin_faces = s->cabin_faces;
    }
    e->cabin_people = max_u8(e->cabin_people, cabin_people);
    e->camera_blocked = s->cabin_camera_blocked;
    if (audio_on) {
        e->audio_ms += dt_ms;
    }
}

bool hg_evidence_enough(const hg_evidence_t *e, const hg_timing_t *cfg)
{
    unsigned people = (e->cabin_people > 0u) ? e->cabin_people : 1u;
    return e->cabin_faces >= 2u * people &&
           e->audio_ms >= cfg->evidence_audio_ms;
}

int hg_evidence_sentence(const hg_evidence_t *e, char *buf, size_t len)
{
    unsigned people = e->cabin_people;
    if (e->outside_people > people) {
        people = e->outside_people;
    }
    unsigned faces = (unsigned)e->cabin_faces + e->outside_faces;
    unsigned seconds = e->audio_ms / 1000u;
    const char *car = (e->plate[0] != '\0') ? ", and the car you arrived in"
                                            : "";
    return snprintf(buf, len,
                    "%u %s, %u face image%s, %u seconds of audio%s",
                    people, people == 1u ? "person" : "people", faces,
                    faces == 1u ? "" : "s", seconds, car);
}
