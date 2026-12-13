/*
 * hg_sim.c - a console for poking the car from a QNX shell.
 *
 * Type a command per line (the same language the dashboard and scenario
 * files use) or pass them with -c. "panic down" / "panic up" go to
 * hg_panic on the fast path; everything else goes to the core.
 *
 *   hg_sim                          interactive: one command per line
 *   hg_sim -c "scenario 01"         send one command and exit
 *   hg_sim -c "seat driver on" -c "thumb owner" -c "drive 40"
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "hg_ipc.h"

static int run_line(char *line)
{
    size_t n = strcspn(line, "\r\n");
    line[n] = '\0';
    if (n == 0 || line[0] == '#') {
        return 0;
    }
    char why[160];
    if (hg_route_line(line, why, sizeof(why)) != 0) {
        fprintf(stderr, "  rejected: %s\n", why);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    int failures = 0;
    int sent = 0;
    int opt;
    while ((opt = getopt(argc, argv, "c:")) != -1) {
        if (opt != 'c') {
            fprintf(stderr, "usage: hg_sim [-c command]...\n");
            return 2;
        }
        char line[256];
        snprintf(line, sizeof(line), "%s", optarg);
        failures += run_line(line);
        sent++;
    }
    if (sent > 0) {
        return failures ? 1 : 0;
    }

    bool tty = isatty(STDIN_FILENO);
    char line[256];
    for (;;) {
        if (tty) {
            fputs("hijackguard> ", stdout);
            fflush(stdout);
        }
        if (fgets(line, sizeof(line), stdin) == NULL) {
            break;
        }
        if (strcmp(line, "quit\n") == 0 || strcmp(line, "exit\n") == 0) {
            break;
        }
        failures += run_line(line);
    }
    return failures ? 1 : 0;
}
