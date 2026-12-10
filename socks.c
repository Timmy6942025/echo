#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "socks.h"

#include "echo.h"
#include "proto.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ------------------------- small utilities ------------------------- */

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + (int64_t)ts.tv_nsec / 1000000;
}

static int set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) return -1;
    return fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

/* Read exactly n bytes with an overall deadline: a peer that truncates
 * a handshake cannot hang the server. */
static int read_exact_timeout(int fd, void *buf, size_t n, int timeout_ms) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    int64_t deadline = now_ms() + (timeout_ms > 0 ? timeout_ms : 1000);
    while (got < n) {
        int left = (int)(deadline - now_ms());
        if (left < 0) left = 0;
        struct pollfd pfd;
        pfd.fd = fd; pfd.events = POLLIN; pfd.revents = 0;
        int r = poll(&pfd, 1, left);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) return -1;
        ssize_t k = read(fd, p + got, n - got);
        if (k > 0) { got += (size_t)k; continue; }
        if (k == 0) return -1;
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
        return -1;
    }
    return 0;
}

static int send_all_timeout(int fd, const void *buf, size_t n, int timeout_ms) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    int64_t deadline = now_ms() + (timeout_ms > 0 ? timeout_ms : 1000);
    while (sent < n) {
        int left = (int)(deadline - now_ms());
        if (left < 0) left = 0;
        struct pollfd pfd;
        pfd.fd = fd; pfd.events = POLLOUT; pfd.revents = 0;
        int r = poll(&pfd, 1, left);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) return -1;
        ssize_t k = write(fd, p + sent, n - sent);
        if (k > 0) { sent += (size_t)k; continue; }
        if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        return -1;
    }
    return 0;
}

static int send_no_methods(int fd) {
    const uint8_t reply[2] = { SOCKS_VER, SOCKS_METHOD_NONE };
    return send_all_timeout(fd, reply, sizeof reply, 1000);
}

/* --------------------------- greeting ------------------------------ */

int socks_recv_greeting(int fd, uint8_t *method, int timeout_ms) {
    uint8_t h[2];
    if (read_exact_timeout(fd, h, sizeof h, timeout_ms) != 0) return -1;

    if (h[0] != SOCKS_VER) {
        /* Deterministic refusal for a version we do not speak. */
        (void)send_no_methods(fd);
        return -1;
    }

    size_t nm = h[1];
    if (nm == 0) {
        (void)send_no_methods(fd);
        return 1;
    }
    uint8_t methods[255];
    if (read_exact_timeout(fd, methods, nm, timeout_ms) != 0) return -1;

    uint8_t sel = SOCKS_METHOD_NONE;
    if (memchr(methods, SOCKS_METHOD_NOAUTH, nm) != NULL)
        sel = SOCKS_METHOD_NOAUTH;
    else if (memchr(methods, SOCKS_METHOD_USERPASS, nm) != NULL)
        sel = SOCKS_METHOD_USERPASS;

    if (sel == SOCKS_METHOD_NONE) {
        (void)send_no_methods(fd);
        return 1;
    }
    if (socks_send_method(fd, sel) != 0) return -1;
    *method = sel;
    return 0;
}

int socks_send_method(int fd, uint8_t method) {
    const uint8_t reply[2] = { SOCKS_VER, method };
    return send_all_timeout(fd, reply, sizeof reply, 2000);
}

/* ---------------------- username / password ------------------------ */

