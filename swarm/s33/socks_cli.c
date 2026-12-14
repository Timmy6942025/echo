/*
 * socks_cli - SOCKS5 front end for the Echo stream compressor.
 *
 * Two roles in one binary:
 *
 *   1. Proxy (default): a normal SOCKS5 server on 127.0.0.1:1080.  It
 *      connects to an Echo-aware relay (127.0.0.1:1081 by default),
 *      forwards the parsed CONNECT target in a tiny control message,
 *      then carries the session inside Echo COMPACT frames.
 *
 *   2. Relay (--relay): listens for those Echo frames, connects to the
 *      real destination, and converts between frames and plaintext.
 *
 * The two processes form the full chain:
 *
 *   SOCKS client --plain--> proxy ==Echo/TCP==> relay --plain--> destination
 *
 * Build:
 *   cc -O2 -std=c11 -Wall -Wextra -o socks_cli \
 *      socks_cli.c socks.c echo.c proto.c -lm
 *
 * Run (two terminals):
 *   ./socks_cli --relay --listen 127.0.0.1 --port 1081
 *   ./socks_cli --listen 127.0.0.1 --port 1080 \
 *               --relay-host 127.0.0.1 --relay-port 1081
 *
 * Then, for example:
 *   curl --socks5 127.0.0.1:1080 http://example.com/
 *
 * See socks_test.py for an automated end-to-end check.
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "socks.h"
#include "echo.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct {
    int      relay_mode;
    const char *listen_addr;
    uint16_t listen_port;
    const char *relay_host;
    uint16_t relay_port;
    const char *user;
    const char *pass;
    int      timeout_ms;
} Config;

static void usage(FILE *f, const char *prog) {
    fprintf(f,
        "Usage:\n"
        "  %s [options]                 SOCKS5 -> Echo proxy (default)\n"
        "  %s --relay [options]         Echo -> destination relay\n"
        "\n"
        "Options:\n"
        "  --listen ADDR     local bind address       (default 127.0.0.1)\n"
        "  --port N          local bind port          (default %d / %d)\n"
        "  --relay-host ADDR proxy only: relay address (default 127.0.0.1)\n"
        "  --relay-port N    proxy only: relay port    (default %d)\n"
        "  --user USER       require USERNAME/PASSWORD auth (optional)\n"
        "  --pass PASS       password for --user\n"
        "  --timeout MS      handshake/connect timeout (default 10000)\n"
        "  --help            show this help\n"
        "\n"
        "Chain: app --SOCKS5--> proxy ==Echo==> relay --TCP--> destination.\n"
        "Start the relay first, then the proxy; both listen concurrently.\n",
        prog, prog, 1080, 1081, 1081);
}

static int parse_port(const char *s, uint16_t *out) {
    char *end;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < 1 || v > 65535) return -1;
    *out = (uint16_t)v;
    return 0;
}

static int parse_args(int argc, char **argv, Config *cfg) {
    int i;
    memset(cfg, 0, sizeof *cfg);
    cfg->listen_addr = "127.0.0.1";
    cfg->listen_port = 1080;
    cfg->relay_host  = "127.0.0.1";
    cfg->relay_port  = 1081;
    cfg->timeout_ms  = 10000;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--relay") == 0) {
            cfg->relay_mode = 1;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(stdout, argv[0]);
            exit(0);
        } else if (strcmp(a, "--listen") == 0 || strcmp(a, "-l") == 0) {
            if (++i >= argc) return -1;
            cfg->listen_addr = argv[i];
        } else if (strcmp(a, "--port") == 0 || strcmp(a, "-p") == 0) {
            if (++i >= argc || parse_port(argv[i], &cfg->listen_port) != 0)
                return -1;
        } else if (strcmp(a, "--relay-host") == 0) {
            if (++i >= argc) return -1;
            cfg->relay_host = argv[i];
        } else if (strcmp(a, "--relay-port") == 0) {
            if (++i >= argc || parse_port(argv[i], &cfg->relay_port) != 0)
                return -1;
        } else if (strcmp(a, "--user") == 0) {
            if (++i >= argc) return -1;
            cfg->user = argv[i];
        } else if (strcmp(a, "--pass") == 0) {
            if (++i >= argc) return -1;
            cfg->pass = argv[i];
        } else if (strcmp(a, "--timeout") == 0) {
            if (++i >= argc) return -1;
            char *end;
            long v = strtol(argv[i], &end, 10);
            if (*argv[i] == '\0' || *end != '\0' || v < 100 || v > 600000)
                return -1;
            cfg->timeout_ms = (int)v;
        } else {
            return -1;
        }
    }
    return 0;
}

static int make_target(const char *host, uint16_t port, SocksTarget *t) {
    struct in_addr a4;
    struct in6_addr a6;
    memset(t, 0, sizeof *t);
    t->port = port;
    if (inet_pton(AF_INET, host, &a4) == 1) {
        t->atyp = SOCKS_ATYP_IPV4;
        t->addrlen = 4;
        memcpy(t->addr, &a4, 4);
    } else if (inet_pton(AF_INET6, host, &a6) == 1) {
        t->atyp = SOCKS_ATYP_IPV6;
        t->addrlen = 16;
        memcpy(t->addr, &a6, 16);
    } else {
        size_t n = strlen(host);
        if (n == 0 || n > 255) return -1;
        t->atyp = SOCKS_ATYP_DOMAIN;
        t->addr[0] = (uint8_t)n;
        memcpy(t->addr + 1, host, n);
        t->addrlen = 1 + n;
    }
    return 0;
}

static int listener_create(const char *addr, uint16_t port) {
    char portstr[16];
    struct addrinfo hints, *res, *rp;
    int fd = -1;

    snprintf(portstr, sizeof portstr, "%u", (unsigned)port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    if (getaddrinfo(addr, portstr, &hints, &res) != 0) return -1;
    for (rp = res; rp != NULL; rp = rp->ai_next) {
        int one = 1;
        fd = socket(rp->ai_family, SOCK_STREAM, 0);
        if (fd < 0) continue;
        if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) != 0 ||
            bind(fd, rp->ai_addr, rp->ai_addrlen) != 0 ||
            listen(fd, 16) != 0) {
            close(fd);
            fd = -1;
            continue;
        }
        break;
    }
    freeaddrinfo(res);
    return fd;
}

/* --------------------------- proxy role ---------------------------- */

