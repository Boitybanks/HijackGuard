/*
 * hg_gateway.c - the bridge between QNX and the dashboard.
 *
 * I listen on a TCP port. Listeners (the dashboard through host/bridge,
 * and hg_recorder.py) send me command lines and I stream every one of
 * them all of the core's JSON lines. Up to four listeners at once.
 *
 *   hg_gateway [-p port]       default port 7070, all interfaces
 *
 * Demo only: there is no login, so anyone who can reach the port can
 * drive the simulated car. Every line still goes through the strict
 * command parser, and the guard itself never trusts what it is told.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "hg_ipc.h"

#define IN_LINE_MAX 256

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* SIGPIPE is ignored in main() as well */
#endif

typedef struct {
    int             fd;
    pthread_mutex_t write_lock;
    atomic_bool     gone;
} client_t;

/* ---- writing to the dashboard ------------------------------------------- */

static bool write_all(client_t *c, const char *p, size_t n)
{
    pthread_mutex_lock(&c->write_lock);
    while (n > 0 && !atomic_load(&c->gone)) {
        ssize_t w = send(c->fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) {
                continue;
            }
            atomic_store(&c->gone, true);
            break;
        }
        p += w;
        n -= (size_t)w;
    }
    pthread_mutex_unlock(&c->write_lock);
    return !atomic_load(&c->gone);
}

/* Errors go back as JSON; anything odd in the text becomes '?'. */
static void write_error(client_t *c, const char *why)
{
    char safe[128];
    size_t i = 0;
    for (; why[i] != '\0' && i < sizeof(safe) - 1u; i++) {
        char ch = why[i];
        safe[i] = (ch >= 32 && ch < 127 && ch != '"' && ch != '\\') ? ch : '?';
    }
    safe[i] = '\0';
    char line[200];
    int n = snprintf(line, sizeof(line),
                     "{\"t\":0,\"ev\":\"error\",\"why\":\"%s\"}\n", safe);
    if (n > 0) {
        write_all(c, line, (size_t)n);
    }
}

/* ---- reading commands --------------------------------------------------- */

static void handle_line(client_t *c, char *line)
{
    size_t n = strlen(line);
    if (n > 0 && line[n - 1u] == '\r') {
        line[--n] = '\0';
    }
    if (n == 0) {
        return;
    }
    char why[160];
    if (hg_route_line(line, why, sizeof(why)) != 0) {
        write_error(c, why);
    }
}

static void *reader_thread(void *arg)
{
    client_t *c = arg;
    char buf[IN_LINE_MAX];
    size_t used = 0;
    bool skipping = false;   /* inside a line that was too long */
    while (!atomic_load(&c->gone)) {
        ssize_t r = recv(c->fd, buf + used, sizeof(buf) - used - 1u, 0);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
        used += (size_t)r;
        buf[used] = '\0';
        char *start = buf;
        char *nl;
        while ((nl = strchr(start, '\n')) != NULL) {
            *nl = '\0';
            if (!skipping) {
                handle_line(c, start);
            }
            skipping = false;
            start = nl + 1;
        }
        used = (size_t)(buf + used - start);
        memmove(buf, start, used);
        if (used == sizeof(buf) - 1u) {
            write_error(c, "line too long");
            skipping = true;
            used = 0;
        }
    }
    atomic_store(&c->gone, true);
    shutdown(c->fd, SHUT_RDWR);
    return NULL;
}

/* ---- the listeners --------------------------------------------------------
 *
 * Up to MAX_CLIENTS listeners at once: usually the dashboard (through the
 * bridge on the PC) and hg_recorder.py (the evidence recorder on QNX).
 * One pump thread hands every line to all of them. A listener that stops
 * reading for SEND_TIMEOUT_S is dropped, so it can't hold up the others,
 * and the core never waits on any of us.
 */

#define MAX_CLIENTS    4
#define SEND_TIMEOUT_S 2

typedef struct {
    client_t  c;
    pthread_t reader;
    bool      used;
} slot_t;

static slot_t          g_slots[MAX_CLIENTS];
static pthread_mutex_t g_slots_lock = PTHREAD_MUTEX_INITIALIZER;

/* Free the slots of listeners that left. Call with g_slots_lock held. */
static void reap_gone(void)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        slot_t *s = &g_slots[i];
        if (s->used && atomic_load(&s->c.gone)) {
            shutdown(s->c.fd, SHUT_RDWR);   /* wakes its reader thread */
            pthread_join(s->reader, NULL);
            pthread_mutex_destroy(&s->c.write_lock);
            close(s->c.fd);
            s->used = false;
            fputs("hg_gateway: a listener left", stderr);
            fputc('\n', stderr);
        }
    }
}

