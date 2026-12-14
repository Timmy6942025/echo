/* Quick probe: baseline ESP/2 frame sizes for small messages. */
#include "baseline/session.h"
#include <stdio.h>

static uint64_t rd(const uint8_t *p, size_t *at) {
    uint64_t v = 0; int sh = 0; uint8_t x;
    do { x = p[(*at)++]; v |= (uint64_t)(x & 0x7f) << sh; sh += 7; } while (x & 0x80);
    return v;
}

int main(void) {
    uint8_t msg[16];
    EchoSessionEncoder e;
    EchoSessionDecoder d;
    EchoBuf out, dec;
    size_t eq = 0, diff = 0, minf = 100000, maxf = 0;

    echo_buf_init(&out);
    echo_buf_init(&dec);
    echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 0);
    echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
    for (int i = 0; i < 1000; i++) {
        size_t old = out.len;
        for (int j = 0; j < 16; j++)
            msg[j] = (uint8_t)(i * 31 + j * 7 + ((i >> 3) & 3));
        if (echo_session_send(&e, (uint16_t)(i % 7), msg, sizeof(msg), &out) != ECHO_OK) return 2;
        size_t f = out.len - old;
        if (f < minf) minf = f;
        if (f > maxf) maxf = f;
        size_t fl = 0;
        if (echo_session_frame_length(out.data + old, f, &fl) != ECHO_OK || fl != f) return 3;
        if (echo_session_recv(&d, out.data + old, f, &dec, NULL) != ECHO_OK) return 4;
        size_t p = old + 10;                 /* skip fixed header */
        uint64_t plen = rd(out.data, &p);
        uint64_t clen = rd(out.data, &p);
        if (clen == plen) eq++; else diff++;
    }
    printf("frames=1000 min=%zu max=%zu total=%zu eq(plen==clen)=%zu diff=%zu dec=%zu\n",
           minf, maxf, out.len, eq, diff, dec.len);
    echo_buf_free(&out); echo_buf_free(&dec);
    echo_session_enc_free(&e); echo_session_dec_free(&d);
    return 0;
}
