/*
 * runtime.h - the live HijackGuard loop, with no OS inside it.
 *
 * I hold one simulated car, play scenario files on it, accept commands
 * from the dashboard and turn every tick into JSON lines. The QNX core
 * (src/qnx/hg_core.c) and the PC host (src/posix/hg_hostd.c) both drive
 * me, so what the judges see on QNX is the same code CI tests on a PC.
 *
 * I never block, never sleep and never allocate. The caller owns the
 * clock: it calls hg_rt_tick() once per tick period.
 */
#ifndef HG_RUNTIME_H
#define HG_RUNTIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "scenario.h"
#include "world.h"

/* Every line I produce goes through this. The line has no newline. */
typedef void (*hg_emit_fn)(void *ctx, const char *line, size_t len);

typedef struct {
    hg_world_t        world;
    const hg_timing_t *cfg;
    hg_scenario_t     scn;
    bool              playing;
    uint32_t          next_step;
    uint64_t          scn_start_ms;  /* world time the scenario started */
    char              scn_dir[128];
    char              source[16];    /* "qnx" or "host"                 */
    char              platform[48];  /* shown on the dashboard          */
    hg_emit_fn        emit;
    void             *emit_ctx;
    uint32_t          violations;
    uint32_t          ticks;
} hg_runtime_t;

void hg_rt_init(hg_runtime_t *rt, const char *source, const char *platform,
                const char *scenario_dir, hg_emit_fn emit, void *ctx);

/* Say hello and send the full state (for a dashboard that just joined). */
void hg_rt_hello(hg_runtime_t *rt);

/* One command line from outside (dashboard, console, gateway).
 * Returns 0, or -1 with a reason in err (the command is then ignored). */
int hg_rt_command(hg_runtime_t *rt, const char *line, char *err,
                  size_t err_len);

/* The hidden panic button, from the fast path (no text parsing). */
void hg_rt_panic(hg_runtime_t *rt, bool down);

/* Run one control tick and emit what happened. */
void hg_rt_tick(hg_runtime_t *rt);

/* Report a measured latency to the dashboard. */
void hg_rt_latency(hg_runtime_t *rt, const char *what, double micros);

#endif /* HG_RUNTIME_H */
