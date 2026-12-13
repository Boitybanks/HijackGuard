/*
 * hg_hostd.c - HijackGuard on an ordinary PC, with the dashboard.
 *
 * I run the same runtime the QNX core runs (src/app/runtime.c) on a
 * 50 ms clock, and serve the dashboard to a web browser:
 *
 *   GET  /            the dashboard (files from host/dashboard)
 *   GET  /events      live JSON lines as Server-Sent Events
 *   POST /cmd         one command line in the body (needs X-HG: 1)
 *
 *   hg_hostd [-p port] [-a addr] [-d scenarios] [-w webdir] [-s scenario]
 *
 * One thread, one poll() loop, no libraries. By default I listen only on
 * 127.0.0.1, so nobody else on the network can drive the car. The X-HG
 * header stops other web pages from sending commands behind your back.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "runtime.h"

#define MAX_CLIENTS 16
#define REQ_MAX     4096
#define OUT_MAX     (256u * 1024u)
#define TICK_MS     50u
#define FILE_MAX    (200u * 1024u)

typedef struct {
    int    fd;              /* -1 = free slot                          */
    bool   sse;             /* subscribed to /events                   */
    bool   close_after;     /* close once everything is written        */
    size_t req_len;
    size_t out_len;
    char   req[REQ_MAX];
    char   out[OUT_MAX];
} client_t;

typedef struct {
    const char *web_dir;
    const char *addr;
    int         port;
} config_t;

static client_t              g_clients[MAX_CLIENTS];
static hg_runtime_t          g_rt;
static config_t              g_cfg;
static volatile sig_atomic_t g_quit;

/* ---- small helpers ------------------------------------------------------ */

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

static void drop_client(client_t *c)
{
    if (c->fd >= 0) {
        close(c->fd);
    }
    c->fd = -1;
    c->sse = false;
    c->close_after = false;
    c->req_len = 0;
    c->out_len = 0;
}

/* Queue bytes for a client. A client that falls this far behind is gone. */
static bool queue_out(client_t *c, const char *p, size_t n)
{
    if (c->out_len + n > sizeof(c->out)) {
        fprintf(stderr, "hg_hostd: dropping a slow client\n");
        drop_client(c);
        return false;
    }
    memcpy(c->out + c->out_len, p, n);
    c->out_len += n;
    return true;
}

static void flush_out(client_t *c)
{
    while (c->fd >= 0 && c->out_len > 0) {
        ssize_t w = send(c->fd, c->out, c->out_len, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                drop_client(c);
            }
            return;
        }
        memmove(c->out, c->out + w, c->out_len - (size_t)w);
        c->out_len -= (size_t)w;
    }
    if (c->fd >= 0 && c->out_len == 0 && c->close_after) {
        drop_client(c);
    }
}

/* ---- the runtime's lines go to every /events subscriber ----------------- */

static void on_line(void *ctx, const char *line, size_t len)
{
    (void)ctx;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &g_clients[i];
        if (c->fd >= 0 && c->sse) {
            if (queue_out(c, "data: ", 6) && queue_out(c, line, len)) {
                (void)queue_out(c, "\n\n", 2);
            }
        }
    }
}

/* ---- HTTP --------------------------------------------------------------- */

static void respond(client_t *c, int code, const char *status,
                    const char *type, const char *body, size_t len)
{
    char head[256];
    int n = snprintf(head, sizeof(head),
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\n"
                     "Content-Length: %zu\r\nCache-Control: no-store\r\n"
                     "X-Content-Type-Options: nosniff\r\n"
                     "Connection: close\r\n\r\n",
                     code, status, type, len);
    if (n > 0 && queue_out(c, head, (size_t)n)) {
        (void)queue_out(c, body, len);
    }
    c->close_after = true;
}

static void respond_text(client_t *c, int code, const char *status,
                         const char *msg)
{
    respond(c, code, status, "text/plain; charset=utf-8", msg, strlen(msg));
}

