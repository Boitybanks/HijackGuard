/*
 * boxin.h - layer 1: spotting a box-in at the gate.
 */
#ifndef HG_BOXIN_H
#define HG_BOXIN_H

#include <stdbool.h>
#include <stdint.h>

#include "hg_config.h"
#include "hg_signals.h"

typedef struct {
    bool     cond;          /* the box-in pattern is visible right now */
    uint64_t cond_since;
    bool     reported;      /* already reported for this episode       */
    bool     ever;
    uint64_t last_ms;       /* when the last box-in was detected       */
} hg_boxin_t;

void hg_boxin_init(hg_boxin_t *b);

/* Returns true on the one tick a new box-in is confirmed. */
bool hg_boxin_step(hg_boxin_t *b, const hg_sensors_t *s, uint64_t now_ms,
                   const hg_timing_t *cfg);

/* True if a box-in was confirmed within cfg->armed_window_ms. */
bool hg_boxin_recent(const hg_boxin_t *b, uint64_t now_ms,
                     const hg_timing_t *cfg);

#endif /* HG_BOXIN_H */