static void handle_client(int client, const Config *cfg) {
    uint8_t method = SOCKS_METHOD_NONE;
    SocksTarget target, relay_target;
    char name[320];
    uint8_t rep = SOCKS_REP_GENERAL;
    int relay = -1;
    int r;

    r = socks_recv_greeting(client, &method, cfg->timeout_ms);
    if (r != 0) {
        /* r == 1 means the 0xFF refusal was already sent. */
        if (r == 1) fprintf(stderr, "socks: no acceptable auth method\n");
        return; /* transport failures include idle health-check probes */
    }
    if (method == SOCKS_METHOD_USERPASS) {
        r = socks_recv_auth(client, cfg->user, cfg->pass, cfg->timeout_ms);
        if (r != 0) {
            fprintf(stderr, "socks: authentication failed (r=%d)\n", r);
            return;
        }
    }

    r = socks_recv_request(client, &target, cfg->timeout_ms);
    if (r != 0) {
        rep = (r > 0) ? (uint8_t)r : SOCKS_REP_GENERAL;
        (void)socks_send_reply(client, rep, 0, 0);
        fprintf(stderr, "socks: bad CONNECT request (rep=0x%02x)\n", rep);
        return;
    }
    socks_target_str(&target, name, sizeof name);
    fprintf(stderr, "socks: CONNECT %s\n", name);

    if (make_target(cfg->relay_host, cfg->relay_port, &relay_target) != 0 ||
        (relay = socks_connect_target(&relay_target, cfg->timeout_ms,
                                      &rep)) < 0) {
        (void)socks_send_reply(client, rep, 0, 0);
        fprintf(stderr, "socks: relay connect failed (rep=0x%02x)\n", rep);
        return;
    }
    if (socks_send_target(relay, &target) != 0 ||
        socks_recv_status(relay, &rep, cfg->timeout_ms) != 0) {
        (void)socks_send_reply(client, SOCKS_REP_GENERAL, 0, 0);
        fprintf(stderr, "socks: relay handshake failed\n");
        close(relay);
        return;
    }

    (void)socks_send_reply(client, rep, 0, 0);
    if (rep != SOCKS_REP_OK) {
        fprintf(stderr, "socks: destination refused (rep=0x%02x)\n", rep);
        close(relay);
        return;
    }

    (void)socks_tunnel(client, relay);
    close(relay);
}

/* --------------------------- relay role ---------------------------- */

static void handle_relay(int peer, const Config *cfg) {
    SocksTarget target;
    char name[320];
    uint8_t rep = SOCKS_REP_GENERAL;
    int dest;

    if (socks_recv_target(peer, &target, cfg->timeout_ms) != 0) {
        fprintf(stderr, "relay: malformed control descriptor\n");
        return;
    }
    socks_target_str(&target, name, sizeof name);
    dest = socks_connect_target(&target, cfg->timeout_ms, &rep);
    if (socks_send_status(peer, rep) != 0) {
        if (dest >= 0) close(dest);
        return;
    }
    if (dest < 0) {
        fprintf(stderr, "relay: cannot reach %s (rep=0x%02x)\n", name, rep);
        return;
    }
    fprintf(stderr, "relay: connected to %s\n", name);
    (void)socks_tunnel(dest, peer); /* dest = plaintext, peer = Echo frames */
    close(dest);
}

/* ------------------------------- main ------------------------------ */

int main(int argc, char **argv) {
    Config cfg;
    int listen_fd, client;

    signal(SIGPIPE, SIG_IGN);
    echo_init_tables();

    if (parse_args(argc, argv, &cfg) != 0) {
        usage(stderr, argv[0]);
        return 2;
    }

    listen_fd = listener_create(cfg.listen_addr, cfg.listen_port);
    if (listen_fd < 0) {
        fprintf(stderr, "cannot listen on %s:%u: %s\n",
                cfg.listen_addr, (unsigned)cfg.listen_port, strerror(errno));
        return 1;
    }
    fprintf(stderr, "socks_cli: %s on %s:%u (timeout %d ms)\n",
            cfg.relay_mode ? "relay" : "proxy",
            cfg.listen_addr, (unsigned)cfg.listen_port, cfg.timeout_ms);

    for (;;) {
        client = accept(listen_fd, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) continue;
            if (errno == EMFILE || errno == ENFILE) {
                fprintf(stderr, "socks: too many open files\n");
                continue;
            }
            perror("accept");
            continue;
        }
        if (cfg.relay_mode) handle_relay(client, &cfg);
        else                 handle_client(client, &cfg);
        close(client);
    }

    close(listen_fd); /* unreachable, kept for symmetry */
    return 0;
}