static const char *content_type(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (dot == NULL) {
        return NULL;
    }
    if (strcmp(dot, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(dot, ".js") == 0) return "text/javascript; charset=utf-8";
    if (strcmp(dot, ".css") == 0) return "text/css; charset=utf-8";
    if (strcmp(dot, ".svg") == 0) return "image/svg+xml";
    if (strcmp(dot, ".png") == 0) return "image/png";
    return NULL;
}

/* Only plain file names inside the web folder: no '/', no "..". */
static bool safe_name(const char *name)
{
    if (name[0] == '\0' || name[0] == '.') {
        return false;
    }
    for (const char *p = name; *p != '\0'; p++) {
        char ch = *p;
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
                  ch == '_' || ch == '-' || ch == '.';
        if (!ok) {
            return false;
        }
    }
    return strstr(name, "..") == NULL;
}

static void serve_file(client_t *c, const char *name)
{
    static char body[FILE_MAX];
    const char *type = content_type(name);
    if (!safe_name(name) || type == NULL) {
        respond_text(c, 404, "Not Found", "not found\n");
        return;
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", g_cfg.web_dir, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        respond_text(c, 404, "Not Found", "not found\n");
        return;
    }
    size_t n = fread(body, 1, sizeof(body), f);
    bool too_big = !feof(f);
    fclose(f);
    if (too_big) {
        respond_text(c, 500, "Internal Server Error", "file too big\n");
        return;
    }
    respond(c, 200, "OK", type, body, n);
}

static void start_events(client_t *c)
{
    static const char head[] =
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
        "Cache-Control: no-store\r\nConnection: keep-alive\r\n\r\n";
    if (queue_out(c, head, sizeof(head) - 1u)) {
        c->sse = true;
        hg_rt_hello(&g_rt);   /* everyone gets a fresh full picture */
    }
}

static void run_command(client_t *c, const char *body, size_t len)
{
    char line[HG_CMD_LINE_MAX + 1];
    if (len == 0 || len > HG_CMD_LINE_MAX) {
        respond_text(c, 400, "Bad Request", "{\"ok\":false,\"why\":\"length\"}");
        return;
    }
    memcpy(line, body, len);
    line[len] = '\0';
    line[strcspn(line, "\r\n")] = '\0';

    char why[160];
    char reply[256];
    if (hg_rt_command(&g_rt, line, why, sizeof(why)) != 0) {
        for (char *p = why; *p != '\0'; p++) {
            if (*p == '"' || *p == '\\' || *p < 32) {
                *p = '?';
            }
        }
        snprintf(reply, sizeof(reply), "{\"ok\":false,\"why\":\"%s\"}", why);
        respond(c, 400, "Bad Request", "application/json", reply,
                strlen(reply));
        return;
    }
    snprintf(reply, sizeof(reply), "{\"ok\":true}");
    respond(c, 200, "OK", "application/json", reply, strlen(reply));
}

/* Case-insensitive search for a header; returns its value or NULL. */
static const char *find_header(const char *head, const char *name)
{
    size_t nl = strlen(name);
    for (const char *p = strstr(head, "\r\n"); p != NULL;
         p = strstr(p + 2, "\r\n")) {
        if (strncasecmp(p + 2, name, nl) == 0 && p[2 + nl] == ':') {
            const char *v = p + 3 + nl;
            while (*v == ' ') {
                v++;
            }
            return v;
        }
    }
    return NULL;
}

/* Returns true when a whole request was handled (or rejected). */
static bool handle_request(client_t *c)
{
    c->req[c->req_len] = '\0';
    char *end = strstr(c->req, "\r\n\r\n");
    if (end == NULL) {
        if (c->req_len >= REQ_MAX - 1u) {
            respond_text(c, 431, "Request Header Fields Too Large", "big\n");
            return true;
        }
        return false;
    }
    size_t head_len = (size_t)(end - c->req) + 4u;
    char method[8] = "";
    char path[128] = "";
    if (sscanf(c->req, "%7s %127s", method, path) != 2) {
        respond_text(c, 400, "Bad Request", "bad request\n");
        return true;
    }
    char *q = strchr(path, '?');
    if (q != NULL) {
        *q = '\0';
    }
    *end = '\0';   /* headers end here for find_header */

    if (strcmp(method, "GET") == 0) {
        if (strcmp(path, "/events") == 0) {
            start_events(c);
        } else if (strcmp(path, "/") == 0) {
            serve_file(c, "index.html");
        } else {
            serve_file(c, path + 1);
        }
        return true;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/cmd") == 0) {
        const char *guard = find_header(c->req, "X-HG");
        const char *cl = find_header(c->req, "Content-Length");
        long len = cl ? strtol(cl, NULL, 10) : -1;
        if (guard == NULL || guard[0] != '1') {
            respond_text(c, 403, "Forbidden", "missing X-HG header\n");
            return true;
        }
        if (len < 0 || (size_t)len > REQ_MAX - head_len - 1u) {
            respond_text(c, 413, "Payload Too Large", "too long\n");
            return true;
        }
        if (c->req_len < head_len + (size_t)len) {
            *end = '\r';   /* body not here yet: put the request back */
            return false;
        }
        run_command(c, c->req + head_len, (size_t)len);
        return true;
    }
    respond_text(c, 405, "Method Not Allowed", "no\n");
    return true;
}

static void read_client(client_t *c)
{
    ssize_t r = recv(c->fd, c->req + c->req_len, REQ_MAX - 1u - c->req_len,
                     0);
    if (r == 0 || (r < 0 && errno != EINTR && errno != EAGAIN &&
                   errno != EWOULDBLOCK)) {
        drop_client(c);
        return;
    }
    if (r < 0 || c->sse) {
        return;   /* nothing new, or an /events client chatting: ignore */
    }
    c->req_len += (size_t)r;
    if (handle_request(c)) {
        c->req_len = 0;
    }
}

/* ---- sockets ------------------------------------------------------------ */

static int set_nonblock(int fd)
{
    int fl = fcntl(fd, F_GETFL, 0);
    return fl < 0 ? -1 : fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static int listen_on(const char *addr, int port)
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
    if (inet_pton(AF_INET, addr, &a.sin_addr) != 1 ||
        bind(s, (struct sockaddr *)&a, sizeof(a)) != 0 ||
        listen(s, 8) != 0 || set_nonblock(s) != 0) {
        close(s);
        return -1;
    }
    return s;
}

static void accept_all(int ls)
{
    for (;;) {
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) {
            return;
        }
        client_t *slot = NULL;
        for (int i = 0; i < MAX_CLIENTS && slot == NULL; i++) {
            if (g_clients[i].fd < 0) {
                slot = &g_clients[i];
            }
        }
        if (slot == NULL || set_nonblock(fd) != 0) {
            close(fd);
            continue;
        }
        drop_client(slot);
        slot->fd = fd;
    }
}

