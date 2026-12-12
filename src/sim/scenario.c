/*
 * scenario.c - I read story files. Each line is a timed command, a setting
 * or an expectation. I refuse anything I do not understand, with the line
 * number, so a typo in a scenario can never silently pass in CI.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scenario.h"

static const char *const EXPECT_NAMES[HG_EXPECT_KIND_COUNT] = {
    "end_mode", "ever_mode", "never_mode", "ever_alert", "never_alert",
    "ever_siren", "never_siren", "ever_spray", "never_spray",
};

const char *hg_expect_name(hg_expect_kind_t k)
{
    return ((unsigned)k < HG_EXPECT_KIND_COUNT) ? EXPECT_NAMES[k] : "?";
}

static int fail_line(char *err, size_t len, int line, const char *why)
{
    if (err != NULL && len > 0) {
        snprintf(err, len, "line %d: %s", line, why);
    }
    return -1;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
    return s;
}

static int find_expect(const char *word)
{
    for (int i = 0; i < (int)HG_EXPECT_KIND_COUNT; i++) {
        if (strcmp(EXPECT_NAMES[i], word) == 0) {
            return i;
        }
    }
    return -1;
}

static bool needs_mode(int k)
{
    return k == HG_EXPECT_END_MODE || k == HG_EXPECT_EVER_MODE ||
           k == HG_EXPECT_NEVER_MODE;
}

static bool needs_alert(int k)
{
    return k == HG_EXPECT_EVER_ALERT || k == HG_EXPECT_NEVER_ALERT;
}

static int parse_expect(char *rest, hg_scenario_t *scn, int line,
                        char *err, size_t el)
{
    char kind_word[24] = {0};
    char value_word[24] = {0};
    int n = sscanf(rest, "%23s %23s", kind_word, value_word);
    int k = (n >= 1) ? find_expect(kind_word) : -1;
    if (k < 0) {
        return fail_line(err, el, line, "unknown expectation");
    }
    if (scn->n_expects >= HG_SCN_MAX_EXPECTS) {
        return fail_line(err, el, line, "too many expectations");
    }
    hg_expect_t *e = &scn->expects[scn->n_expects];
    e->kind = (hg_expect_kind_t)k;
    e->line = line;
    e->value = 0;
    if (needs_mode(k) || needs_alert(k)) {
        e->value = needs_mode(k) ? hg_mode_parse(value_word)
                                 : hg_alert_parse(value_word);
        if (n < 2 || e->value < 0) {
            return fail_line(err, el, line, "unknown mode/alert name");
        }
    }
    scn->n_expects++;
    return 0;
}

static int parse_step(char *s, hg_scenario_t *scn, int line,
                      char *err, size_t el)
{
    char *end = NULL;
    double t = strtod(s, &end);
    if (end == s || t < 0.0 || t > 3600.0) {
        return fail_line(err, el, line, "expected '<seconds> <command>'");
    }
    if (scn->n_steps >= HG_SCN_MAX_STEPS) {
        return fail_line(err, el, line, "too many steps");
    }
    hg_step_t *st = &scn->steps[scn->n_steps];
    char why[64];
    if (hg_cmd_parse(trim(end), &st->cmd, why, sizeof(why)) != 0) {
        return fail_line(err, el, line, why);
    }
    st->t_ms = (uint32_t)(t * 1000.0 + 0.5);
    st->line = line;
    if (scn->n_steps > 0 && st->t_ms < scn->steps[scn->n_steps - 1].t_ms) {
        return fail_line(err, el, line, "steps must be in time order");
    }
    scn->n_steps++;
    return 0;
}

static int parse_line(char *s, hg_scenario_t *scn, int line,
                      char *err, size_t el)
{
    if (*s == '\0' || *s == '#') {
        return 0;
    }
    if (strncmp(s, "title ", 6) == 0) {
        snprintf(scn->title, sizeof(scn->title), "%s", trim(s + 6));
        return 0;
    }
    if (strncmp(s, "timing ", 7) == 0) {
        char *w = trim(s + 7);
        if (strcmp(w, "demo") != 0 && strcmp(w, "real") != 0) {
            return fail_line(err, el, line, "timing must be demo|real");
        }
        snprintf(scn->timing, sizeof(scn->timing), "%s", w);
        return 0;
    }
    if (strncmp(s, "end ", 4) == 0) {
        double t = strtod(s + 4, NULL);
        if (t <= 0.0 || t > 3600.0) {
            return fail_line(err, el, line, "end must be 0..3600 s");
        }
        scn->end_ms = (uint32_t)(t * 1000.0 + 0.5);
        return 0;
    }
    if (strncmp(s, "expect ", 7) == 0) {
        return parse_expect(s + 7, scn, line, err, el);
    }
    return parse_step(s, scn, line, err, el);
}

int hg_scenario_parse(const char *text, hg_scenario_t *scn,
                      char *err, size_t err_len)
{
    memset(scn, 0, sizeof(*scn));
    snprintf(scn->timing, sizeof(scn->timing), "demo");
    char buf[256];
    int line = 0;
    const char *p = text;
    while (*p != '\0') {
        line++;
        size_t n = strcspn(p, "\n");
        if (n >= sizeof(buf)) {
            return fail_line(err, err_len, line, "line too long");
        }
        memcpy(buf, p, n);
        buf[n] = '\0';
        if (parse_line(trim(buf), scn, line, err, err_len) != 0) {
            return -1;
        }
        p += n;
        if (*p == '\n') {
            p++;
        }
    }
    if (scn->end_ms == 0) {
        return fail_line(err, err_len, line, "missing 'end <seconds>'");
    }
    return 0;
}

int hg_scenario_load(const char *path, hg_scenario_t *scn,
                     char *err, size_t err_len)
{
    static char text[64 * 1024];
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        snprintf(err, err_len, "cannot open %s", path);
        return -1;
    }
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    int too_big = !feof(f);
    fclose(f);
    if (too_big) {
        snprintf(err, err_len, "%s is larger than 64 KB", path);
        return -1;
    }
    text[n] = '\0';
    return hg_scenario_parse(text, scn, err, err_len);
}
