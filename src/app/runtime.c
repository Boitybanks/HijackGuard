/*
 * runtime.c - I keep one car alive: I take commands, play scenario files
 * on the car, run the ticks and tell the dashboard everything that
 * happened, one JSON line at a time.
 */
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "json_out.h"
#include "runtime.h"

#define LINE_MAX_LEN 1024

static void copy_str(char *dst, size_t size, const char *src)
{
    size_t n = strnlen(src, size - 1u);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void out_line(hg_runtime_t *rt, const char *line, int n)
{
    if (n > 0 && rt->emit != NULL) {
        rt->emit(rt->emit_ctx, line, (size_t)n);
    }
}

static void caption(hg_runtime_t *rt, const char *text)
{
    char line[LINE_MAX_LEN];
    out_line(rt, line, hg_json_caption(line, sizeof(line), rt->world.now_ms, text));
}

static void reset_world(hg_runtime_t *rt, const hg_timing_t *cfg)
{
    rt->cfg = cfg;
    hg_world_init(&rt->world, cfg);
    rt->violations = 0;
    rt->ticks = 0;
}

void hg_rt_init(hg_runtime_t *rt, const char *source, const char *platform,
                const char *scenario_dir, hg_emit_fn emit, void *ctx)
{
    memset(rt, 0, sizeof(*rt));
    copy_str(rt->source, sizeof(rt->source), source);
    copy_str(rt->platform, sizeof(rt->platform), platform);
    copy_str(rt->scn_dir, sizeof(rt->scn_dir), scenario_dir);
    rt->emit = emit;
    rt->emit_ctx = ctx;
    reset_world(rt, &HG_TIMING_DEMO);
}

void hg_rt_hello(hg_runtime_t *rt)
{
    char line[LINE_MAX_LEN];
    out_line(rt, line, hg_json_hello(line, sizeof(line), rt->source,
                                 rt->platform, rt->cfg->name));
    out_line(rt, line, hg_json_state(line, sizeof(line), &rt->world));
}

/* ---- scenarios ---------------------------------------------------------- */

/* "driveway_hijack", "01" and "01_driveway_hijack" all find
 * 01_driveway_hijack.scn. Names were already checked by cmd.c: only
 * a-z, 0-9 and '_', so they can never climb out of the directory. */
static bool name_matches(const char *file, const char *name)
{
    size_t fl = strlen(file);
    size_t nl = strlen(name);
    if (fl < 5u || strcmp(file + fl - 4u, ".scn") != 0) {
        return false;
    }
    fl -= 4u;
    if (fl == nl && strncmp(file, name, nl) == 0) {
        return true;
    }
    if (fl > nl && strncmp(file, name, nl) == 0 && file[nl] == '_') {
        return true; /* "01" -> "01_..." */
    }
    if (fl > nl && file[fl - nl - 1u] == '_' &&
        strncmp(file + fl - nl, name, nl) == 0) {
        return true; /* "driveway_hijack" -> "01_driveway_hijack" */
    }
    return false;
}

static int find_scenario(const hg_runtime_t *rt, const char *name,
                         char *path, size_t len)
{
    DIR *d = opendir(rt->scn_dir);
    if (d == NULL) {
        return -1;
    }
    int found = -1;
    const struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (name_matches(e->d_name, name)) {
            int n = snprintf(path, len, "%s/%s", rt->scn_dir, e->d_name);
            found = (n > 0 && (size_t)n < len) ? 0 : -1;
            break;
        }
    }
    closedir(d);
    return found;
}

static int start_scenario(hg_runtime_t *rt, const char *name, char *err,
                          size_t err_len)
{
    char path[256];
    if (find_scenario(rt, name, path, sizeof(path)) != 0) {
        snprintf(err, err_len, "no scenario called '%s'", name);
        return -1;
    }
    if (hg_scenario_load(path, &rt->scn, err, err_len) != 0) {
        return -1;
    }
    const hg_timing_t *cfg = hg_timing_by_name(rt->scn.timing);
    reset_world(rt, cfg != NULL ? cfg : &HG_TIMING_DEMO);
    rt->playing = true;
    rt->next_step = 0;
    rt->scn_start_ms = rt->world.now_ms;
    hg_rt_hello(rt);
    caption(rt, rt->scn.title);
    return 0;
}

