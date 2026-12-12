/*
 * hg_replay.c - I play scenario files through the real HijackGuard core on
 * any computer, tick by tick, with the safety monitor watching.
 *
 *   hg_replay scenarios/a.scn b.scn     readable timeline + PASS/FAIL
 *   hg_replay --json scenarios/x.scn     JSON lines for the dashboard
 *   hg_replay --quiet a.scn b.scn       one line per scenario (CI)
 *
 * Exit code 0 only if every scenario met every expectation with zero
 * safety violations.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hg_config.h"
#include "json_out.h"
#include "scenario.h"
#include "world.h"

typedef enum { OUT_TIMELINE, OUT_QUIET, OUT_JSON } out_mode_t;

typedef struct {
    bool      ever_mode[HG_MODE_COUNT];
    bool      ever_alert[HG_ALERT_COUNT];
    bool      ever_siren;
    bool      ever_spray;
    hg_mode_t end_mode;
    int       violations;
    char      first_violation[200];
    uint32_t  ticks;
    uint32_t  alerts;
} trace_t;

static out_mode_t g_out = OUT_TIMELINE;

/* ---- printing ---------------------------------------------------------- */

static void print_dests(uint8_t dest)
{
    bool first = true;
    for (unsigned i = 0; i < HG_DEST_COUNT; i++) {
        if (dest & (1u << i)) {
            printf("%s%s", first ? "" : ",", hg_dest_name(i));
            first = false;
        }
    }
}

static void timeline_event(uint64_t t, const hg_event_t *ev)
{
    double s = (double)t / 1000.0;
    switch (ev->kind) {
    case HG_EV_MODE:
        printf("%8.2fs  MODE     %s -> %s (%s)\n", s, hg_mode_name(ev->from),
               hg_mode_name(ev->to), hg_reason_name(ev->reason));
        break;
    case HG_EV_ANNOUNCE:
        printf("%8.2fs  SAY      \"%s\"\n", s, hg_announce_text(ev->announce));
        break;
    case HG_EV_BOXIN_WARNING:
        printf("%8.2fs  BOXIN    threat behind: pre-alert, record, trap armed\n",
               s);
        break;
    case HG_EV_THUMB:
        printf("%8.2fs  THUMB    %s\n", s, hg_thumb_name(ev->thumb));
        break;
    case HG_EV_ALERT:
        break; /* printed with its delivery status by timeline_alert */
    default:
        printf("%8.2fs  %s\n", s, hg_event_name(ev->kind));
        break;
    }
}

static void timeline_alert(const hg_alert_report_t *a, uint64_t t)
{
    static const char *const status[] = {"sent", "QUEUED", "flushed"};
    printf("%8.2fs  ALERT    %s %s -> ", (double)t / 1000.0,
           hg_alert_name(a->alert.kind), hg_severity_name(a->alert.sev));
    print_dests(a->alert.dest);
    printf(" [%s]\n", status[a->status]);
}

static void emit_json(const char *line, int n)
{
    if (n > 0) {
        puts(line);
    }
}

static void show_tick(const hg_world_t *w, const hg_tick_report_t *r)
{
    char line[1024];
    uint64_t t = w->guard.last_ms;
    for (unsigned i = 0; i < w->out.n_events; i++) {
        if (g_out == OUT_JSON) {
            emit_json(line, hg_json_event(line, sizeof(line), w,
                                          &w->out.events[i]));
        } else if (g_out == OUT_TIMELINE) {
            timeline_event(t, &w->out.events[i]);
        }
    }
    for (unsigned i = 0; i < r->n_alerts; i++) {
        if (g_out == OUT_JSON) {
            emit_json(line, hg_json_alert(line, sizeof(line), w,
                                          &r->alerts[i]));
        } else if (g_out == OUT_TIMELINE) {
            timeline_alert(&r->alerts[i], t);
        }
    }
    if (r->violations > 0) {
        if (g_out == OUT_JSON) {
            emit_json(line, hg_json_violation(line, sizeof(line), t, r->why));
        } else {
            printf("%8.2fs  !!! SAFETY VIOLATION: %s\n", (double)t / 1000.0,
                   r->why);
        }
    }
    if (g_out == OUT_JSON && (t % 100u) == 0u) {
        emit_json(line, hg_json_state(line, sizeof(line), w));
    }
}