int socks_recv_auth(int fd, const char *expect_user,
                    const char *expect_pass, int timeout_ms) {
    uint8_t hdr[2], user[255], pass[255], plen;
    const uint8_t ok[2] = { 0x01, 0x00 };
    const uint8_t bad[2] = { 0x01, 0x01 };

    if (read_exact_timeout(fd, hdr, sizeof hdr, timeout_ms) != 0) return -1;
    if (hdr[0] != 0x01) {
        (void)send_all_timeout(fd, bad, sizeof bad, 1000);
        return 1;
    }
    if (read_exact_timeout(fd, user, hdr[1], timeout_ms) != 0) return -1;
    if (read_exact_timeout(fd, &plen, 1, timeout_ms) != 0) return -1;
    if (read_exact_timeout(fd, pass, plen, timeout_ms) != 0) return -1;

    if (expect_user != NULL || expect_pass != NULL) {
        size_t ulen = expect_user ? strlen(expect_user) : 0;
        size_t elen = expect_pass ? strlen(expect_pass) : 0;
        if (elen > 255 || ulen > 255 ||
            ulen != hdr[1] || elen != plen ||
            memcmp(user, expect_user ? expect_user : "", ulen) != 0 ||
            memcmp(pass, expect_pass ? expect_pass : "", elen) != 0) {
            (void)send_all_timeout(fd, bad, sizeof bad, 1000);
            return 1;
        }
    }
    return send_all_timeout(fd, ok, sizeof ok, 2000) == 0 ? 0 : -1;
}

/* --------------------------- CONNECT ------------------------------- */

int socks_recv_request(int fd, SocksTarget *target, int timeout_ms) {
    uint8_t h[4], portb[2], addr[SOCKS_ADDR_MAX];
    size_t alen, wirelen;
    int domain = 0;

    if (read_exact_timeout(fd, h, sizeof h, timeout_ms) != 0) return -1;
    if (h[0] != SOCKS_VER) return SOCKS_REP_GENERAL;
    if (h[1] != SOCKS_CMD_CONNECT) return SOCKS_REP_CMD;
    if (h[2] != 0x00) return SOCKS_REP_GENERAL;

    switch (h[3]) {
        case SOCKS_ATYP_IPV4:   alen = 4;  wirelen = 4;  break;
        case SOCKS_ATYP_IPV6:   alen = 16; wirelen = 16; break;
        case SOCKS_ATYP_DOMAIN: {
            uint8_t dl;
            domain = 1;
            if (read_exact_timeout(fd, &dl, 1, timeout_ms) != 0) return -1;
            if (dl == 0) return SOCKS_REP_GENERAL;
            addr[0] = dl;              /* keep length byte in the descriptor */
            alen = 1u + (size_t)dl;
            wirelen = (size_t)dl;      /* only the name follows on the wire */
            break;
        }
        default:
            return SOCKS_REP_ATYP;
    }
    if (alen > SOCKS_ADDR_MAX) return SOCKS_REP_ATYP;

    if (read_exact_timeout(fd, addr + (domain ? 1 : 0), wirelen, timeout_ms)
        != 0) return -1;
    if (read_exact_timeout(fd, portb, sizeof portb, timeout_ms) != 0) return -1;

    memset(target, 0, sizeof *target);
    target->atyp = h[3];
    target->addrlen = alen;
    memcpy(target->addr, addr, alen);
    target->port = (uint16_t)((portb[0] << 8) | portb[1]);
    return 0;
}

int socks_send_reply(int fd, uint8_t rep, uint32_t bind_ipv4,
                     uint16_t bind_port) {
    uint8_t reply[10];
    reply[0] = SOCKS_VER;
    reply[1] = rep;
    reply[2] = 0;
    reply[3] = SOCKS_ATYP_IPV4;
    uint32_t ip = htonl(bind_ipv4);
    memcpy(reply + 4, &ip, 4);
    reply[8] = (uint8_t)(bind_port >> 8);
    reply[9] = (uint8_t)bind_port;
    return send_all_timeout(fd, reply, sizeof reply, 2000);
}

/* ---------------------- target name / connect ---------------------- */

