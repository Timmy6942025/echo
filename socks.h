#ifndef SOCKS_H
#define SOCKS_H

/* ------------------------------------------------------------------ */
/* SOCKS5 (RFC 1928) front end for the Echo stream compressor.         */
/*                                                                     */
/* The proxy accepts normal SOCKS5 clients.  It does NOT open the      */
/* destination socket itself: it opens a TCP connection to an          */
/* Echo-aware "relay" peer, sends a small connect descriptor, and then  */
/* tunnels the session through Echo frames in both directions.         */
/*                                                                     */
/* End-to-end chain (both roles live in socks_cli):                    */
/*                                                                     */
/*   terminal/app --SOCKS5--> socks_cli (proxy) ==Echo==> socks_cli     */
/*                                     (--relay) --plain--> destination */
/*                                                                     */
/*   ./socks_cli --listen 127.0.0.1 --port 1080 \                      */
/*               --relay-host 127.0.0.1 --relay-port 1081             */
/*   ./socks_cli --relay --listen 127.0.0.1 --port 1081                */
/*                                                                     */
/* Wire format between proxy and relay (COMPACT profile, TCP):         */
/*   control: [ver=1][atyp][addr bytes][port u16 BE] -> [status u8]     */
/*   data:    consecutive Echo ESP/1 COMPACT frames.  Each frame is     */
/*            self-delimiting (varint plain_len, varint comp_len,       */
/*            payload); echo_frame_length() parses it incrementally.    */
/* ------------------------------------------------------------------ */

#include <stddef.h>
#include <stdint.h>

#define SOCKS_VER            5
#define SOCKS_METHOD_NOAUTH  0
#define SOCKS_METHOD_USERPASS 2
#define SOCKS_METHOD_NONE    0xFF

#define SOCKS_CMD_CONNECT    1

/* REP codes from RFC 1928 section 6. */
#define SOCKS_REP_OK         0x00
#define SOCKS_REP_GENERAL    0x01
#define SOCKS_REP_DENIED     0x02
#define SOCKS_REP_NETUNREACH 0x03
#define SOCKS_REP_HOSTUNREACH 0x04
#define SOCKS_REP_REFUSED    0x05
#define SOCKS_REP_TTL        0x06
#define SOCKS_REP_CMD        0x07
#define SOCKS_REP_ATYP       0x08

#define SOCKS_ATYP_IPV4      1
#define SOCKS_ATYP_DOMAIN    3
#define SOCKS_ATYP_IPV6      4

/* Raw address payload is 4, 16, or 1 length byte + up to 255 bytes. */
#define SOCKS_ADDR_MAX       256

#define ECHS_CONTROL_VERSION 1

typedef struct {
    uint8_t  atyp;                       /* SOCKS_ATYP_* */
    uint8_t  addr[SOCKS_ADDR_MAX];       /* IPv4: 4, IPv6: 16, domain: 1+len */
    size_t   addrlen;
    uint16_t port;                       /* host byte order */
} SocksTarget;

/* ---------------- SOCKS5 client-side handshake ---------------- */

/* Read greeting, choose NO AUTH (preferred) or USERNAME/PASSWORD.
 *  0  -> success, *method set
 *  1  -> no acceptable method; 0xFF reply already sent (caller closes)
 * -1  -> malformed greeting, timeout or I/O error (a 0xFF reply may
 *        have been sent; caller closes).
 */
int socks_recv_greeting(int fd, uint8_t *method, int timeout_ms);

/* Send a 2-byte method selection reply. 0 on success, -1 on I/O error. */
int socks_send_method(int fd, uint8_t method);

/* Handle the RFC 1929 USERNAME/PASSWORD subnegotiation.
 * expect_user/expect_pass may be NULL to accept any non-empty pair.
 *  0 -> success, 1 -> rejected (0x01 reply sent), -1 -> I/O error.
 */
int socks_recv_auth(int fd, const char *expect_user,
                    const char *expect_pass, int timeout_ms);

/* Read and validate one CONNECT request.
 *  0 -> success, target filled in
 *  >0 -> SOCKS REP code; caller must send socks_send_reply() and close
 * -1 -> transport error / timeout; caller closes.
 */
int socks_recv_request(int fd, SocksTarget *target, int timeout_ms);

/* Send a 10-byte SOCKS5 reply with an IPv4 bound address. */
int socks_send_reply(int fd, uint8_t rep, uint32_t bind_ipv4,
                     uint16_t bind_port);

/* Resolve and connect to `target` with a deadline; sockets are left
 * non-blocking so they can be handed straight to socks_tunnel().
 * On failure returns -1 and stores a SOCKS REP code in *rep_out.
 */
int socks_connect_target(const SocksTarget *target, int timeout_ms,
                         uint8_t *rep_out);

/* Human-readable target, e.g. "127.0.0.1:8000" or "example.com:443". */
const char *socks_target_str(const SocksTarget *target, char *buf,
                             size_t buflen);

/* ---------------- proxy <-> relay control messages ---------------- */

int socks_send_target(int fd, const SocksTarget *target);
int socks_recv_target(int fd, SocksTarget *target, int timeout_ms);
int socks_send_status(int fd, uint8_t rep);
int socks_recv_status(int fd, uint8_t *rep, int timeout_ms);

/* ---------------- Echo framed bidirectional tunnel ---------------- */

/* Run a full-duplex tunnel: plaintext on `plain_fd`, Echo COMPACT frames
 * on `comp_fd`.  One encoder and one decoder with persistent predictors
 * are used for the whole session, so model state carries across frames.
 * Returns 0 on a clean shutdown, -1 on a broken stream.
 */
int socks_tunnel(int plain_fd, int comp_fd);

#endif /* SOCKS_H */
