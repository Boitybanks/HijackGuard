/*
 * cmd.c - I am the gatekeeper for commands. I accept exactly the grammar
 * in BUILD_BRIEF 5.1 and reject everything else, so a bad line from the
 * network can never reach the car's logic.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "hg_types.h"

#define MAX_TOKENS 5
#define TOKEN_MAX  40

typedef struct {
    char words[MAX_TOKENS][TOKEN_MAX];
    int  count;
    const char *rest_after_first; /* for "caption <text>" */
} tokens_t;

static int fail(char *err, size_t err_len, const char *msg)
{
    if (err != NULL && err_len > 0) {
        snprintf(err, err_len, "%s", msg);
    }
    return -1;
}

/* Copy a token into a fixed-size field, cutting it to fit. */
static void copy_text(char *dst, size_t size, const char *src)
{
    size_t n = strnlen(src, size - 1u);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool printable_ascii(const char *line)
{
    for (const char *p = line; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r' || ch == '\n') {
            continue;
        }
        if (ch < 0x20u || ch > 0x7eu) {
            return false;
        }
    }
    return true;
}

static const char *skip_spaces(const char *p)
{
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

static int tokenize(const char *line, tokens_t *t)
{
    memset(t, 0, sizeof(*t));
    const char *p = skip_spaces(line);
    while (*p != '\0' && *p != '\r' && *p != '\n') {
        if (t->count == MAX_TOKENS) {
            return -1;
        }
        int n = 0;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' &&
               *p != '\n') {
            if (n + 1 >= TOKEN_MAX) {
                return -1;
            }
            t->words[t->count][n++] = *p++;
        }
        t->words[t->count][n] = '\0';
        t->count++;
        p = skip_spaces(p);
        if (t->count == 1) {
            t->rest_after_first = p;
        }
    }
    return 0;
}

static bool is(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/* Parse "on"/"off" style pairs. Returns 1, 0, or -1. */
static int pair(const char *w, const char *yes, const char *no)
{
    if (is(w, yes)) {
        return 1;
    }
    if (is(w, no)) {
        return 0;
    }
    return -1;
}

static bool parse_float(const char *w, float lo, float hi, float *out)
{
    char *end = NULL;
    double v = strtod(w, &end);
    if (end == w || *end != '\0' || v < (double)lo || v > (double)hi) {
        return false;
    }
    *out = (float)v;
    return true;
}

static bool parse_int(const char *w, int lo, int hi, int *out)
{
    char *end = NULL;
    long v = strtol(w, &end, 10);
    if (end == w || *end != '\0' || v < lo || v > hi) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool valid_name(const char *w)
{
    size_t n = strlen(w);
    if (n == 0 || n > 31) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)w[i];
        if (!(islower(ch) || isdigit(ch) || ch == '_')) {
            return false;
        }
    }
    return true;
}

static int parse_two(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    const char *verb = t->words[0];
    const char *arg = t->words[1];
    if (is(verb, "thumb")) {
        c->kind = HG_CMD_THUMB;
        c->a = hg_thumb_parse(arg);
        return (c->a > 0) ? 0 : fail(err, el, "unknown thumb");
    }
    if (is(verb, "panic")) {
        c->kind = HG_CMD_PANIC;
        c->on = pair(arg, "down", "up");
        return (c->on >= 0) ? 0 : fail(err, el, "panic needs down|up");
    }
    if (is(verb, "camera")) {
        c->kind = HG_CMD_CAMERA;
        c->on = pair(arg, "covered", "clear");
        return (c->on >= 0) ? 0 : fail(err, el, "camera needs covered|clear");
    }
    if (is(verb, "boot") || is(verb, "jam") || is(verb, "gps")) {
        c->kind = is(verb, "boot") ? HG_CMD_BOOT
                : is(verb, "jam")  ? HG_CMD_JAM : HG_CMD_GPS;
        c->on = pair(arg, "on", "off");
        return (c->on >= 0) ? 0 : fail(err, el, "needs on|off");
    }
    if (is(verb, "drive")) {
        c->kind = HG_CMD_DRIVE;
        return parse_float(arg, 0.0f, 160.0f, &c->f)
                   ? 0 : fail(err, el, "drive needs 0..160 km/h");
    }
    if (is(verb, "engine")) {
        c->kind = HG_CMD_ENGINE_OFF;
        return is(arg, "off") ? 0 : fail(err, el, "only 'engine off'");
    }
    if (is(verb, "pin")) {
        c->kind = HG_CMD_PIN;
        c->on = pair(arg, "ok", "bad");
        return (c->on >= 0) ? 0 : fail(err, el, "pin needs ok|bad");
    }
    if (is(verb, "app")) {
        c->kind = HG_CMD_APP_UNLOCK;
        return is(arg, "unlock") ? 0 : fail(err, el, "only 'app unlock'");
    }
    if (is(verb, "boxin")) {
        c->kind = HG_CMD_BOXIN_CLEAR;
        return is(arg, "clear") ? 0 : fail(err, el, "boxin needs 3 values");
    }
    if (is(verb, "timing")) {
        c->kind = HG_CMD_TIMING;
        snprintf(c->text, sizeof(c->text), "%s", arg);
        return (is(arg, "demo") || is(arg, "real"))
                   ? 0 : fail(err, el, "timing needs demo|real");
    }
    if (is(verb, "scenario")) {
        c->kind = is(arg, "stop") ? HG_CMD_SCENARIO_STOP : HG_CMD_SCENARIO;
        snprintf(c->text, sizeof(c->text), "%s", arg);
        return valid_name(arg) ? 0 : fail(err, el, "bad scenario name");
    }
    return fail(err, el, "unknown command");
}