const char *socks_target_str(const SocksTarget *t, char *buf, size_t buflen) {
    char abuf[INET6_ADDRSTRLEN];
    switch (t->atyp) {
        case SOCKS_ATYP_IPV4:
            if (t->addrlen >= 4) {
                snprintf(buf, buflen, "%u.%u.%u.%u:%u",
                         t->addr[0], t->addr[1], t->addr[2], t->addr[3],
                         (unsigned)t->port);
                return buf;
            }
            break;
        case SOCKS_ATYP_IPV6:
            if (t->addrlen >= 16 &&
                inet_ntop(AF_INET6, t->addr, abuf, sizeof abuf) != NULL) {
                snprintf(buf, buflen, "[%s]:%u", abuf, (unsigned)t->port);
                return buf;
            }
            break;
        case SOCKS_ATYP_DOMAIN: {
            size_t n = t->addrlen ? t->addr[0] : 0;
            if (n > 0 && n <= t->addrlen - 1) {
                char dbuf[256];
                memcpy(dbuf, t->addr + 1, n);
                dbuf[n] = '\0';
                snprintf(buf, buflen, "%s:%u", dbuf, (unsigned)t->port);
                return buf;
            }
            break;
        }
        default:
            break;
    }
    snprintf(buf, buflen, "<atyp=%u>:%u", (unsigned)t->atyp,
             (unsigned)t->port);
    return buf;
}

static uint8_t map_errno(int e) {
    switch (e) {
        case ECONNREFUSED: return SOCKS_REP_REFUSED;
        case ENETUNREACH:
        case ENETDOWN:     return SOCKS_REP_NETUNREACH;
        case EHOSTUNREACH: return SOCKS_REP_HOSTUNREACH;
        case ETIMEDOUT:    return SOCKS_REP_TTL;
        case EACCES:
        case EPERM:        return SOCKS_REP_DENIED;
        default:           return SOCKS_REP_GENERAL;
    }
}

int socks_connect_target(const SocksTarget *t, int timeout_ms,
                         uint8_t *rep_out) {
    char host[256], portstr[16];
    struct addrinfo hints, *res = NULL, *rp;
    int fd = -1, first_err = 0;

    *rep_out = SOCKS_REP_GENERAL;
    snprintf(portstr, sizeof portstr, "%u", (unsigned)t->port);
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;

    if (t->atyp == SOCKS_ATYP_DOMAIN) {
        size_t n = t->addrlen ? t->addr[0] : 0;
        if (n == 0 || n > t->addrlen - 1 || n >= sizeof host) {
            *rep_out = SOCKS_REP_GENERAL;
            return -1;
        }
        memcpy(host, t->addr + 1, n);
        host[n] = '\0';
        hints.ai_family = AF_UNSPEC;
    } else if (t->atyp == SOCKS_ATYP_IPV4 || t->atyp == SOCKS_ATYP_IPV6) {
        int family = (t->atyp == SOCKS_ATYP_IPV4) ? AF_INET : AF_INET6;
        size_t want = (family == AF_INET) ? 4u : 16u;
        if (t->addrlen < want ||
            inet_ntop(family, t->addr, host, sizeof host) == NULL) {
            *rep_out = SOCKS_REP_ATYP;
            return -1;
        }
        hints.ai_family = family;
        hints.ai_flags = AI_NUMERICHOST;
    } else {
        *rep_out = SOCKS_REP_ATYP;
        return -1;
    }

    int gai = getaddrinfo(host, portstr, &hints, &res);
    if (gai != 0 || res == NULL) {
        *rep_out = (gai == EAI_NONAME)
                       ? SOCKS_REP_HOSTUNREACH : SOCKS_REP_GENERAL;
        if (res) freeaddrinfo(res);
        return -1;
    }

    for (rp = res; rp != NULL; rp = rp->ai_next) {
        int err = 0;
        int s = socket(rp->ai_family, SOCK_STREAM, 0);
        if (s < 0) continue;
        if (set_nonblock(s) != 0) { close(s); continue; }

        int rc = connect(s, rp->ai_addr, rp->ai_addrlen);
        if (rc == 0) { fd = s; break; }

        if (errno == EINPROGRESS || errno == EALREADY) {
            struct pollfd pfd;
            pfd.fd = s; pfd.events = POLLOUT; pfd.revents = 0;
            int pr = poll(&pfd, 1, timeout_ms);
            if (pr > 0) {
                int so_err = 0;
                socklen_t sl = (socklen_t)sizeof so_err;
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, &so_err, &sl) == 0 &&
                    so_err == 0) {
                    fd = s;
                    break;
                }
                err = so_err ? so_err : errno;
            } else if (pr == 0) {
                err = ETIMEDOUT;
            } else {
                err = errno;
            }
        } else {
            err = errno;
        }
        if (first_err == 0) first_err = err;
        close(s);
    }
    freeaddrinfo(res);

    if (fd < 0) {
        *rep_out = map_errno(first_err);
        return -1;
    }
    *rep_out = SOCKS_REP_OK;
    return fd;
}