static void show_caption(uint32_t t_ms, const char *text)
{
    char line[512];
    if (g_out == OUT_JSON) {
        emit_json(line, hg_json_caption(line, sizeof(line), t_ms, text));
    } else if (g_out == OUT_TIMELINE) {
        printf("%8.2fs  ---      %s\n", (double)t_ms / 1000.0, text);
    }
}

/* ---- running ----------------------------------------------------------- */

static void record_tick(trace_t *tr, const hg_world_t *w,
                        const hg_tick_report_t *r)
{
    tr->ticks++;
    tr->ever_mode[w->out.mode] = true;
    tr->end_mode = w->out.mode;
    tr->ever_siren = tr->ever_siren || w->out.siren;
    for (unsigned i = 0; i < w->out.n_events; i++) {
        const hg_event_t *ev = &w->out.events[i];
        if (ev->kind == HG_EV_ALERT) {
            tr->ever_alert[ev->alert] = true;
        }
        if (ev->kind == HG_EV_SPRAY) {
            tr->ever_spray = true;
        }
    }
    tr->alerts += r->n_alerts;
    if (w->out.events_dropped > 0 && tr->violations == 0) {
        snprintf(tr->first_violation, sizeof(tr->first_violation),
                 "%.2fs event buffer overflow",
                 (double)w->guard.last_ms / 1000.0);
        tr->violations++;
    }
    if (r->violations > 0) {
        if (tr->violations == 0) {
            snprintf(tr->first_violation, sizeof(tr->first_violation),
                     "%.2fs %s", (double)w->guard.last_ms / 1000.0, r->why);
        }
        tr->violations += r->violations;
    }
}

static void apply_due_steps(const hg_scenario_t *scn, uint32_t *next,
                            hg_world_t *w, const hg_timing_t *cfg)
{
    while (*next < scn->n_steps && scn->steps[*next].t_ms <= w->now_ms) {
        const hg_step_t *st = &scn->steps[*next];
        if (st->cmd.kind == HG_CMD_CAPTION) {
            show_caption(st->t_ms, st->cmd.text);
        } else if (st->cmd.kind == HG_CMD_RESET) {
            hg_world_init(w, cfg);
        } else if (!hg_world_apply(w, &st->cmd) && g_out == OUT_TIMELINE) {
            printf("          (line %d ignored in replay)\n", st->line);
        }
        (*next)++;
    }
}

static void run(const hg_scenario_t *scn, const hg_timing_t *cfg, trace_t *tr)
{
    static hg_world_t w;
    hg_tick_report_t r;
    uint32_t next = 0;
    char line[256];

    hg_world_init(&w, cfg);
    if (g_out == OUT_JSON) {
        emit_json(line, hg_json_hello(line, sizeof(line), "replay",
                                      "host (simulation)", cfg->name));
    }
    while (w.now_ms <= scn->end_ms) {
        apply_due_steps(scn, &next, &w, cfg);
        hg_world_tick(&w, &r);
        record_tick(tr, &w, &r);
        show_tick(&w, &r);
    }
}

/* ---- checking ---------------------------------------------------------- */