static void play_due_steps(hg_runtime_t *rt)
{
    uint64_t t = rt->world.now_ms - rt->scn_start_ms;
    while (rt->next_step < rt->scn.n_steps &&
           rt->scn.steps[rt->next_step].t_ms <= t) {
        const hg_cmd_t *c = &rt->scn.steps[rt->next_step].cmd;
        if (c->kind == HG_CMD_CAPTION) {
            caption(rt, c->text);
        } else if (c->kind == HG_CMD_RESET) {
            reset_world(rt, rt->cfg);
        } else {
            (void)hg_world_apply(&rt->world, c);
        }
        rt->next_step++;
    }
    if (t >= rt->scn.end_ms) {
        rt->playing = false;
        caption(rt, "Scenario finished. The car is live: send commands.");
    }
}

/* ---- commands ----------------------------------------------------------- */

int hg_rt_command(hg_runtime_t *rt, const char *line, char *err,
                  size_t err_len)
{
    hg_cmd_t c;
    if (hg_cmd_parse(line, &c, err, err_len) != 0) {
        return -1;
    }
    switch (c.kind) {
    case HG_CMD_SCENARIO:
        return start_scenario(rt, c.text, err, err_len);
    case HG_CMD_SCENARIO_STOP:
        rt->playing = false;
        caption(rt, "Scenario stopped.");
        return 0;
    case HG_CMD_TIMING: {
        const hg_timing_t *cfg = hg_timing_by_name(c.text);
        if (cfg == NULL) {
            snprintf(err, err_len, "unknown timing '%s'", c.text);
            return -1;
        }
        rt->playing = false;
        reset_world(rt, cfg);
        hg_rt_hello(rt);
        return 0;
    }
    case HG_CMD_RESET:
        rt->playing = false;
        reset_world(rt, rt->cfg);
        hg_rt_hello(rt);
        return 0;
    case HG_CMD_CAPTION:
        caption(rt, c.text);
        return 0;
    default:
        if (!hg_world_apply(&rt->world, &c)) {
            snprintf(err, err_len, "command not handled");
            return -1;
        }
        return 0;
    }
}

void hg_rt_panic(hg_runtime_t *rt, bool down)
{
    if (down) {
        rt->world.pending.panic_down = true;
    } else {
        rt->world.pending.panic_up = true;
    }
}

/* ---- ticking ------------------------------------------------------------ */

static void emit_tick(hg_runtime_t *rt, const hg_tick_report_t *r)
{
    char line[LINE_MAX_LEN];
    const hg_world_t *w = &rt->world;
    for (unsigned i = 0; i < w->out.n_events; i++) {
        const hg_event_t *ev = &w->out.events[i];
        if (ev->kind == HG_EV_ALERT) {
            continue;   /* sent below as a full alert, with its delivery */
        }
        out_line(rt, line, hg_json_event(line, sizeof(line), w, ev));
    }
    for (unsigned i = 0; i < r->n_alerts; i++) {
        out_line(rt, line, hg_json_alert(line, sizeof(line), w, &r->alerts[i]));
    }
    if (r->violations > 0) {
        rt->violations += (uint32_t)r->violations;
        out_line(rt, line, hg_json_violation(line, sizeof(line),
                                         w->guard.last_ms, r->why));
    }
    if ((w->guard.last_ms % 100u) == 0u) {
        out_line(rt, line, hg_json_state(line, sizeof(line), w));
    }
}

void hg_rt_tick(hg_runtime_t *rt)
{
    hg_tick_report_t r;
    if (rt->playing) {
        play_due_steps(rt);
    }
    hg_world_tick(&rt->world, &r);
    rt->ticks++;
    emit_tick(rt, &r);
}

void hg_rt_latency(hg_runtime_t *rt, const char *what, double micros)
{
    char line[LINE_MAX_LEN];
    out_line(rt, line, hg_json_latency(line, sizeof(line), rt->world.now_ms,
                                   what, micros));
}