/* ---------------- proxy <-> relay control messages ----------------- */

int socks_send_target(int fd, const SocksTarget *t) {
    uint8_t buf[2 + SOCKS_ADDR_MAX + 2];
    size_t n = 0;
    if (t->addrlen > SOCKS_ADDR_MAX) return -1;
    buf[n++] = ECHS_CONTROL_VERSION;
    buf[n++] = t->atyp;
    memcpy(buf + n, t->addr, t->addrlen);
    n += t->addrlen;
    buf[n++] = (uint8_t)(t->port >> 8);
    buf[n++] = (uint8_t)t->port;
    return send_all_timeout(fd, buf, n, 5000) == 0 ? 0 : -1;
}

int socks_recv_target(int fd, SocksTarget *t, int timeout_ms) {
    uint8_t h[2], portb[2], addr[SOCKS_ADDR_MAX];
    size_t alen, wirelen;
    int domain = 0;

    if (read_exact_timeout(fd, h, sizeof h, timeout_ms) != 0) return -1;
    if (h[0] != ECHS_CONTROL_VERSION) return -1;
    switch (h[1]) {
        case SOCKS_ATYP_IPV4:   alen = 4;  wirelen = 4;  break;
        case SOCKS_ATYP_IPV6:   alen = 16; wirelen = 16; break;
        case SOCKS_ATYP_DOMAIN: domain = 1; break;
        default: return -1;
    }
    if (domain) {
        uint8_t dl;
        if (read_exact_timeout(fd, &dl, 1, timeout_ms) != 0) return -1;
        if (dl == 0) return -1;
        addr[0] = dl;
        alen = 1u + (size_t)dl;
        wirelen = (size_t)dl;
    }
    if (alen > SOCKS_ADDR_MAX) return -1;
    if (read_exact_timeout(fd, addr + (domain ? 1 : 0), wirelen, timeout_ms)
        != 0) return -1;
    if (read_exact_timeout(fd, portb, sizeof portb, timeout_ms) != 0) return -1;

    memset(t, 0, sizeof *t);
    t->atyp = h[1];
    t->addrlen = alen;
    memcpy(t->addr, addr, alen);
    t->port = (uint16_t)((portb[0] << 8) | portb[1]);
    return 0;
}

int socks_send_status(int fd, uint8_t rep) {
    return send_all_timeout(fd, &rep, 1, 5000) == 0 ? 0 : -1;
}

int socks_recv_status(int fd, uint8_t *rep, int timeout_ms) {
    return read_exact_timeout(fd, rep, 1, timeout_ms);
}

/* ---------------------- Echo framed tunnel ------------------------- */

#define TUNNEL_CHUNK   (16u * 1024u)
#define TUNNEL_HIGH    (256u * 1024u)
#define TUNNEL_MAXFRAME (256u * 1024u)

/* Decode one LEB128 varint without consuming. */
static int peek_varint(const uint8_t *p, size_t len, uint64_t *v,
                       size_t *used) {
    uint64_t val = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t b = p[i++];
        val |= (uint64_t)(b & 0x7Fu) << (7u * (unsigned)(i - 1));
        if (!(b & 0x80u)) {
            *v = val;
            *used = i;
            return 0;
        }
    }
    return -1;
}

