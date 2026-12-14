/*
 * threat.c - see threat.h.
 */
#include <stddef.h>

#include "threat.h"

uint8_t hg_threat_vision_clues(bool boxin_recent, const hg_sensors_t *s)
{
    uint8_t clues = 0;
    if (boxin_recent) {
        clues |= HG_CLUE_BOXIN;
    }
    if (s->outside_masked > 0) {
        clues |= HG_CLUE_MASKED;
    }
    if (s->outside_armed > 0) {
        clues |= HG_CLUE_WEAPON;
    }
    return clues;
}

bool hg_threat_possible(uint8_t clues)
{
    unsigned n = 0;
    for (uint8_t bits = clues & HG_CLUES_VISION; bits != 0; bits &= (uint8_t)(bits - 1u)) {
        n++;
    }
    return n >= 2;
}

const char *hg_clue_name(uint8_t clue)
{
    switch (clue) {
    case HG_CLUE_BOXIN:       return "boxed in at the gate";
    case HG_CLUE_MASKED:      return "balaclavas";
    case HG_CLUE_WEAPON:      return "weapon seen";
    case HG_CLUE_NEW_WEIGHT:  return "new driver weight";
    case HG_CLUE_PANIC:       return "panic button";
    case HG_CLUE_WRONG_THUMB: return "wrong fingerprint";
    default:                  return NULL;
    }
}
