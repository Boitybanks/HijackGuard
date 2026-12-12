/*
 * scenario.h - scripted stories (BUILD_BRIEF section 10).
 *
 * A scenario is a text file: timed commands plus expectations that must
 * hold when it is replayed. Example:
 *
 *   title Driveway hijack
 *   timing demo
 *   end 75
 *   0.0  seat driver on
 *   0.6  thumb owner
 *   20.0 caption Two men box the car in at the gate.
 *   expect ever_mode IMMOBILISED
 *   expect never_mode TRACK_ONLY
 */
#ifndef HG_SCENARIO_H
#define HG_SCENARIO_H

#include <stdbool.h>
#include <stdint.h>

#include "cmd.h"
#include "hg_types.h"

#define HG_SCN_MAX_STEPS   256u
#define HG_SCN_MAX_EXPECTS 32u
#define HG_SCN_TITLE_MAX   80u

typedef enum {
    HG_EXPECT_END_MODE = 0,
    HG_EXPECT_EVER_MODE,
    HG_EXPECT_NEVER_MODE,
    HG_EXPECT_EVER_ALERT,
    HG_EXPECT_NEVER_ALERT,
    HG_EXPECT_EVER_SIREN,
    HG_EXPECT_NEVER_SIREN,
    HG_EXPECT_EVER_SPRAY,
    HG_EXPECT_NEVER_SPRAY,
    HG_EXPECT_KIND_COUNT
} hg_expect_kind_t;

typedef struct {
    hg_expect_kind_t kind;
    int              value;   /* mode or alert, when relevant */
    int              line;
} hg_expect_t;

typedef struct {
    uint32_t t_ms;
    hg_cmd_t cmd;
    int      line;
} hg_step_t;

typedef struct {
    char        title[HG_SCN_TITLE_MAX];
    char        timing[8];
    uint32_t    end_ms;
    hg_step_t   steps[HG_SCN_MAX_STEPS];
    uint32_t    n_steps;
    hg_expect_t expects[HG_SCN_MAX_EXPECTS];
    uint32_t    n_expects;
} hg_scenario_t;

/* Parse scenario text. Returns 0, or -1 with "line N: why" in err. */
int hg_scenario_parse(const char *text, hg_scenario_t *scn,
                      char *err, size_t err_len);

/* Read and parse a file. Returns 0, or -1 with a reason in err. */
int hg_scenario_load(const char *path, hg_scenario_t *scn,
                     char *err, size_t err_len);

const char *hg_expect_name(hg_expect_kind_t k);

#endif /* HG_SCENARIO_H */