static void broadcast(const char *p, size_t n)
{
    pthread_mutex_lock(&g_slots_lock);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_slots[i].used && !atomic_load(&g_slots[i].c.gone)) {
            (void)write_all(&g_slots[i].c, p, n);
        }
    }
    reap_gone();
    pthread_mutex_unlock(&g_slots_lock);
}

static void broadcast_error(const char *why)
{
    pthread_mutex_lock(&g_slots_lock);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_slots[i].used && !atomic_load(&g_slots[i].c.gone)) {
            write_error(&g_slots[i].c, why);
        }
    }
    pthread_mutex_unlock(&g_slots_lock);
}

static void *pump_thread(void *arg)
{
    int core = *(int *)arg;
    static hg_reply_lines_t lines;
    hg_msg_wait_t want = {.type = HG_MSG_WAIT_LINES, .max_bytes = HG_LINES_MAX};
    for (;;) {
        if (MsgSend(core, &want, sizeof(want), &lines, sizeof(lines)) == -1) {
            broadcast_error("lost the core");
            sleep(1);
            continue;
        }
        if (lines.len > HG_LINES_MAX) {
            continue;
        }
        if (lines.dropped > 0) {
            broadcast_error("a listener was too slow: some lines were dropped");
        }
        broadcast(lines.data, lines.len);
    }
    return NULL;
}

/* A new listener: give it a slot, its own reader, and a fresh picture. */
static void add_listener(int fd, int core)
{
    struct timeval tv = {.tv_sec = SEND_TIMEOUT_S, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    pthread_mutex_lock(&g_slots_lock);
    reap_gone();
    slot_t *s = NULL;
    for (int i = 0; i < MAX_CLIENTS && s == NULL; i++) {
        if (!g_slots[i].used) {
            s = &g_slots[i];
        }
    }
    if (s == NULL) {
        pthread_mutex_unlock(&g_slots_lock);
        static const char full[] =
            "{\"t\":0,\"ev\":\"error\",\"why\":\"gateway full\"}\n";
        (void)send(fd, full, sizeof(full) - 1u, MSG_NOSIGNAL);
        close(fd);
        return;
    }
    s->c.fd = fd;
    pthread_mutex_init(&s->c.write_lock, NULL);
    atomic_store(&s->c.gone, false);
    if (pthread_create(&s->reader, NULL, reader_thread, &s->c) != 0) {
        pthread_mutex_destroy(&s->c.write_lock);
        close(fd);
        pthread_mutex_unlock(&g_slots_lock);
        return;
    }
    s->used = true;
    pthread_mutex_unlock(&g_slots_lock);

    uint16_t hello = HG_MSG_HELLO;   /* everyone gets hello + full state */
    (void)MsgSend(core, &hello, sizeof(hello), NULL, 0);
}

/* ---- main --------------------------------------------------------------- */

static int listen_on(int port)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        return -1;
    }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(s, 4) != 0) {
        close(s);
        return -1;
    }
    return s;
}

int main(int argc, char **argv)
{
    int port = 7070;
    int opt;
    while ((opt = getopt(argc, argv, "p:")) != -1) {
        if (opt == 'p') {
            port = atoi(optarg);
        } else {
            fprintf(stderr, "usage: hg_gateway [-p port]\n");
            return 2;
        }
    }
    if (port < 1 || port > 65535) {
        fprintf(stderr, "hg_gateway: bad port\n");
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);   /* a vanished dashboard is not a crash */
    int core = hg_connect(HG_NAME_CORE, 5000);
    if (core == -1) {
        fprintf(stderr, "hg_gateway: hg_core is not running\n");
        return 1;
    }
    int ls = listen_on(port);
    if (ls < 0) {
        perror("hg_gateway: listen");
        return 1;
    }
    static int core_coid;
    core_coid = core;
    pthread_t pump;
    if (pthread_create(&pump, NULL, pump_thread, &core_coid) != 0) {
        perror("hg_gateway: pump thread");
        return 1;
    }
    fprintf(stderr, "hg_gateway: listening on port %d (up to %d listeners)\n",
            port, MAX_CLIENTS);
    for (;;) {
        struct sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        int fd = accept(ls, (struct sockaddr *)&peer, &plen);
        if (fd < 0) {
            continue;
        }
        char ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
        fprintf(stderr, "hg_gateway: listener joined from %s\n", ip);
        add_listener(fd, core);
    }
}
