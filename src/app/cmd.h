/*
 * cmd.h - the command language (BUILD_BRIEF section 5.1).
 *
 * One command per line, lowercase words, ASCII only. The dashboard, the
 * scenario files and the QNX gateway all speak it, and nothing else gets
 * through: anything that does not parse is rejected.
 */
#ifndef HG_CMD_H
#define HG_CMD_H

#include <stddef.h>

#define HG_CMD_LINE_MAX 200
#define HG_CMD_TEXT_MAX 161

typedef enum {
    HG_CMD_THUMB = 0,     /* thumb <owner|family|guest|guest_expired|duress|unknown> */
    HG_CMD_PANIC,         /* panic <down|up>                                 */
    HG_CMD_SEAT,          /* seat <driver|front|rear_left|rear_right> <on|off|kg> */
    HG_CMD_DOOR,          /* door <seat> <open|closed>                       */
    HG_CMD_BOOT,          /* boot <on|off>   person detected in the boot     */
    HG_CMD_DRIVE,         /* drive <kmh 0..160>   speed the driver wants     */
    HG_CMD_ENGINE_OFF,    /* engine off                                      */
    HG_CMD_PIN,           /* pin <ok|bad>                                    */
    HG_CMD_APP_UNLOCK,    /* app unlock                                      */
    HG_CMD_JAM,           /* jam <on|off>    cellular jammer                 */
    HG_CMD_GPS,           /* gps <on|off>    off = GPS jammer                */
    HG_CMD_BOXIN,         /* boxin <gap_m> <rear_stopped 0|1> <people_out 0..9> */
    HG_CMD_BOXIN_CLEAR,   /* boxin clear                                     */
    HG_CMD_SCENARIO,      /* scenario <name>                                 */
    HG_CMD_SCENARIO_STOP, /* scenario stop                                   */
    HG_CMD_TIMING,        /* timing <demo|real>                              */
    HG_CMD_RESET,         /* reset                                           */
    HG_CMD_CAPTION,       /* caption <free text>  (scenario narration)       */
    HG_CMD_OUTSIDE,       /* outside <people> <faces> <masked>  vision AI    */
    HG_CMD_GETAWAY,       /* getaway <PLATE> <colour>   the car behind       */
    HG_CMD_CLOTHING,      /* clothing <free text>       what they wear       */
    HG_CMD_CAMERA,        /* camera <covered|clear>     cabin camera lens    */
    HG_CMD_PROFILE,       /* profile <owner|family> <kg> registered weights  */
    HG_CMD_KIND_COUNT
} hg_cmd_kind_t;

typedef struct {
    hg_cmd_kind_t kind;
    int           a;      /* thumb, seat index, or people count     */
    int           b;      /* faces (outside)                        */
    int           c;      /* masked (outside)                       */
    int           d;      /* armed (outside)                        */
    int           on;     /* on/off, open/closed, down/up, ok/bad   */
    float         f;      /* drive speed, box-in gap or weight (kg) */
    char          text[HG_CMD_TEXT_MAX]; /* scenario/timing/caption */
    char          text2[16];             /* getaway car colour      */
} hg_cmd_t;

/* Returns 0 on success, -1 on error (with a reason in err). */
int hg_cmd_parse(const char *line, hg_cmd_t *out, char *err, size_t err_len);

/* Writes the canonical text of a command back out (for logs/echo). */
int hg_cmd_format(const hg_cmd_t *c, char *buf, size_t len);

#endif /* HG_CMD_H */