#define HG_ADULT_KG 70.0f

static bool valid_word(const char *w, size_t max, bool upper_ok)
{
    size_t n = strlen(w);
    if (n == 0 || n > max) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)w[i];
        bool ok = islower(ch) || isdigit(ch) || (upper_ok && isupper(ch));
        if (!ok) {
            return false;
        }
    }
    return true;
}

/* seat <seat> <on|off|kg>: "on" is an average adult (70 kg). */
static int parse_seat(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    const char *v = t->words[2];
    c->kind = HG_CMD_SEAT;
    if (is(v, "on") || is(v, "off")) {
        c->f = is(v, "on") ? HG_ADULT_KG : 0.0f;
    } else if (!parse_float(v, 0.0f, 250.0f, &c->f)) {
        return fail(err, el, "seat needs on|off|0..250 kg");
    }
    c->on = c->f >= 10.0f;
    return 0;
}

static int parse_three(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    const char *verb = t->words[0];
    if (is(verb, "getaway")) {
        c->kind = HG_CMD_GETAWAY;
        if (!valid_word(t->words[1], 10, true) ||
            !valid_word(t->words[2], 11, false)) {
            return fail(err, el, "getaway <PLATE> <colour>");
        }
        copy_text(c->text, sizeof(c->text), t->words[1]);
        copy_text(c->text2, sizeof(c->text2), t->words[2]);
        return 0;
    }
    if (is(verb, "profile")) {
        c->kind = HG_CMD_PROFILE;
        c->on = pair(t->words[1], "owner", "family");
        if (c->on < 0 || !parse_float(t->words[2], 10.0f, 250.0f, &c->f)) {
            return fail(err, el, "profile <owner|family> <10..250 kg>");
        }
        return 0;
    }
    if (!is(verb, "seat") && !is(verb, "door")) {
        return fail(err, el, "unknown command");
    }
    c->a = hg_seat_parse(t->words[1]);
    if (c->a < 0) {
        return fail(err, el, "unknown seat");
    }
    if (is(verb, "seat")) {
        return parse_seat(t, c, err, el);
    }
    c->kind = HG_CMD_DOOR;
    c->on = pair(t->words[2], "open", "closed");
    return (c->on >= 0) ? 0 : fail(err, el, "door needs open|closed");
}

static int parse_outside(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    c->kind = HG_CMD_OUTSIDE;
    if (!parse_int(t->words[1], 0, 9, &c->a) ||
        !parse_int(t->words[2], 0, 9, &c->b) ||
        !parse_int(t->words[3], 0, 9, &c->c) ||
        (t->count == 5 && !parse_int(t->words[4], 0, 9, &c->d))) {
        return fail(err, el, "outside <people> <faces> <masked> [armed], each 0..9");
    }
    return 0;
}

static int parse_boxin(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    c->kind = HG_CMD_BOXIN;
    if (!parse_float(t->words[1], 0.0f, 50.0f, &c->f)) {
        return fail(err, el, "boxin gap must be 0..50 m");
    }
    if (!parse_int(t->words[2], 0, 1, &c->on)) {
        return fail(err, el, "boxin rear_stopped must be 0|1");
    }
    if (!parse_int(t->words[3], 0, 9, &c->a)) {
        return fail(err, el, "boxin people must be 0..9");
    }
    return 0;
}

static int parse_caption(const tokens_t *t, hg_cmd_t *c, char *err, size_t el)
{
    const char *text = t->rest_after_first;
    size_t n = strcspn(text, "\r\n");
    size_t max = (c->kind == HG_CMD_CLOTHING) ? 40u : sizeof(c->text) - 1u;
    if (n == 0 || n > max) {
        return fail(err, el, "free text too short or too long");
    }
    memcpy(c->text, text, n);
    c->text[n] = '\0';
    return 0;
}