static bool expectation_holds(const hg_expect_t *e, const trace_t *tr)
{
    switch (e->kind) {
    case HG_EXPECT_END_MODE:
        return tr->end_mode == (hg_mode_t)e->value;
    case HG_EXPECT_EVER_MODE:
        return tr->ever_mode[e->value];
    case HG_EXPECT_NEVER_MODE:
        return !tr->ever_mode[e->value];
    case HG_EXPECT_EVER_ALERT:
        return tr->ever_alert[e->value];
    case HG_EXPECT_NEVER_ALERT:
        return !tr->ever_alert[e->value];
    case HG_EXPECT_EVER_SIREN:
        return tr->ever_siren;
    case HG_EXPECT_NEVER_SIREN:
        return !tr->ever_siren;
    case HG_EXPECT_EVER_SPRAY:
        return tr->ever_spray;
    case HG_EXPECT_NEVER_SPRAY:
        return !tr->ever_spray;
    default:
        return false;
    }
}

static const char *expect_value_name(const hg_expect_t *e)
{
    switch (e->kind) {
    case HG_EXPECT_END_MODE:
    case HG_EXPECT_EVER_MODE:
    case HG_EXPECT_NEVER_MODE:
        return hg_mode_name((hg_mode_t)e->value);
    case HG_EXPECT_EVER_ALERT:
    case HG_EXPECT_NEVER_ALERT:
        return hg_alert_name((hg_alert_kind_t)e->value);
    default:
        return "";
    }
}

static int check(const char *path, const hg_scenario_t *scn, const trace_t *tr)
{
    int failed = 0;
    FILE *o = (g_out == OUT_JSON) ? stderr : stdout;
    for (uint32_t i = 0; i < scn->n_expects; i++) {
        const hg_expect_t *e = &scn->expects[i];
        if (!expectation_holds(e, tr)) {
            fprintf(o, "  FAIL %s:%d expect %s %s (ended in %s)\n", path,
                    e->line, hg_expect_name(e->kind), expect_value_name(e),
                    hg_mode_name(tr->end_mode));
            failed++;
        }
    }
    if (tr->violations > 0) {
        fprintf(o, "  FAIL %s: %d safety violation(s), first: %s\n", path,
                tr->violations, tr->first_violation);
        failed++;
    }
    fprintf(o, "%s  %-28s %-40s end=%-11s alerts=%-3u ticks=%u\n",
            failed ? "FAIL" : "PASS", path, scn->title,
            hg_mode_name(tr->end_mode), (unsigned)tr->alerts,
            (unsigned)tr->ticks);
    return failed;
}

static int replay_file(const char *path, const char *timing_override)
{
    static hg_scenario_t scn;
    char err[200];
    if (hg_scenario_load(path, &scn, err, sizeof(err)) != 0) {
        fprintf(stderr, "FAIL  %s: %s\n", path, err);
        return 1;
    }
    const char *tname = timing_override ? timing_override : scn.timing;
    const hg_timing_t *cfg = hg_timing_by_name(tname);
    if (cfg == NULL) {
        fprintf(stderr, "FAIL  %s: unknown timing '%s'\n", path, tname);
        return 1;
    }
    if (g_out == OUT_TIMELINE) {
        printf("\n== %s: %s (%s timing, %.1f s) ==\n", path, scn.title,
               cfg->name, (double)scn.end_ms / 1000.0);
    }
    trace_t tr;
    memset(&tr, 0, sizeof(tr));
    run(&scn, cfg, &tr);
    return check(path, &scn, &tr) ? 1 : 0;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: hg_replay [--json|--quiet] [--timing demo|real] "
            "file.scn...\n");
}

int main(int argc, char **argv)
{
    const char *timing = NULL;
    int files = 0;
    int failures = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            g_out = OUT_JSON;
        } else if (strcmp(argv[i], "--quiet") == 0) {
            g_out = OUT_QUIET;
        } else if (strcmp(argv[i], "--timing") == 0 && i + 1 < argc) {
            timing = argv[++i];
        } else if (argv[i][0] == '-') {
            usage();
            return 2;
        } else {
            files++;
            failures += replay_file(argv[i], timing);
        }
    }
    if (files == 0) {
        usage();
        return 2;
    }
    if (g_out != OUT_JSON) {
        printf("\n%d of %d scenario(s) passed\n", files - failures, files);
    }
    return failures ? 1 : 0;
}
