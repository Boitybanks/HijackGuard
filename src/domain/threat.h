/*
 * threat.h - layer 1's judgement: no single clue decides.
 *
 * A car stopping tight behind you, men in balaclavas, a gun in a hand:
 * each one alone happens on an ordinary day. Two or more of them together
 * is "possible hijacking in progress". Weight, a panic press and a wrong
 * fingerprint are clues too; I keep them all so every alert and the final
 * report can say WHY the car thinks what it thinks.
 */
#ifndef HG_THREAT_H
#define HG_THREAT_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_signals.h"

/* Clues, as bits. The first three are what the cameras' vision AI saw. */
#define HG_CLUE_BOXIN       (1u << 0) /* a car stopped tight behind, men got out */
#define HG_CLUE_MASKED      (1u << 1) /* balaclavas                              */
#define HG_CLUE_WEAPON      (1u << 2) /* a gun or knife in view                  */
#define HG_CLUE_NEW_WEIGHT  (1u << 3) /* a different weight in the driver seat   */
#define HG_CLUE_PANIC       (1u << 4) /* the owner pressed the hidden button     */
#define HG_CLUE_WRONG_THUMB (1u << 5) /* the routine fingerprint check failed    */
#define HG_CLUE_COUNT       6

#define HG_CLUES_VISION (HG_CLUE_BOXIN | HG_CLUE_MASKED | HG_CLUE_WEAPON)

/* What the cameras see right now (box-in comes from the box-in detector). */
uint8_t hg_threat_vision_clues(bool boxin_recent, const hg_sensors_t *s);

/* True when two or more vision clues are present together. */
bool hg_threat_possible(uint8_t clues);

/* "weapon seen", ... for one clue bit; NULL for anything else. */
const char *hg_clue_name(uint8_t clue);

#endif /* HG_THREAT_H */