int hg_cmd_parse(const char *line, hg_cmd_t *out, char *err, size_t err_len)
{
    memset(out, 0, sizeof(*out));
    if (line == NULL || strlen(line) > HG_CMD_LINE_MAX) {
        return fail(err, err_len, "line too long");
    }
    if (!printable_ascii(line)) {
        return fail(err, err_len, "non-ASCII input");
    }
    const char *p = skip_spaces(line);
    bool caption = strncmp(p, "caption ", 8) == 0;
    bool clothing = strncmp(p, "clothing ", 9) == 0;
    if (caption || clothing) {
        tokens_t t;
        memset(&t, 0, sizeof(t));
        t.rest_after_first = skip_spaces(p + (caption ? 8 : 9));
        out->kind = caption ? HG_CMD_CAPTION : HG_CMD_CLOTHING;
        return parse_caption(&t, out, err, err_len);
    }
    tokens_t t;
    if (tokenize(line, &t) != 0) {
        return fail(err, err_len, "too many or too long words");
    }
    switch (t.count) {
    case 1:
        out->kind = HG_CMD_RESET;
        return is(t.words[0], "reset") ? 0 : fail(err, err_len, "unknown command");
    case 2:
        return parse_two(&t, out, err, err_len);
    case 3:
        return parse_three(&t, out, err, err_len);
    case 4:
        if (is(t.words[0], "boxin")) {
            return parse_boxin(&t, out, err, err_len);
        }
        if (is(t.words[0], "outside")) {
            return parse_outside(&t, out, err, err_len);
        }
        return fail(err, err_len, "unknown command");
    case 5:
        if (is(t.words[0], "outside")) {
            return parse_outside(&t, out, err, err_len);
        }
        return fail(err, err_len, "unknown command");
    default:
        return fail(err, err_len, "empty or malformed command");
    }
}

static const char *onoff(int v, const char *yes, const char *no)
{
    return v ? yes : no;
}

int hg_cmd_format(const hg_cmd_t *c, char *buf, size_t len)
{
    switch (c->kind) {
    case HG_CMD_THUMB:
        return snprintf(buf, len, "thumb %s", hg_thumb_name((hg_thumb_t)c->a));
    case HG_CMD_PANIC:
        return snprintf(buf, len, "panic %s", onoff(c->on, "down", "up"));
    case HG_CMD_SEAT:
        return snprintf(buf, len, "seat %s %.0f", hg_seat_name((hg_seat_t)c->a),
                        (double)c->f);
    case HG_CMD_DOOR:
        return snprintf(buf, len, "door %s %s", hg_seat_name((hg_seat_t)c->a),
                        onoff(c->on, "open", "closed"));
    case HG_CMD_BOOT:
        return snprintf(buf, len, "boot %s", onoff(c->on, "on", "off"));
    case HG_CMD_DRIVE:
        return snprintf(buf, len, "drive %.0f", (double)c->f);
    case HG_CMD_ENGINE_OFF:
        return snprintf(buf, len, "engine off");
    case HG_CMD_PIN:
        return snprintf(buf, len, "pin %s", onoff(c->on, "ok", "bad"));
    case HG_CMD_APP_UNLOCK:
        return snprintf(buf, len, "app unlock");
    case HG_CMD_JAM:
        return snprintf(buf, len, "jam %s", onoff(c->on, "on", "off"));
    case HG_CMD_GPS:
        return snprintf(buf, len, "gps %s", onoff(c->on, "on", "off"));
    case HG_CMD_BOXIN:
        return snprintf(buf, len, "boxin %.1f %d %d", (double)c->f, c->on, c->a);
    case HG_CMD_BOXIN_CLEAR:
        return snprintf(buf, len, "boxin clear");
    case HG_CMD_SCENARIO:
        return snprintf(buf, len, "scenario %s", c->text);
    case HG_CMD_SCENARIO_STOP:
        return snprintf(buf, len, "scenario stop");
    case HG_CMD_TIMING:
        return snprintf(buf, len, "timing %s", c->text);
    case HG_CMD_RESET:
        return snprintf(buf, len, "reset");
    case HG_CMD_CAPTION:
        return snprintf(buf, len, "caption %s", c->text);
    case HG_CMD_OUTSIDE:
        return snprintf(buf, len, "outside %d %d %d %d", c->a, c->b, c->c, c->d);
    case HG_CMD_GETAWAY:
        return snprintf(buf, len, "getaway %s %s", c->text, c->text2);
    case HG_CMD_CLOTHING:
        return snprintf(buf, len, "clothing %s", c->text);
    case HG_CMD_CAMERA:
        return snprintf(buf, len, "camera %s",
                        onoff(c->on, "covered", "clear"));
    case HG_CMD_PROFILE:
        return snprintf(buf, len, "profile %s %.0f",
                        onoff(c->on, "owner", "family"), (double)c->f);
    default:
        return snprintf(buf, len, "?");
    }
}