static ssize_t flush_buf(int fd, EchoBuf *b, size_t *off) {
    size_t n = b->len - *off;
    if (n == 0) return 0;
    ssize_t w = write(fd, b->data + *off, n);
    if (w > 0) {
        *off += (size_t)w;
        if (*off >= b->len) {
            echo_buf_clear(b);
            *off = 0;
        }
    }
    return w;
}

/* Consume every complete Echo frame buffered from the compressed side.
 * Each frame is decoded with the same persistent predictor, then its
 * plaintext is queued for the plaintext peer. */
static int process_frames(EchoStreamDecoder *dec, EchoBuf *in, size_t *off,
                          EchoBuf *out_plain) {
    while (*off < in->len) {
        const uint8_t *p = in->data + *off;
        size_t rem = in->len - *off;
        size_t flen = 0;

        EchoStatus st = echo_frame_length(p, rem, ECHO_PROFILE_COMPACT,
                                          &flen);
        if (st == ECHO_ERR_TRUNCATED) break;   /* need more bytes */
        if (st != ECHO_OK) {
            fprintf(stderr, "socks: bad Echo frame header (status %d)\n",
                    (int)st);
            return -1;
        }
        if (flen > TUNNEL_MAXFRAME) {
            fprintf(stderr, "socks: Echo frame too large (%zu bytes)\n", flen);
            return -1;
        }
        uint64_t plen = 0;
        size_t used = 0;
        if (peek_varint(p, rem, &plen, &used) == 0 &&
            plen > TUNNEL_MAXFRAME) {
            fprintf(stderr, "socks: implausible frame plaintext length\n");
            return -1;
        }
        if (flen > rem) break;                 /* payload not complete yet */

        size_t consumed = 0;
        st = echo_stream_decode(dec, p, flen, out_plain, &consumed);
        if (st != ECHO_OK) {
            fprintf(stderr, "socks: Echo frame decode failed (status %d)\n",
                    (int)st);
            return -1;
        }
        if (consumed != flen) {
            fprintf(stderr, "socks: short frame consumption\n");
            return -1;
        }
        *off += consumed;
    }

    /* Compact the input buffer so a long session cannot grow without bound. */
    if (*off > 0 && (*off == in->len || *off > 65536u)) {
        memmove(in->data, in->data + *off, in->len - *off);
        in->len -= *off;
        *off = 0;
    }
    return 0;
}

