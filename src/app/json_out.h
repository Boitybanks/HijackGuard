/*
 * json_out.h - the event stream the dashboard reads (BUILD_BRIEF 5.2).
 * One JSON object per line. Every function returns the length written,
 * or -1 if the buffer was too small (the line is then not sent).
 */
#ifndef HG_JSON_OUT_H
#define HG_JSON_OUT_H

#include <stddef.h>
#include <stdint.h>

#include "world.h"

int hg_json_hello(char *buf, size_t len, const char *source,
                  const char *platform, const char *timing);
int hg_json_state(char *buf, size_t len, const hg_world_t *w);
int hg_json_event(char *buf, size_t len, const hg_world_t *w,
                  const hg_event_t *ev);
int hg_json_alert(char *buf, size_t len, const hg_world_t *w,
                  const hg_alert_report_t *a);
int hg_json_caption(char *buf, size_t len, uint64_t t_ms, const char *text);
int hg_json_violation(char *buf, size_t len, uint64_t t_ms, const char *why);
int hg_json_latency(char *buf, size_t len, uint64_t t_ms, const char *what,
                    double micros);

#endif /* HG_JSON_OUT_H */