/* ---- main --------------------------------------------------------------- */

static void usage(void)
{
    fprintf(stderr, "usage: hg_hostd [-p port] [-a addr] [-d scenarios] "
                    "[-w webdir] [-s scenario]\n");
}

static void run_loop(int ls)
{
    uint64_t next = now_ms() + TICK_MS;
    while (!g_quit) {
        struct pollfd pf[MAX_CLIENTS + 1];
        int map[MAX_CLIENTS + 1];
        nfds_t n = 0;
        pf[n].fd = ls;
        pf[n].events = POLLIN;
        map[n++] = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (g_clients[i].fd >= 0) {
                pf[n].fd = g_clients[i].fd;
                pf[n].events = (short)(POLLIN |
                                       (g_clients[i].out_len ? POLLOUT : 0));
                map[n++] = i;
            }
        }
        uint64_t t = now_ms();
        int wait = next > t ? (int)(next - t) : 0;
        if (poll(pf, n, wait) < 0 && errno != EINTR) {
            perror("hg_hostd: poll");
            return;
        }
        for (nfds_t k = 0; k < n; k++) {
            if (pf[k].revents == 0) {
                continue;
            }
            if (map[k] < 0) {
                accept_all(ls);
                continue;
            }
            client_t *c = &g_clients[map[k]];
            if (pf[k].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                drop_client(c);
                continue;
            }
            if (pf[k].revents & POLLIN) {
                read_client(c);
            }
        }
        t = now_ms();
        if (t >= next + 1000u) {
            next = t;          /* we were paused (laptop slept): catch up */
        }
        while (t >= next) {
            hg_rt_tick(&g_rt);
            next += TICK_MS;
        }
        for (int i = 0; i < MAX_CLIENTS; i++) {
            flush_out(&g_clients[i]);
        }
    }
}

int main(int argc, char **argv)
{
    const char *scn_dir = "scenarios";
    const char *start = NULL;
    g_cfg.web_dir = "host/dashboard";
    g_cfg.addr = "127.0.0.1";
    g_cfg.port = 8080;
    int opt;
    while ((opt = getopt(argc, argv, "p:a:d:w:s:")) != -1) {
        switch (opt) {
        case 'p': g_cfg.port = atoi(optarg); break;
        case 'a': g_cfg.addr = optarg; break;
        case 'd': scn_dir = optarg; break;
        case 'w': g_cfg.web_dir = optarg; break;
        case 's': start = optarg; break;
        default: usage(); return 2;
        }
    }
    if (g_cfg.port < 1 || g_cfg.port > 65535) {
        usage();
        return 2;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        g_clients[i].fd = -1;
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    hg_rt_init(&g_rt, "host", "PC (POSIX host)", scn_dir, on_line, NULL);
    if (start != NULL) {
        char line[200];
        char why[160];
        snprintf(line, sizeof(line), "scenario %s", start);
        if (hg_rt_command(&g_rt, line, why, sizeof(why)) != 0) {
            fprintf(stderr, "hg_hostd: %s\n", why);
        }
    }
    int ls = listen_on(g_cfg.addr, g_cfg.port);
    if (ls < 0) {
        perror("hg_hostd: listen");
        return 1;
    }
    printf("HijackGuard host running. Open http://%s:%d in your browser.\n",
           strcmp(g_cfg.addr, "0.0.0.0") == 0 ? "localhost" : g_cfg.addr,
           g_cfg.port);
    fflush(stdout);
    run_loop(ls);
    close(ls);
    printf("hg_hostd: stopped\n");
    return 0;
}