int socks_tunnel(int plain_fd, int comp_fd) {
    EchoStreamEncoder enc;
    EchoStreamDecoder dec;
    EchoBuf out_comp, out_plain, in_comp;
    size_t comp_off = 0, plain_off = 0, frame_off = 0;
    int plain_eof = 0, comp_eof = 0;
    int comp_shut = 0, plain_shut = 0;
    int rc = 0;
    uint8_t tmp[TUNNEL_CHUNK];
    uint64_t plain_in = 0, comp_out = 0, comp_in = 0, plain_out = 0;

    echo_stream_enc_init(&enc, ECHO_PROFILE_COMPACT, 0);
    echo_stream_dec_init(&dec, ECHO_PROFILE_COMPACT);
    echo_buf_init(&out_comp);
    echo_buf_init(&out_plain);
    echo_buf_init(&in_comp);
    (void)set_nonblock(plain_fd);
    (void)set_nonblock(comp_fd);

    for (;;) {
        size_t pend_comp = out_comp.len - comp_off;
        size_t pend_plain = out_plain.len - plain_off;

        if (plain_eof && comp_eof) {
            if (frame_off < in_comp.len) {
                fprintf(stderr, "socks: discarding %zu trailing frame bytes\n",
                        in_comp.len - frame_off);
                frame_off = in_comp.len;
            }
            if (pend_comp == 0 && pend_plain == 0) {
                if (!comp_shut)  { shutdown(comp_fd, SHUT_WR);  comp_shut = 1; }
                if (!plain_shut) { shutdown(plain_fd, SHUT_WR); plain_shut = 1; }
                break;
            }
        }

        struct pollfd pfds[2];
        short pe = 0, ce = 0;
        if (!plain_eof && pend_comp < TUNNEL_HIGH && pend_plain < TUNNEL_HIGH)
            pe |= POLLIN;
        if (pend_plain > 0) pe |= POLLOUT;
        if (!comp_eof && (in_comp.len - frame_off) < TUNNEL_HIGH &&
            pend_plain < TUNNEL_HIGH)
            ce |= POLLIN;
        if (pend_comp > 0) ce |= POLLOUT;

        pfds[0].fd = plain_fd; pfds[0].events = pe; pfds[0].revents = 0;
        pfds[1].fd = comp_fd;  pfds[1].events = ce; pfds[1].revents = 0;

        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            rc = -1;
            break;
        }

        /* Drain queued bytes first. */
        if (pend_comp > 0 && (pfds[1].revents & (POLLOUT | POLLERR | POLLHUP))) {
            ssize_t w = flush_buf(comp_fd, &out_comp, &comp_off);
            if (w < 0 && errno != EINTR && errno != EAGAIN &&
                errno != EWOULDBLOCK) {
                rc = -1;
                break;
            }
        }
        if (pend_plain > 0 && (pfds[0].revents & (POLLOUT | POLLERR | POLLHUP))) {
            ssize_t w = flush_buf(plain_fd, &out_plain, &plain_off);
            if (w < 0 && errno != EINTR && errno != EAGAIN &&
                errno != EWOULDBLOCK) {
                rc = -1;
                break;
            }
        }

        /* Plaintext -> compressed: encode and queue frames. */
        if (!plain_eof && (pfds[0].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t n = read(plain_fd, tmp, sizeof tmp);
            if (n > 0) {
                size_t before = out_comp.len;
                if (echo_stream_encode(&enc, tmp, (size_t)n, &out_comp)
                    != ECHO_OK) {
                    fprintf(stderr, "socks: Echo encode failed\n");
                    rc = -1;
                    break;
                }
                plain_in += (uint64_t)n;
                comp_out += (uint64_t)(out_comp.len - before);
            } else if (n == 0) {
                plain_eof = 1;
            } else if (errno != EINTR && errno != EAGAIN &&
                       errno != EWOULDBLOCK) {
                plain_eof = 1; /* treat read error as EOF for this direction */
            }
        }

        /* Compressed -> plaintext: buffer, find frames, decode, queue. */
        if (!comp_eof && (pfds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t n = read(comp_fd, tmp, sizeof tmp);
            if (n > 0) {
                size_t before = out_plain.len;
                if (echo_buf_append(&in_comp, tmp, (size_t)n) != 0 ||
                    process_frames(&dec, &in_comp, &frame_off, &out_plain)
                        != 0) {
                    rc = -1;
                    break;
                }
                comp_in += (uint64_t)n;
                plain_out += (uint64_t)(out_plain.len - before);
            } else if (n == 0) {
                comp_eof = 1;
            } else if (errno != EINTR && errno != EAGAIN &&
                       errno != EWOULDBLOCK) {
                comp_eof = 1;
            }
        }

        /* Propagate EOF to the peer once our write queue is empty. */
        if (plain_eof && out_comp.len == comp_off && !comp_shut) {
            shutdown(comp_fd, SHUT_WR);
            comp_shut = 1;
        }
        if (comp_eof && out_plain.len == plain_off && !plain_shut) {
            shutdown(plain_fd, SHUT_WR);
            plain_shut = 1;
        }
    }

    fprintf(stderr,
            "socks: tunnel closed: send %llu plaintext -> %llu framed bytes "
            "(%u frames); recv %llu framed -> %llu plaintext (%u frames)\n",
            (unsigned long long)plain_in, (unsigned long long)comp_out,
            enc.frames, (unsigned long long)comp_in,
            (unsigned long long)plain_out, dec.frames);
    echo_buf_free(&out_comp);
    echo_buf_free(&out_plain);
    echo_buf_free(&in_comp);
    echo_stream_enc_free(&enc);
    echo_stream_dec_free(&dec);
    return rc;
}
